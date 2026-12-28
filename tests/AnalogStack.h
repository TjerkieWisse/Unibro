#pragma once

#include "core/Synth.h"

#include <functional>

// An old synth with all its voices on one key, simulated the way the literature describes it: every voice has
// three oscillators that are never quite in tune, and a ladder filter that bends (Huovilainen, 2004); the sum
// goes through one circuit that bends too. It's slow and only knows its own sawtooth. The engine, which only
// has a recording of a single oscillator, is measured against it.
namespace stack
{
using namespace uni;
constexpr double rate = 48000.0;

inline double envelope (double t) { return t < 0.004 ? t / 0.004 : t < 1.9 ? 0.6 + 0.4 * std::exp (-t / 0.4) : 0.6 * std::exp (-(t - 1.9) / 0.03); }

inline void addSaw (std::vector<double>& out, double hz, double cents, double wander, Random& random)
{
    const double slow = random.between (0.05f, 0.5f), start = random.between (0.0f, 6.28f);
    double at = random.unit();
    for (size_t i = 0; i < out.size(); ++i)
    {
        const double step = hz * ratio (cents + wander * std::sin (2.0 * pi * slow * (double) i / rate + start)) / rate;
        at += step;
        at -= std::floor (at);
        double v = 1.0 - 2.0 * at;
        if (at < step) { const double u = at / step; v += u + u - u * u - 1.0; } // (its corners rounded off: no aliasing)
        else if (at > 1.0 - step) { const double u = (at - 1.0) / step; v += u * u + u + u + 1.0; }
        out[i] += 0.5 * v;
    }
}

inline void ladder (std::vector<double>& x, const std::function<double (double)>& cutoff, double feedback, double drive)
{
    double stage[4] = {}, last = 0.0;
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double g = 1.0 - std::exp (-2.0 * pi * std::min (18000.0, cutoff ((double) i / rate)) / (4.0 * rate));
        for (int part = 1; part <= 4; ++part) // at four times the rate
        {
            double u = std::tanh (drive * (last + (x[i] - last) * part / 4.0) * (1.0 + feedback) - feedback * stage[3]);
            for (auto& s : stage) { s += g * (u - std::tanh (s)); u = std::tanh (s); }
        }
        last = x[i];
        x[i] = stage[3] / drive;
    }
}

// One oscillator, as the engine gets it.
inline Audio single (double hz)
{
    auto a = synth::empty (2.0);
    Random random (1);
    std::vector<double> x (a.channels[0].size(), 0.0);
    addSaw (x, hz, 0.0, 0.0, random);
    for (size_t i = 0; i < x.size(); ++i) a.channels[0][i] = (float) (0.5 * x[i] * envelope ((double) i / rate));
    return a;
}

// Three voices, so nine oscillators. The same settings as the engine's Analog at 65%.
inline Channel play (double hz, double detune, std::uint32_t seed)
{
    constexpr double analog = 0.65;
    Random random (seed);
    std::vector<double> all ((size_t) (2.0 * rate), 0.0);
    for (int voice = 0; voice < 3; ++voice)
    {
        std::vector<double> x (all.size(), 0.0);
        for (int o = -1; o <= 1; ++o)
            addSaw (x, hz, 0.9 * o * detune + random.between (-1.0f, 1.0f) * (0.15 * detune + 3.0 * analog) + random.between (-4.0f, 4.0f) * analog, 1.2 * analog, random);
        const double offset = analog * random.between (-0.24f, 0.24f), opening = analog * random.between (0.7f, 1.1f), pace = random.between (0.16f, 0.42f);
        ladder (x, [&] (double t) { return std::exp2 (14.7 - (5.2 - analog) * analog + std::log2 (hz / 110.0) / 3.0 + offset + opening * std::exp (-t / pace)); }, 1.0, 0.45);
        for (size_t i = 0; i < x.size(); ++i) all[i] += x[i] * envelope ((double) i / rate);
    }
    double level = 0.0;
    for (double v : all) level += v * v;
    level = std::sqrt (level / (double) all.size());
    Channel out;
    for (double v : all) out.push_back ((float) std::tanh (0.5 * v / level));
    return out;
}
} // namespace stack
