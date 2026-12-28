#include "Listener.h"
#include "Dsp.h"

namespace uni
{
namespace
{
int sizeFor (double rate, int at48k) { return rate > 130000.0 ? at48k * 4 : rate > 64000.0 ? at48k * 2 : at48k; }

Channel mixed (const Audio& a)
{
    Channel m = a.channels[0];
    if (a.width() > 1)
    {
        double sum = 0.0, sides = 0.0;
        for (size_t i = 0; i < m.size(); ++i)
        {
            const float l = a.channels[0][i], r = a.channels[1][i];
            sum += (l + r) * (l + r);
            sides += (l - r) * (l - r);
        }
        const float sign = sides > 4.0 * sum ? -1.0f : 1.0f; // (channels that are each other's opposite would cancel)
        for (size_t i = 0; i < m.size(); ++i) m[i] = 0.5f * (m[i] + sign * a.channels[1][i]);
    }
    return m;
}

double power (const Channel& x, int from, int to)
{
    from = std::max (0, from);
    to = std::min ((int) x.size(), to);
    double sum = 0.0;
    for (int i = from; i < to; ++i) sum += (double) x[(size_t) i] * x[(size_t) i];
    return to > from ? sum / (to - from) : 0.0;
}

// Where something new starts. It has to get louder in most of the spectrum at once: voices that beat, or a
// filter that opens, shouldn't count, because every start gives the voices new phases.
std::vector<int> findAttacks (const Channel& x, double rate)
{
    const int n = sizeFor (rate, 1024), hop = std::max (1, (int) (rate * 0.005));
    const int frames = (int) x.size() / hop + 1;
    constexpr int bands = 22;
    Fft fft (n);
    const auto window = hann (n);
    std::vector<float> in ((size_t) n), re ((size_t) fft.bins()), im ((size_t) fft.bins());
    std::vector<int> edges;
    for (int b = 0; b <= bands; ++b) edges.push_back (std::min (n / 2, std::max (b + 1, (int) (80.0 * std::pow (16000.0 / 80.0, (double) b / bands) * n / rate))));
    std::vector<float> levels ((size_t) (frames * bands));
    float top = -200.0f;
    for (int f = 0; f < frames; ++f)
    {
        for (int i = 0; i < n; ++i)
        {
            const int at = f * hop + i - n / 2;
            in[(size_t) i] = at >= 0 && at < (int) x.size() ? x[(size_t) at] * window[(size_t) i] : 0.0f;
        }
        fft.forward (in.data(), re.data(), im.data());
        for (int b = 0; b < bands; ++b)
        {
            double sum = 0.0;
            for (int k = edges[(size_t) b]; k < std::max (edges[(size_t) b] + 1, edges[(size_t) b + 1]); ++k) sum += re[(size_t) k] * re[(size_t) k] + im[(size_t) k] * im[(size_t) k];
            levels[(size_t) (f * bands + b)] = toDb (sum);
            top = std::max (top, toDb (sum));
        }
    }
    const float floor = top - 55.0f;
    for (auto& l : levels) l = std::max (l, floor);

    std::vector<float> news ((size_t) frames, 0.0f);
    for (int f = 2; f + 3 < frames; ++f)
    {
        float sum = 0.0f;
        for (int b = 0; b < bands; ++b)
        {
            float before = floor;
            for (int back = std::max (0, f - 9); back < f; ++back) before = std::max (before, levels[(size_t) (back * bands + b)]);
            sum += std::max (0.0f, levels[(size_t) ((f + 3) * bands + b)] - before);
        }
        news[(size_t) f] = sum / bands;
    }
    std::vector<int> found;
    for (int f = 0; f < frames; ++f)
    {
        if (news[(size_t) f] < 4.5f) continue;
        bool highest = true;
        for (int g = std::max (0, f - 9); g <= std::min (frames - 1, f + 9); ++g)
            if (news[(size_t) g] > news[(size_t) f] || (news[(size_t) g] == news[(size_t) f] && g < f)) { highest = false; break; }
        if (! highest) continue;
        // To the millisecond: the steepest rise around there.
        const int step = std::max (1, (int) (rate * 0.001));
        int best = f * hop;
        double steepest = 0.0;
        for (int at = std::max (0, (f - 4) * hop); at < (f + 6) * hop; at += step)
        {
            const double rise = toDb (power (x, at, at + 4 * step) + 1.0e-9) - toDb (power (x, at - 6 * step, at) + 1.0e-9);
            if (rise > steepest) { steepest = rise; best = at; }
        }
        found.push_back (std::max (0, best - step));
    }
    return found;
}

// The strongest overtones between two points, strongest first. `share` tells how much of the sound they are.
std::vector<Partial> findPartials (const Channel& x, double rate, int from, int to, size_t most, float* share = nullptr)
{
    const int n = sizeFor (rate, 8192);
    Fft fft (n);
    const auto window = hann (n);
    std::vector<float> in ((size_t) n), re ((size_t) fft.bins()), im ((size_t) fft.bins()), sum ((size_t) fft.bins(), 0.0f);
    const int reach = std::min (to - from, (int) (rate * 1.2)), looks = std::max (1, std::min (5, reach / (n / 2)));
    for (int look = 0; look < looks; ++look)
    {
        const int start = from + (looks > 1 ? (int) ((double) std::max (0, reach - n) * look / (looks - 1)) : 0);
        for (int i = 0; i < n; ++i)
        {
            const int at = start + i;
            in[(size_t) i] = at >= 0 && at < std::min (to, (int) x.size()) ? x[(size_t) at] * window[(size_t) i] : 0.0f;
        }
        fft.forward (in.data(), re.data(), im.data());
        for (int k = 0; k < fft.bins(); ++k) sum[(size_t) k] += re[(size_t) k] * re[(size_t) k] + im[(size_t) k] * im[(size_t) k];
    }
    double total = 1.0e-20;
    float top = 0.0f;
    const int lowest = std::max (2, (int) (25.0 * n / rate));
    for (int k = lowest; k < fft.bins(); ++k) { total += sum[(size_t) k]; top = std::max (top, sum[(size_t) k]); }
    std::vector<Partial> peaks;
    for (int k = lowest; k + 2 < fft.bins(); ++k)
    {
        const float s = sum[(size_t) k];
        if (s < top * 1.0e-5f || s <= sum[(size_t) k - 1] || s < sum[(size_t) k + 1] || s <= sum[(size_t) k - 2] || s < sum[(size_t) k + 2]) continue;
        const float a = toDb (sum[(size_t) k - 1]), b = toDb (s), c = toDb (sum[(size_t) k + 1]);
        const float offset = 0.5f * (a - c) / std::min (-1.0e-6f, a - 2.0f * b + c);
        peaks.push_back ({ (float) ((k + offset) * rate / n), std::sqrt (s) });
    }
    std::sort (peaks.begin(), peaks.end(), [] (auto& a, auto& b) { return a.level > b.level; });
    if (share != nullptr)
    {
        double in20 = 0.0;
        for (size_t i = 0; i < std::min<size_t> (20, peaks.size()); ++i)
        {
            const int k = (int) std::lround (peaks[i].hz * n / rate);
            for (int j = std::max (0, k - 2); j <= std::min (fft.bins() - 1, k + 2); ++j) in20 += sum[(size_t) j];
        }
        *share = (float) (in20 / total);
    }
    if (peaks.size() > most) peaks.resize (most);
    return peaks;
}

// Up to where there's something to hear. (Overtones get weaker as they get higher, so higher ones count for more.)
float findBrightness (const Channel& x, double rate, int from, int to)
{
    const int n = sizeFor (rate, 4096);
    Fft fft (n);
    const auto window = hann (n);
    std::vector<float> in ((size_t) n), re ((size_t) fft.bins()), im ((size_t) fft.bins());
    std::vector<double> sum ((size_t) fft.bins(), 0.0);
    const int looks = std::clamp ((to - from) / (n / 2), 1, 12);
    for (int look = 0; look < looks; ++look)
    {
        const int start = from + (looks > 1 ? (int) ((double) std::max (0, to - from - n) * look / (looks - 1)) : 0);
        for (int i = 0; i < n; ++i) in[(size_t) i] = start + i < (int) x.size() ? x[(size_t) (start + i)] * window[(size_t) i] : 0.0f;
        fft.forward (in.data(), re.data(), im.data());
        for (int k = 1; k < fft.bins(); ++k) sum[(size_t) k] += ((double) re[(size_t) k] * re[(size_t) k] + (double) im[(size_t) k] * im[(size_t) k]) * k;
    }
    double total = 0.0, below = 0.0;
    for (double s : sum) total += s;
    int k = 1;
    while (k + 1 < fft.bins() && (below += sum[(size_t) k]) < 0.95 * total) ++k;
    return (float) (k * rate / n);
}

// One note, if one row of overtones explains nearly everything that's there.
float findPitch (const std::vector<Partial>& peaks)
{
    float best = 0.0f, bestScore = 0.0f;
    float highest = 0.0f;
    for (auto& p : peaks) if (p.level > peaks[0].level * 0.01f) highest = std::max (highest, p.hz);
    for (size_t i = 0; i < std::min<size_t> (8, peaks.size()); ++i)
        for (int divide = 1; divide <= 4; ++divide)
        {
            const float hz = peaks[i].hz / (float) divide;
            if (hz < 25.0f) continue;
            double explained = 0.0, all = 0.0;
            const int rows = std::max (1, std::min (8, (int) std::lround (highest / hz)));
            std::vector<bool> there ((size_t) rows + 1, false);
            for (auto& p : peaks)
            {
                const double weight = std::sqrt (p.level);
                const double h = std::max (1.0, std::round ((double) p.hz / hz)), off = std::abs (p.hz - h * hz) / std::min (0.015 * p.hz + 0.01 * hz, 0.18 * hz);
                all += weight;
                if (off < 1.0) { explained += weight; if (h <= rows && p.level > peaks[0].level * 0.003f) there[(size_t) h] = true; }
            }
            int present = 0;
            for (int h = 1; h <= rows; ++h) present += there[(size_t) h] ? 1 : 0;
            const float score = (float) (explained / all * (0.35 + 0.65 * present / rows));
            if (score > bestScore + 0.02f || (score > bestScore - 0.02f && hz > best)) { bestScore = std::max (score, bestScore); best = hz; }
        }
    return bestScore > 0.74f ? best : 0.0f;
}
// A major chord over its own bass nearly is one row of overtones. But its notes are louder than overtones
// are, and, tuned like a piano, just beside them.
bool isChordOver (const std::vector<Partial>& peaks, float hz)
{
    float first = 0.0f;
    for (auto& p : peaks) if (std::abs (p.hz / hz - 1.0f) < 0.02f) first = std::max (first, p.level);
    for (auto& p : peaks)
    {
        const float h = std::round (p.hz / hz);
        if (h >= 2.0f && h <= 8.0f && p.level > 0.7f * first && std::abs (1200.0f * std::log2 (p.hz / (h * hz))) > 8.0f) return true;
    }
    return false;
}
} // namespace

Heard Listener::listen (const Audio& audio)
{
    Heard h;
    const int length = audio.length();
    if (length < 32) return h;
    const auto x = mixed (audio);
    const double rate = audio.rate;
    float top = 0.0f;
    for (float s : x) top = std::max (top, std::abs (s));
    if (top < 1.0e-5f) return h;

    // From the first moment you can hear something.
    int first = 0;
    while (first < length && std::abs (x[(size_t) first]) < top * 0.002f) ++first;
    first = std::max (0, first - (int) (rate * 0.001));
    const auto attacks = findAttacks (x, rate);
    const int nearby = (int) (rate * 0.03);
    std::vector<int> starts { first };
    bool startsWithAttack = power (x, first, first + nearby) > 0.1 * power (x, 0, length);
    for (int a : attacks)
        if (a > starts.back() + nearby && a < length - nearby) starts.push_back (a);
    for (size_t i = 0; i < starts.size(); ++i)
    {
        Segment s;
        s.start = starts[i];
        s.end = i + 1 < starts.size() ? starts[i + 1] : length;
        s.attack = i > 0 || startsWithAttack;
        s.partials = findPartials (x, rate, s.start, s.end, 16);
        h.segments.push_back (std::move (s));
    }

    // What's playing, judged from the segment that has the most in it.
    size_t main = 0;
    double most = 0.0;
    for (size_t i = 0; i < h.segments.size(); ++i)
        if (const double e = power (x, h.segments[i].start, h.segments[i].end) * std::min (h.segments[i].end - h.segments[i].start, (int) rate); e > most) { most = e; main = i; }
    float share = 0.0f;
    const auto peaks = findPartials (x, rate, h.segments[main].start, h.segments[main].end, 40, &share);
    if (peaks.empty() || share < 0.3f)
        h.kind = Heard::Kind::noise;
    else if (const float hz = findPitch (peaks); hz > 0.0f && ! isChordOver (peaks, hz))
    {
        h.kind = Heard::Kind::note;
        h.hz = hz;
    }
    else
    {
        h.kind = Heard::Kind::chord;
        h.hz = 20000.0f;
        for (auto& p : peaks) if (p.level > peaks[0].level * 0.15f) h.hz = std::min (h.hz, p.hz);
    }
    if (h.hz > 0.0f) h.midi = (int) std::lround (69.0 + 12.0 * std::log2 (h.hz / 440.0));

    h.brightHz = findBrightness (x, rate, h.segments[main].start, h.segments[main].end);

    // Does the end run on into the start?
    const int edge = (int) (rate * 0.01);
    const double whole = power (x, 0, length);
    if (length > rate * 0.2 && ! (starts.front() > edge) && power (x, length - edge, length) > whole * 0.01 && power (x, 0, edge) > whole * 0.01)
    {
        double steps = 0.0;
        for (int i = 1; i < edge; ++i)
            steps = std::max ({ steps, std::abs ((double) x[(size_t) i] - x[(size_t) i - 1]), std::abs ((double) x[(size_t) (length - i)] - x[(size_t) (length - i - 1)]) });
        h.loops = std::abs ((double) x.front() - x.back()) <= 1.2 * steps;
    }

    // High notes beat faster than low ones at the same detune, chords beat by themselves already, and a short
    // sound is over before slow beats have started.
    const double seconds = (h.segments[main].end - h.segments[main].start) / rate;
    double cents = 12.0 * std::pow (220.0 / std::max (40.0f, h.hz > 0.0f ? h.hz : 220.0f), 0.3);
    if (h.kind == Heard::Kind::chord) cents *= 0.85;
    if (seconds < 0.5) cents *= 1.3;
    h.detune = (float) std::round (std::clamp (cents, 6.0, 24.0));
    return h;
}
} // namespace uni
