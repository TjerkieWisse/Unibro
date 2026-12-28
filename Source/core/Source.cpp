#include "Source.h"
#include "Dsp.h"

namespace uni
{
namespace
{
constexpr double fadeStep = 0.005;

// How loud the loud parts are: nine out of ten moments are softer.
float loudness (const Channel& x, double rate)
{
    const size_t block = std::max<size_t> (1, (size_t) (rate * 0.03));
    std::vector<double> levels;
    for (size_t i = 0; i < x.size(); i += block)
    {
        double sum = 0.0;
        const size_t end = std::min (x.size(), i + block);
        for (size_t j = i; j < end; ++j) sum += (double) x[j] * x[j];
        levels.push_back (sum / (double) (end - i));
    }
    const auto loud = levels.begin() + (std::ptrdiff_t) (levels.size() * 9 / 10);
    std::nth_element (levels.begin(), loud, levels.end());
    return (float) std::sqrt (*loud);
}
} // namespace

std::shared_ptr<const Source> Source::recording (std::shared_ptr<const Audio> audio, const Heard& heard)
{
    if (audio == nullptr || audio->length() < 32 || heard.kind == Heard::Kind::silence) return nullptr;
    auto s = std::make_shared<Source>();
    s->original = audio;
    s->rate = audio->rate;
    s->length = audio->length();
    s->loops = heard.loops;
    s->tuned = heard.kind != Heard::Kind::noise;
    for (auto& g : heard.segments)
    {
        const float hz = heard.kind == Heard::Kind::note && heard.segments.size() == 1 ? heard.hz : g.pitch();
        s->gates.push_back ({ g.start, g.end, hz, g.attack });
    }
    const size_t length = (size_t) s->length;
    s->mono.assign (length, 0.0f);
    for (auto& c : audio->channels) for (size_t i = 0; i < length; ++i) s->mono[i] += c[i] / (float) audio->width();
    float loudest = 0.0f;
    for (auto& c : audio->channels) loudest = std::max (loudest, loudness (c, s->rate));
    s->level = std::max (1.0e-6f, loudest);

    // Long recordings are kept at twice their rate instead of four times: that's enough for what you can hear.
    s->times = s->rate > 90000.0 ? 1 : s->length < 25 * s->rate ? 4 : 2;
    static const Interpolator between;
    for (auto& c : audio->channels)
    {
        constexpr int margin = Interpolator::taps;
        const int around = margin + spare;
        Channel padded (length + 2 * (size_t) around, 0.0f), out ((size_t) (s->length * s->times + 2 * spare));
        for (int i = -around; i < s->length + around; ++i)
        {
            const int at = s->loops ? ((i % s->length) + s->length) % s->length : i;
            if (at >= 0 && at < s->length) padded[(size_t) (i + around)] = c[(size_t) at];
        }
        between.read (padded.data(), around - (double) spare / s->times, 1.0 / s->times, out.data(), (int) out.size());
        s->fine.push_back (std::move (out));
    }

    // Per note, how far it has died away.
    const size_t steps = (size_t) ((double) s->length / (s->rate * fadeStep)) + 1;
    s->fade.assign (steps, 0.0f);
    std::vector<float> power (steps, 0.0f);
    for (size_t i = 0; i < steps; ++i)
    {
        const int middle = (int) ((double) i * s->rate * fadeStep), half = (int) (s->rate * 0.012);
        double sum = 0.0;
        for (int j = std::max (0, middle - half); j < std::min (s->length, middle + half); ++j) sum += (double) s->mono[(size_t) j] * s->mono[(size_t) j];
        power[i] = (float) sum;
    }
    for (auto& g : s->gates)
    {
        const size_t from = (size_t) (g.start / (s->rate * fadeStep)), to = std::min (steps, (size_t) (g.end / (s->rate * fadeStep)) + 1);
        float peak = 0.0f;
        for (size_t i = from; i < to; ++i)
        {
            peak = std::max (peak, power[i]);
            s->fade[i] = peak > 0.0f ? std::max (-7.0f, 0.5f * std::log2 (std::max (1.0e-9f, power[i] / peak))) : 0.0f;
        }
    }
    return s;
}

std::shared_ptr<const Source> Source::oscillators()
{
    auto s = std::make_shared<Source>();
    // In sixteenths at 112 beats a minute: which key, when, how long.
    struct Step { int key, at, lasts; };
    const double sixteenth = s->rate * 60.0 / 112.0 / 4.0;
    for (const Step n : { Step { 33, 0, 3 }, { 33, 4, 2 }, { 45, 6, 2 }, { 33, 8, 3 }, { 36, 12, 2 }, { 31, 14, 2 }, { 33, 16, 12 } })
        s->gates.push_back ({ (int) (n.at * sixteenth), (int) ((n.at + n.lasts) * sixteenth), (float) (440.0 * std::exp2 ((n.key - 69) / 12.0)), true });
    s->length = (int) (30 * sixteenth);
    return s;
}

double Source::splice (double from, double around, double reach, float& alike) const
{
    const int skip = std::max (2, (int) std::lround (rate / 24000.0));
    const int window = std::max (16, (int) (rate * 0.012)) / skip, lags = std::max (1, (int) (reach * 2.0) / skip);
    const auto at = [&] (int i) -> float
    {
        if (loops) i = ((i % length) + length) % length;
        return i >= 0 && i < length ? mono[(size_t) i] : 0.0f;
    };
    const int here = (int) std::lround (from), first = (int) std::lround (around - reach);
    float pattern[2048], wide[8192];
    const int n = std::min (window, 2048), m = std::min (lags, 8192 - n);
    double energy = 1.0e-12;
    for (int i = 0; i < n; ++i) { pattern[i] = at (here + i * skip); energy += pattern[i] * pattern[i]; }
    for (int i = 0; i < n + m; ++i) wide[i] = at (first + i * skip);
    double there = 1.0e-12;
    for (int i = 0; i < n; ++i) there += wide[i] * wide[i];
    std::vector<float>::size_type best = 0;
    double score = -2.0, before = 0.0, after = 0.0, last = 0.0;
    bool next = false;
    for (int lag = 0; lag < m; ++lag)
    {
        float sums[8] = {};
        int i = 0;
        for (; i + 8 <= n; i += 8) for (int j = 0; j < 8; ++j) sums[j] += pattern[i + j] * wide[lag + i + j];
        double sum = 0.0;
        for (float s : sums) sum += s;
        for (; i < n; ++i) sum += pattern[i] * wide[lag + i];
        const double now = sum / std::sqrt (energy * there);
        if (next) { after = now; next = false; }
        if (now > score) { score = now; best = (size_t) lag; before = last; next = true; after = now; }
        last = now;
        there = std::max (1.0e-12, there + (double) wide[lag + n] * wide[lag + n] - (double) wide[lag] * wide[lag]);
    }
    alike = (float) std::clamp (score, 0.0, 1.0);
    const double bend = before - 2.0 * score + after;
    const double part = bend < -1.0e-9 && best > 0 && (int) best < m - 1 ? std::clamp (0.5 * (before - after) / bend, -0.5, 0.5) : 0.0;
    return first + ((double) best + part) * skip + (from - here);
}
} // namespace uni
