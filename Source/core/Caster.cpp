#include "Caster.h"
#include "Dsp.h"

#include <array>

namespace uni
{
namespace
{
constexpr int moments = 36;

// Where the voices sit, before anything random: in pairs around the original, like the JP-8000's (whose
// pairs are at 0.18, 0.57 and 1 of the full detune).
//
// An old synth with all of its voices on one key is tuned another way. Every voice has three oscillators: one
// in tune, one a bit above and one a bit below. So the voices come in three groups, and what sets those in a
// group apart is only that no two are ever quite in tune.
std::vector<Voice> lineUp (int count, float detune, float analog, Random& random)
{
    std::vector<Voice> voices ((size_t) count);
    const float groups = std::min (1.0f, analog / 0.6f);
    const int outside = (count + 1) / 3;
    for (int i = 0; i < count; ++i)
    {
        float place = count > 1 ? 2.0f * (float) i / (float) (count - 1) - 1.0f : 1.0f;
        // Even spacing makes all voices meet again and again: a pulse. So nothing is spaced evenly.
        const bool outer = i == 0 || i == count - 1;
        place += random.between (-1.0f, 1.0f) * (outer ? 0.04f : 0.32f / (float) std::max (2, count - 1));
        if (std::abs (place) < 0.06f) place = place < 0.0f ? -0.06f : 0.06f;
        const float group = i < outside ? -1.0f : i >= count - outside ? 1.0f : 0.0f;
        const float grouped = 0.9f * group * detune + random.between (-1.0f, 1.0f) * (0.15f * detune + 3.0f * analog);
        auto& v = voices[(size_t) i];
        v.cents = place * detune + groups * (grouped - place * detune);
        if (analog > 0.0f && std::abs (v.cents) < 1.2f) v.cents = v.cents < 0.0f ? -1.2f : 1.2f;
        v.gain = 1.0f + analog * random.between (-0.14f, 0.14f);
        v.seed = random.next();
        // One from each group goes on every card. (The original is the first card's middle one.)
        v.card = std::min (group < 0.0f ? i : group > 0.0f ? count - 1 - i : i - outside + 1, Caster::cards (count + 1) - 1);
    }
    // Left and right take turns from the outside in, such that neither ear hears a sharp or a flat chord.
    std::vector<size_t> order ((size_t) count);
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::sort (order.begin(), order.end(), [&] (size_t a, size_t b) { return std::abs (voices[a].cents) > std::abs (voices[b].cents); });
    float lean[2] = {};
    int filled[2] = {};
    const int start = random.unit() < 0.5f ? 0 : 1;
    for (size_t i = 0; i < order.size(); ++i)
    {
        auto& v = voices[order[i]];
        int side = std::abs (lean[0] + v.cents) < std::abs (lean[1] + v.cents) ? 0 : 1;
        if (i == 0) side = start;
        const int most = (count + 1) / 2;
        if (filled[side] >= most) side = 1 - side;
        lean[side] += v.cents;
        ++filled[side];
        const float depth = 1.0f - 0.4f * (float) i / (float) std::max<size_t> (1, order.size() - 1);
        v.pan = (side == 0 ? -1.0f : 1.0f) * depth;
    }
    return voices;
}

// How far a voice is out on this note: the same every time that note comes by, and different on the next key.
float tuneOf (const Voice& v, const Segment& s, float analog)
{
    const int key = (int) std::lround (12.0 * std::log2 (std::max (1.0f, s.pitch())));
    return analog * Random (v.seed + 977u * (std::uint32_t) key).between (-4.0f, 4.0f);
}

struct Prediction
{
    Prediction (const Segment& s, double seconds, float splitHz, float detune)
    {
        const double reach = std::clamp (seconds, 0.05, 2.0);
        for (int j = 0; j < moments; ++j) { const double u = (double) j / (moments - 1); times[(size_t) j] = reach * u * (0.3 + 0.7 * u); }
        double total = 0.0;
        for (auto& p : s.partials)
            if (p.hz > splitHz && partials.size() < 12) { partials.push_back (p); total += std::pow (p.level, 0.7); }
        for (auto& p : partials)
        {
            // Slow beats are heard as a sound that swells and falls away; fast ones only as shimmer. So the
            // slow ones count, and they're also the only ones that can be steered.
            const double beats = 2.0 * p.hz * (ratio (detune) - 1.0) / 5.0;
            powers.push_back (p.level * p.level);
            weights.push_back (std::pow (p.level, 0.7) / std::max (1.0e-12, total) / (1.0 + beats * beats));
        }
        for (double p : powers) sum += p;
    }

    // How a line-up sounds at the usual Blend and Width: every overtone's level over time, left, right and mono.
    double cost (const std::vector<Voice>& voices, size_t segment) const
    {
        if (partials.empty()) return 0.0;
        constexpr double centre = 0.4, width = 0.45; // (the usual Blend and Width)
        double all = 0.0;
        for (auto& v : voices) all += v.gain * v.gain * (1.0 + width * width * v.pan * v.pan);
        const double side = std::sqrt ((1.0 - centre * centre) / std::max (1.0e-9, all));
        double cost = 0.0;
        std::array<double, moments> left {}, right {}, both {};
        for (size_t p = 0; p < partials.size(); ++p)
        {
            std::array<double, moments> lr {}, li {}, rr {}, ri {};
            for (int j = 0; j < moments; ++j) { lr[(size_t) j] = centre; rr[(size_t) j] = centre; }
            for (auto& v : voices)
            {
                const double turn = 2.0 * pi * partials[p].hz * (ratio (v.cents + v.tune[segment]) - 1.0), start = -2.0 * pi * partials[p].hz * v.shift[segment];
                const double gl = side * v.gain * (1.0 - width * v.pan), gr = side * v.gain * (1.0 + width * v.pan);
                for (size_t j = 0; j < moments; ++j)
                {
                    const double angle = start + turn * times[j], c = std::cos (angle), s = std::sin (angle);
                    lr[j] += gl * c; li[j] += gl * s;
                    rr[j] += gr * c; ri[j] += gr * s;
                }
            }
            for (size_t j = 0; j < moments; ++j)
            {
                const double l = lr[j] * lr[j] + li[j] * li[j], r = rr[j] * rr[j] + ri[j] * ri[j];
                const double mr = 0.5 * (lr[j] + rr[j]), mi = 0.5 * (li[j] + ri[j]), m = mr * mr + mi * mi;
                left[j] += powers[p] * l;
                right[j] += powers[p] * r;
                both[j] += powers[p] * m;
                const double early = j < 5 ? 1.6 : 1.0;
                cost += early * weights[p] * (uneven (l) + uneven (r) + uneven (m * 1.4)) / 3.0;
            }
        }
        for (size_t j = 0; j < moments; ++j)
        {
            const double early = j < 5 ? 3.0 : 1.0;
            const double level = toDb ((left[j] + right[j]) / (2.0 * sum)), lean = toDb (left[j]) - toDb (right[j]), mono = toDb (1.4 * both[j] / sum);
            cost += early * (level * level / 9.0 + lean * lean / 16.0 + (mono < 0.0 ? mono * mono / 9.0 : 0.0));
        }
        return cost / moments;
    }

    // Dips are worse than swells: that's where a sound falls away.
    static double uneven (double power)
    {
        const double db = std::max (-24.0f, toDb (power));
        return db < 0.0 ? db * db / 36.0 : db * db / 60.0;
    }

    std::array<double, moments> times {};
    std::vector<Partial> partials;
    std::vector<double> powers, weights;
    double sum = 1.0e-12;
};

float shiftFor (Random& random) { return random.between (0.0f, 0.016f); }

void improve (std::vector<Voice>& voices, size_t segment, const Prediction& prediction, double& best, Random& random, int tries)
{
    for (int i = 0; i < tries; ++i)
    {
        auto& shift = voices[(size_t) (random.next() % voices.size())].shift[segment];
        const float old = shift;
        shift = shiftFor (random);
        if (const double cost = prediction.cost (voices, segment); cost < best) best = cost;
        else shift = old;
    }
}
} // namespace

double Caster::unevenness (const std::vector<Voice>& voices, const Segment& s, size_t segment, double seconds, float splitHz, float detune)
{
    return Prediction (s, seconds, splitHz, detune).cost (voices, segment);
}

std::vector<Voice> Caster::cast (const Heard& heard, const Settings& settings, double rate)
{
    const int count = std::clamp (settings.voices, 3, 16) - 1;
    Random random ((std::uint32_t) settings.take * 7919u + 17u);
    size_t main = 0;
    for (size_t i = 0; i < heard.segments.size(); ++i)
        if (heard.segments[i].end - heard.segments[i].start > heard.segments[main].end - heard.segments[main].start) main = i;
    const auto seconds = [&] (size_t i) { return (heard.segments[i].end - heard.segments[i].start) / rate; };

    // First the line-up itself, on the longest segment...
    const Prediction prediction (heard.segments[main], seconds (main), heard.splitHz, settings.detune);
    std::vector<Voice> best;
    double bestCost = 1.0e30;
    for (int i = 0; i < 90; ++i)
    {
        auto voices = lineUp (count, settings.detune, settings.analog, random);
        for (auto& v : voices)
        {
            v.shift.assign (heard.segments.size(), 0.0f);
            v.shift[main] = shiftFor (random);
            v.tune.clear();
            for (auto& s : heard.segments) v.tune.push_back (tuneOf (v, s, settings.analog));
        }
        if (const double cost = prediction.cost (voices, main); cost < bestCost) { bestCost = cost; best = std::move (voices); }
    }
    improve (best, main, prediction, bestCost, random, 110);
    // (Pressing the key again leaves the line-up as it is, so only the phases are drawn again.)
    if (settings.press > 0) random = Random ((std::uint32_t) settings.take * 7919u + 17u + 104729u * (std::uint32_t) settings.press);

    // ...then only new phases for every other attack, as a synth gives every note its own.
    const int tries = std::clamp (3000 / (int) heard.segments.size(), 20, 120);
    for (size_t s = 0; s < heard.segments.size(); ++s)
    {
        if (s == main && settings.press == 0) continue;
        const Prediction here (heard.segments[s], seconds (s), heard.splitHz, settings.detune);
        double cost = 1.0e30;
        for (int i = 0; i < tries / 2; ++i)
        {
            auto voices = best;
            for (auto& v : voices) v.shift[s] = shiftFor (random);
            if (const double c = here.cost (voices, s); c < cost) { cost = c; best = std::move (voices); }
        }
        improve (best, s, here, cost, random, tries / 2);
    }
    return best;
}
} // namespace uni
