#include "UnisonMaker.h"
#include "Caster.h"
#include "Dsp.h"
#include "Parallel.h"


namespace uni
{
namespace
{
int sizeFor (double rate, int at48k) { return rate > 130000.0 ? at48k * 4 : rate > 64000.0 ? at48k * 2 : at48k; }

const Interpolator& interpolator()
{
    static const Interpolator i;
    return i;
}

// A moment of the analysis: the overtones, and which stretch of the spectrum belongs to each.
struct Frame
{
    std::vector<int> edges;    // overtone i has the bins from edges[i] to edges[i + 1]
    std::vector<int> from;     // which overtone it was in the frame before
    std::vector<float> turned; // how far its wave went round since then (radians)
    std::vector<float> hz;
};

struct Part
{
    int start = 0, end = 0, fadeIn = 0, fadeOut = 0; // samples; the fades are just before start and end
    double pitch = 220.0;
    std::vector<Channel> audio;                      // from start - pad to end + pad
    std::vector<Frame> frames;                       // one every hop, from start
};

struct Analysis
{
    int size = 0, hop = 0, pad = 0, length = 0, seam = 0;
    double rate = 48000.0;
    std::vector<float> window;
    std::vector<Part> parts;
};

float gate (const Part& p, int at)
{
    if (at < p.start - p.fadeIn || at >= p.end) return 0.0f;
    float g = 1.0f;
    if (at < p.start) g = (float) std::sin (0.5 * pi * (at - p.start + p.fadeIn + 0.5) / p.fadeIn);
    if (p.fadeOut > 0 && at >= p.end - p.fadeOut) g *= (float) std::cos (0.5 * pi * (at - p.end + p.fadeOut + 0.5) / p.fadeOut);
    return g;
}

void findOvertones (Part& part, const Analysis& a)
{
    Fft fft (a.size);
    const int bins = fft.bins(), channels = (int) part.audio.size();
    std::vector<float> in ((size_t) a.size), magnitude ((size_t) bins);
    std::vector<std::vector<float>> re ((size_t) channels, std::vector<float> ((size_t) bins)), im = re, phase = re, before = re, level = re;
    std::vector<int> owner ((size_t) bins, 0), ownerBefore;
    const int frames = (part.end - part.start + a.hop - 1) / a.hop + 1;
    for (int f = 0; f < frames; ++f)
    {
        const int centre = a.pad + f * a.hop;
        std::fill (magnitude.begin(), magnitude.end(), 0.0f);
        for (size_t c = 0; c < (size_t) channels; ++c)
        {
            // Turned round so that the middle of the window is at 0: a phase is then that of the middle.
            for (int i = 0; i < a.size; ++i) in[(size_t) ((i + a.size / 2) % a.size)] = part.audio[c][(size_t) (centre - a.size / 2 + i)] * a.window[(size_t) i];
            fft.forward (in.data(), re[c].data(), im[c].data());
            for (size_t k = 0; k < (size_t) bins; ++k)
            {
                level[c][k] = re[c][k] * re[c][k] + im[c][k] * im[c][k];
                magnitude[k] += level[c][k];
            }
        }
        Frame frame;
        std::vector<int> peaks;
        for (int k = 2; k + 2 < bins; ++k)
        {
            const float m = magnitude[(size_t) k];
            if (m > magnitude[(size_t) k - 1] && m >= magnitude[(size_t) k + 1] && m > magnitude[(size_t) k - 2] && m >= magnitude[(size_t) k + 2]) peaks.push_back (k);
        }
        if (peaks.empty()) peaks.push_back (2);
        frame.edges.push_back (0);
        for (size_t i = 0; i + 1 < peaks.size(); ++i)
        {
            int lowest = peaks[i];
            for (int k = peaks[i]; k <= peaks[i + 1]; ++k) if (magnitude[(size_t) k] < magnitude[(size_t) lowest]) lowest = k;
            frame.edges.push_back (lowest);
        }
        frame.edges.push_back (bins);
        for (size_t i = 0; i < peaks.size(); ++i)
        {
            const auto k = (size_t) peaks[i];
            const auto c = (size_t) (channels > 1 && level[1][k] > level[0][k] ? 1 : 0);
            const float below = toDb (magnitude[k - 1]), here = toDb (magnitude[k]), above = toDb (magnitude[k + 1]);
            const float offset = std::clamp (0.5f * (below - above) / std::min (-1.0e-6f, below - 2.0f * here + above), -0.5f, 0.5f);
            frame.hz.push_back ((float) (((double) k + offset) * a.rate / a.size));
            if (f > 0)
            {
                const double expected = 2.0 * pi * (double) k * a.hop / a.size;
                const double now = std::atan2 (im[c][k], re[c][k]), then = std::atan2 (before[c][k], phase[c][k]);
                frame.turned.push_back ((float) (expected + wrap (now - then - expected)));
                frame.from.push_back (ownerBefore[k]);
            }
        }
        for (size_t i = 0; i < peaks.size(); ++i)
            for (int k = frame.edges[i]; k < frame.edges[i + 1]; ++k) owner[(size_t) k] = (int) i;
        ownerBefore = owner;
        phase = re;   // (the frame before, as real and imaginary parts)
        before = im;
        part.frames.push_back (std::move (frame));
    }
}

Analysis analyse (const Audio& notes, const Heard& heard)
{
    Analysis a;
    a.rate = notes.rate;
    a.size = sizeFor (notes.rate, 8192);
    a.hop = a.size / 4;
    a.pad = a.size;
    a.length = notes.length();
    a.window = hann (a.size);
    // A loop's voices have to arrive where they started. They're made a bit longer, and the extra goes
    // under the start.
    a.seam = heard.loops ? std::min (a.length / 4, (int) (notes.rate * 0.06)) : 0;
    const int fade = std::max (1, (int) (notes.rate * 0.003));
    for (size_t i = 0; i < heard.segments.size(); ++i)
    {
        Part p;
        const bool last = i + 1 == heard.segments.size();
        p.start = heard.segments[i].start;
        p.pitch = heard.segments[i].pitch();
        p.end = last ? a.length + a.seam : heard.segments[i + 1].start;
        p.fadeIn = std::min (fade, p.start);
        p.fadeOut = last ? 0 : std::min (fade, p.end);
        a.parts.push_back (std::move (p));
    }
    forEach ((int) a.parts.size(), [&] (int i)
    {
        auto& p = a.parts[(size_t) i];
        for (auto& source : notes.channels)
        {
            Channel c ((size_t) (p.end - p.start + 2 * a.pad), 0.0f);
            for (size_t n = 0; n < c.size(); ++n)
            {
                int at = p.start - a.pad + (int) n;
                // The last part of a loop goes on into the start, and its first part comes from the end.
                const bool open = a.seam > 0 && ((at >= p.end && p.end > a.length) || (at < 0 && p.start < fade));
                const float g = open ? 1.0f : gate (p, at);
                if (a.seam > 0) at = (at % a.length + a.length) % a.length;
                if (g > 0.0f && at >= 0 && at < a.length) c[n] = source[(size_t) at] * g;
            }
            p.audio.push_back (std::move (c));
        }
        findOvertones (p, a);
    });
    return a;
}

// Slow wandering, in cents. Never repeats within a sound, and always the same for the same voice. An old
// oscillator that has warmed up mostly keeps its own error (that's Voice::tune) and moves only a little.
struct Wander
{
    Wander (std::uint32_t seed, float amount)
    {
        Random random (seed);
        for (auto& w : waves) w = { random.between (0.06f, 0.55f), random.between (0.0f, 6.283f), amount * random.between (0.5f, 1.0f) };
    }
    double at (double seconds) const
    {
        double sum = 0.0;
        for (auto& w : waves) if (w.depth != 0.0f) sum += w.depth * std::sin (2.0 * pi * w.hz * seconds + w.phase);
        return sum;
    }
    struct Wave { float hz, phase, depth; } waves[3];
};

// A voice's own low-pass: four stages in a row with a bit of feedback, which makes 24 dB per octave. Every
// voice's is set a little differently and closes at its own pace, as parts are never exactly the same.
struct Ladder
{
    Ladder (std::uint32_t seed, float amount, bool closes) : analog (amount)
    {
        Random random (seed ^ 0x5bd1e995u);
        offset = analog * random.between (-0.24f, 0.24f);
        opening = closes ? analog * random.between (0.7f, 1.1f) : 0.0f;
        pace = random.between (0.16f, 0.42f);
    }
    // In Hz, for a note of `pitch` that started so many seconds ago: at the usual setting it closes to 3.4 kHz
    // for an A2, at the full one to 1.4 kHz. It follows the keys by a third, one of a Minimoog's settings.
    double cutoff (double pitch, double seconds) const
    {
        const double octaves = 14.7 - (5.2 - analog) * analog + std::log2 (pitch / 110.0) / 3.0 + offset + opening * std::exp (-std::max (0.0, seconds) / pace);
        return std::exp2 (octaves);
    }
    static void filter (float* re, float* im, int bins, double binHz, double cutoff)
    {
        constexpr float feedback = 1.0f; // a rise of 2 dB before it falls off (at 4 it would sing by itself)
        const float scale = (float) (binHz * binHz / (cutoff * cutoff));
        for (int k = 0; k < bins; ++k)
        {
            // How loud (1 + jx)^4 + feedback is, with u = x^2. No turning: every voice has its own phase as it is.
            const float u = scale * (float) k * (float) k, a = 1.0f + feedback - 6.0f * u + u * u, b = 1.0f - u;
            const float g = (1.0f + feedback) / std::sqrt (a * a + 16.0f * u * b * b);
            re[k] *= g;
            im[k] *= g;
        }
    }
    const float analog;
    float offset, opening, pace;
};

// Adds the voice to nothing: returns it as it is, a bit longer than the sound when that loops.
std::vector<Channel> sing (const Analysis& a, const Voice& voice, const Wander& wander, const Ladder& ladder, const std::function<bool()>& cancelled)
{
    const size_t channels = a.parts.empty() ? 0 : a.parts[0].audio.size();
    std::vector<Channel> out (channels, Channel ((size_t) (a.length + a.seam), 0.0f));
    Fft fft (a.size);
    const int bins = fft.bins(), half = a.size / 2;
    std::vector<float> grain ((size_t) a.size), folded ((size_t) a.size), re ((size_t) bins), im ((size_t) bins);
    std::vector<double> turn, turnBefore;
    std::vector<float> cosines, sines;
    for (size_t part = 0; part < a.parts.size(); ++part)
    {
        const auto& p = a.parts[part];
        const int span = p.end - p.start + 2 * a.pad;
        std::vector<Channel> sum (channels, Channel ((size_t) span, 0.0f));
        std::vector<float> weight ((size_t) span, 0.0f);
        double ratioBefore = 1.0;
        for (size_t f = 0; f < p.frames.size(); ++f)
        {
            if (cancelled && f % 16 == 0 && cancelled()) return {};
            const auto& frame = p.frames[f];
            const int centre = a.pad + (int) f * a.hop;
            const double r = ratio (voice.cents + voice.tune[part] + wander.at ((p.start + (double) f * a.hop) / a.rate));
            const double cutoff = ladder.analog > 0.0f ? ladder.cutoff (p.pitch, (double) f * a.hop / a.rate) : 0.0;
            const size_t overtones = frame.hz.size();
            turn.assign (overtones, 0.0);
            cosines.resize (overtones);
            sines.resize (overtones);
            for (size_t i = 0; i < overtones; ++i)
            {
                // A detuned oscillator is one that keeps turning a bit faster or slower than the original.
                turn[i] = f == 0 ? -2.0 * pi * frame.hz[i] * voice.shift[part]
                                 : turnBefore[(size_t) frame.from[i]] + (0.5 * (r + ratioBefore) - 1.0) * frame.turned[i];
                cosines[i] = (float) std::cos (turn[i]);
                sines[i] = (float) std::sin (turn[i]);
            }
            turnBefore = turn;
            ratioBefore = r;
            for (size_t c = 0; c < channels; ++c)
            {
                // The grain itself is read at the voice's own speed, so within it the pitch is exactly right.
                interpolator().read (p.audio[c].data(), centre - half * r, r, grain.data(), a.size);
                for (int i = 0; i < half; ++i)
                {
                    folded[(size_t) (i + half)] = grain[(size_t) i] * a.window[(size_t) i];
                    folded[(size_t) i] = grain[(size_t) (i + half)] * a.window[(size_t) (i + half)];
                }
                fft.forward (folded.data(), re.data(), im.data());
                for (size_t i = 0; i < overtones; ++i)
                {
                    const int from = std::min (bins, (int) std::lround (frame.edges[i] * r));
                    const int to = i + 1 == overtones ? bins : std::min (bins, (int) std::lround (frame.edges[i + 1] * r));
                    const float co = cosines[i], si = sines[i];
                    float *x = re.data(), *y = im.data();
                    for (int k = from; k < to; ++k)
                    {
                        const float u = x[k], v = y[k];
                        x[k] = u * co - v * si;
                        y[k] = u * si + v * co;
                    }
                }
                if (cutoff > 0.0) Ladder::filter (re.data(), im.data(), bins, a.rate / a.size, cutoff);
                im[0] = im[(size_t) bins - 1] = 0.0f;
                fft.inverse (re.data(), im.data(), folded.data());
                float* s = sum[c].data() + centre - half;
                for (int i = 0; i < half; ++i)
                {
                    s[i] += folded[(size_t) (i + half)] * a.window[(size_t) i];
                    s[i + half] += folded[(size_t) i] * a.window[(size_t) (i + half)];
                }
            }
            for (int i = 0; i < a.size; ++i) weight[(size_t) (centre - half + i)] += a.window[(size_t) i] * a.window[(size_t) i];
        }
        for (int at = std::max (0, p.start - p.fadeIn); at < std::min (p.end, a.length + a.seam); ++at)
        {
            const auto n = (size_t) (at - p.start + a.pad);
            const float g = gate (p, at) / std::max (0.35f, weight[n]);
            for (size_t c = 0; c < channels; ++c) out[c][(size_t) at] += sum[c][n] * g;
        }
    }
    return out;
}

Wander wanderOf (const Voice& v, float analog) { return { v.seed, analog * (1.0f + 0.06f * std::abs (v.cents)) }; }

// (A sound that just goes round has no beginning, so nothing opens there.)
Ladder ladderOf (std::uint32_t seed, float analog, const Heard& heard) { return { seed, analog, ! heard.loops || heard.segments.size() > 1 }; }

// Lays the extra bit at the end over the start. `same`: the two are the same wave, and not just the same sound.
void closeLoop (std::vector<Channel>& voice, const Analysis& a, bool same)
{
    for (auto& c : voice)
    {
        for (int i = 0; i < a.seam; ++i)
        {
            const double u = 0.5 * pi * (i + 0.5) / a.seam;
            const double in = same ? std::sin (u) * std::sin (u) : std::sin (u), out = same ? 1.0 - in : std::cos (u);
            c[(size_t) i] = (float) (c[(size_t) i] * in + c[(size_t) (a.length + i)] * out);
        }
        c.resize ((size_t) a.length);
    }
}

// How much energy there is, with highs and lows counted as much as ears do (the K curve of ITU-R BS.1770).
struct Ear
{
    explicit Ear (double rate)
    {
        const auto w = [&] (double hz) { return std::tan (pi * std::min (hz, 0.45 * rate) / rate); };
        {
            const double k = w (1681.97), q = 0.70718, high = std::pow (10.0, 4.0 / 20.0), band = std::pow (high, 0.4996667), n = 1.0 + k / q + k * k;
            shelf = { (high + band * k / q + k * k) / n, 2.0 * (k * k - high) / n, (high - band * k / q + k * k) / n, 2.0 * (k * k - 1.0) / n, (1.0 - k / q + k * k) / n };
        }
        const double k = w (38.135), q = 0.50033, n = 1.0 + k / q + k * k;
        rumble = { 1.0, -2.0, 1.0, 2.0 * (k * k - 1.0) / n, (1.0 - k / q + k * k) / n };
    }
    double operator() (float x)
    {
        const double y = rumble (shelf (x));
        return y * y;
    }
    struct Filter
    {
        double b0, b1, b2, a1, a2, z1 = 0.0, z2 = 0.0;
        double operator() (double x)
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };
    Filter shelf, rumble;
};

double energy (const Audio& a)
{
    double sum = 0.0;
    for (auto& c : a.channels) { Ear ear (a.rate); for (float s : c) sum += ear (s); }
    return sum;
}

// The usual settings: what the circuit is tuned for.
constexpr float usualBlend = 0.75f, usualWidth = 0.45f;

// Sets the circuit for this sound: how hard it's driven goes by how loud the stack gets, not by how loud the
// file happens to be.
void warmUp (Stems& s, float analog, const Heard& heard)
{
    const auto b = balance (s, usualBlend, usualWidth);
    if (b.on == 0.0f) return;
    const int length = s.original->length(), block = std::max (1, (int) (s.original->rate * 0.03));
    std::vector<double> levels;
    double was = 0.0;
    for (size_t side = 0; side < 2; ++side)
    {
        const Stack stack (s, b, side);
        const size_t c = std::min (side, s.notes->channels.size() - 1);
        Ear ear (s.original->rate);
        double sum = 0.0;
        for (int i = 0; i < length; ++i)
        {
            sum += (double) stack[i] * stack[i];
            was += ear (s.notes->channels[c][(size_t) i] + s.lows->channels[c][(size_t) i]);
            if (i % block == block - 1 || i == length - 1) { levels.push_back (sum / block); sum = 0.0; }
        }
    }
    const auto loud = levels.begin() + (std::ptrdiff_t) (levels.size() * 9 / 10);
    std::nth_element (levels.begin(), loud, levels.end());
    const double level = std::sqrt (*loud);
    if (level < 1.0e-5) return;
    // One key goes into it at a time. Notes that go through it together growl at each other, so chords go easy.
    s.drive = (float) (std::pow (analog, 1.6) * (heard.kind == Heard::Kind::note ? 1.0 : 0.6) / level);
    double is = 0.0;
    const Warmth warmth { s.drive };
    for (size_t side = 0; side < 2; ++side)
    {
        const Stack stack (s, b, side);
        Ear ear (s.original->rate);
        float before = s.loops ? stack[length - 1] : 0.0f;
        for (int i = 0; i < length; ++i) { const float now = stack[i]; is += ear (warmth (now, before)); before = now; }
    }
    if (is > 1.0e-12) s.makeup = (float) std::sqrt (was / is);
}
} // namespace

UnisonMaker::Played UnisonMaker::playedIn (const Audio& audio, float splitHz)
{
    // What's played is steady from one moment to the next; a hit is the same across the spectrum. Comparing
    // each spot with its neighbours in time and in pitch tells which it is (Fitzgerald, 2010).
    const int n = sizeFor (audio.rate, 2048), hop = n / 4, length = audio.length(), frames = length / hop + 5, bins = n / 2 + 1;
    static constexpr int across = 13, along = 17;
    const auto window = hann (n);
    std::vector<float> level ((size_t) frames * (size_t) bins, 0.0f);
    constexpr int batch = 64;
    const int batches = (frames + batch - 1) / batch;
    const auto grab = [&] (const Channel& x, int f, float* in)
    {
        for (int i = 0; i < n; ++i)
        {
            const int at = (f - 2) * hop + i;
            in[i] = at >= 0 && at < length ? x[(size_t) at] * window[(size_t) i] : 0.0f;
        }
    };
    forEach (batches, [&] (int b)
    {
        Fft fft (n);
        std::vector<float> in ((size_t) n), re ((size_t) bins), im ((size_t) bins);
        for (int f = b * batch; f < std::min (frames, (b + 1) * batch); ++f)
        {
            float* row = &level[(size_t) f * (size_t) bins];
            for (auto& x : audio.channels)
            {
                grab (x, f, in.data());
                fft.forward (in.data(), re.data(), im.data());
                for (int k = 0; k < bins; ++k) row[k] += re[(size_t) k] * re[(size_t) k] + im[(size_t) k] * im[(size_t) k];
            }
        }
    });

    const Audio silent { audio.rate, std::vector<Channel> ((size_t) audio.width(), Channel ((size_t) length, 0.0f)) };
    Played played { silent, silent };
    Turns adding;
    const float half = (float) (splitHz * n / audio.rate);
    forEach (batches, [&] (int b)
    {
        Fft fft (n);
        std::vector<float> in ((size_t) n), re ((size_t) bins), im ((size_t) bins), mask ((size_t) bins), below ((size_t) bins), lowRe, lowIm;
        const int first = b * batch, last = std::min (frames, first + batch), offset = (first - 2) * hop;
        std::vector<Channel> sum ((size_t) audio.width(), Channel ((size_t) ((last - first) * hop + n), 0.0f)), low = sum;
        const int lowest = std::min (bins, (int) (half * 1.25f) + 2);
        float around[along];
        for (int f = first; f < last; ++f)
        {
            const float* row = &level[(size_t) f * (size_t) bins];
            for (int k = 0; k < bins; ++k)
            {
                int count = 0;
                for (int g = std::max (0, f - across / 2); g <= std::min (frames - 1, f + across / 2); ++g) around[count++] = level[(size_t) g * (size_t) bins + (size_t) k];
                std::nth_element (around, around + count / 2, around + count);
                const float steady = around[count / 2] * 5.0f; // (in favour of notes: a synth's own bite should stay with it)
                count = 0;
                for (int j = std::max (0, k - along / 2); j <= std::min (bins - 1, k + along / 2); ++j) around[count++] = row[j];
                std::nth_element (around, around + count / 2, around + count);
                const float sudden = around[count / 2];
                // From nothing at 0.8 times the split to everything at 1.25 times.
                const float up = std::clamp ((float) (std::log2 (std::max (0.01f, (float) k / half)) / 0.644 + 0.5), 0.0f, 1.0f);
                const float share = steady / (steady + sudden + 1.0e-20f), high = up * up * (3.0f - 2.0f * up);
                mask[(size_t) k] = share * high;
                below[(size_t) k] = k < 2 ? 0.0f : share * (1.0f - high); // (from about 30 Hz)
            }
            for (size_t c = 0; c < sum.size(); ++c)
            {
                grab (audio.channels[c], f, in.data());
                fft.forward (in.data(), re.data(), im.data());
                lowRe.assign ((size_t) bins, 0.0f);
                lowIm.assign ((size_t) bins, 0.0f);
                for (size_t k = 0; k < (size_t) lowest; ++k) { lowRe[k] = re[k] * below[k]; lowIm[k] = im[k] * below[k]; }
                for (size_t k = 0; k < (size_t) bins; ++k) { re[k] *= mask[k]; im[k] *= mask[k]; }
                fft.inverse (re.data(), im.data(), in.data());
                for (int i = 0; i < n; ++i) sum[c][(size_t) ((f - first) * hop + i)] += in[(size_t) i] * window[(size_t) i] / 1.5f;
                fft.inverse (lowRe.data(), lowIm.data(), in.data());
                for (int i = 0; i < n; ++i) low[c][(size_t) ((f - first) * hop + i)] += in[(size_t) i] * window[(size_t) i] / 1.5f;
            }
        }
        const Turn mine (adding);
        for (size_t c = 0; c < sum.size(); ++c)
            for (size_t i = 0; i < sum[c].size(); ++i)
                if (const int at = offset + (int) i; at >= 0 && at < length)
                {
                    played.notes.channels[c][(size_t) at] += sum[c][i];
                    played.lows.channels[c][(size_t) at] += low[c][i];
                }
    });
    return played;
}

Audio UnisonMaker::voiceOf (const Audio& sound, const Heard& heard, const Voice& voice, float analog)
{
    const auto a = analyse (sound, heard);
    auto channels = sing (a, voice, wanderOf (voice, analog), ladderOf (voice.seed, analog, heard), {});
    if (a.seam > 0) closeLoop (channels, a, false);
    return { sound.rate, std::move (channels) };
}

struct UnisonMaker::Prepared
{
    std::shared_ptr<const Audio> original, notes, lows;
    double notesEnergy = 0.0;
    Heard heard;
    Analysis analysis;
};

std::shared_ptr<const UnisonMaker::Prepared> UnisonMaker::prepare (std::shared_ptr<const Audio> audio, const Heard& heard)
{
    if (audio == nullptr || audio->length() == 0 || heard.segments.empty()) return {};
    auto p = std::make_shared<Prepared>();
    auto played = playedIn (*audio, heard.splitHz);
    auto notes = std::make_shared<Audio> (std::move (played.notes));
    p->analysis = analyse (*notes, heard);
    p->notesEnergy = energy (*notes);
    p->original = std::move (audio);
    p->notes = std::move (notes);
    p->lows = std::make_shared<Audio> (std::move (played.lows));
    p->heard = heard;
    return p;
}

Stems UnisonMaker::make (const Prepared& prepared, const Settings& settings, const std::function<bool()>& cancelled)
{
    Stems s;
    const auto& audio = *prepared.original;
    const auto& analysis = prepared.analysis;
    auto voices = Caster::cast (prepared.heard, settings, audio.rate);
    const Audio silent { audio.rate, std::vector<Channel> ((size_t) audio.width(), Channel ((size_t) audio.length(), 0.0f)) };
    s.middle = s.sides = silent;
    Turns adding;
    std::vector<std::vector<Channel>> done (voices.size());
    size_t added = 0;
    const float analog = std::clamp (settings.analog, 0.0f, 1.0f);
    s.own = prepared.notes;
    forEach ((int) voices.size() + (analog > 0.0f ? 1 : 0), [&] (int i)
    {
        if (i == (int) voices.size())
        {
            // The original has a filter too, but stays in tune: it's what the others are heard against.
            Voice v;
            v.shift.assign (analysis.parts.size(), 0.0f);
            v.tune = v.shift;
            Audio own { audio.rate, sing (analysis, v, Wander (0, 0.0f), ladderOf ((std::uint32_t) settings.take + 77u, analog, prepared.heard), cancelled) };
            if (own.channels.empty()) return;
            if (analysis.seam > 0) closeLoop (own.channels, analysis, true);
            if (const double e = energy (own); e > 1.0e-12)
                for (auto& c : own.channels) for (auto& x : c) x *= (float) std::sqrt (prepared.notesEnergy / e);
            const Turn mine (adding);
            s.own = std::make_shared<Audio> (std::move (own));
            return;
        }
        auto& v = voices[(size_t) i];
        auto sung = sing (analysis, v, wanderOf (v, analog), ladderOf (v.seed, analog, prepared.heard), cancelled);
        if (sung.empty()) return;
        if (analysis.seam > 0) closeLoop (sung, analysis, false);
        constexpr int columns = 220;
        v.outline.assign (columns, 0.0f);
        const auto& x = sung[0];
        for (size_t n = 0; n < x.size(); ++n)
            if (auto& o = v.outline[n * columns / x.size()]; std::abs (x[n]) > std::abs (o)) o = x[n];
        // Added in their own order, whichever is ready first, so that the result is always the same.
        const Turn mine (adding);
        done[(size_t) i] = std::move (sung);
        while (added < done.size() && ! done[added].empty())
        {
            const auto& w = voices[added];
            for (size_t c = 0; c < s.middle.channels.size(); ++c)
                for (size_t n = 0; n < s.middle.channels[c].size(); ++n)
                {
                    s.middle.channels[c][n] += done[added][c][n] * w.gain;
                    s.sides.channels[c][n] += done[added][c][n] * w.gain * w.pan;
                }
            std::vector<Channel>().swap (done[added]);
            ++added;
        }
    });
    if (added < voices.size() || (cancelled && cancelled())) return {};
    s.voices = std::move (voices);
    s.notesEnergy = prepared.notesEnergy;
    s.middleEnergy = energy (s.middle);
    s.sidesEnergy = energy (s.sides);
    s.notes = prepared.notes;
    s.lows = prepared.lows;
    s.original = prepared.original;
    s.loops = prepared.heard.loops;
    if (analog > 0.0f) warmUp (s, analog, prepared.heard);
    return s;
}

Balance balance (const Stems& s, float blend, float width)
{
    blend = std::clamp (blend, 0.0f, 1.0f);
    width = std::clamp (width, 0.0f, 1.0f);
    const double added = s.middleEnergy + width * width * s.sidesEnergy;
    if (added <= 1.0e-12 || s.notesEnergy <= 1.0e-12) return {};
    Balance b;
    b.on = 1.0f;
    // The further it's blended in, the more of the original goes through the filter and the circuit as well.
    const float original = (float) std::cos (0.5 * pi * blend);
    b.notes = original * (1.0f - blend);
    b.own = original * blend;
    b.middle = (float) (std::sin (0.5 * pi * blend) * std::sqrt (s.notesEnergy / added));
    b.sides = b.middle * width;
    b.warmth.drive = s.drive * blend / usualBlend;
    b.makeup = 1.0f + (s.makeup - 1.0f) * std::pow (blend / usualBlend, 1.5f);
    return b;
}

Audio mixDown (const Stems& s, const Balance& b)
{
    if (! s.usable()) return { 48000.0, std::vector<Channel> (2) };
    const auto& original = s.original->channels;
    const int length = s.original->length();
    Audio out { s.original->rate, { original[0], original.back() } };
    if (b.on == 0.0f) return out;
    for (size_t side = 0; side < 2; ++side)
    {
        const size_t c = std::min (side, original.size() - 1);
        const auto &notes = s.notes->channels[c], &lows = s.lows->channels[c];
        const Stack stack (s, b, side);
        float before = s.loops ? stack[length - 1] : 0.0f;
        for (int i = 0; i < length; ++i)
        {
            const float now = stack[i];
            out.channels[side][(size_t) i] += b.on * (b.makeup * b.warmth (now, before) - lows[(size_t) i] - notes[(size_t) i]);
            before = now;
        }
    }
    return out;
}
} // namespace uni
