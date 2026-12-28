#pragma once

#include "core/Synth.h"

#include <functional>

// An old synth with all its voices on one key, simulated the way the literature describes it: every voice card
// has three oscillators that are never quite in tune, one ladder filter (Huovilainen, 2004) and one amplifier;
// the sum goes through one circuit that bends too. It shares no code with the engine: this one solves the
// circuit's equations by brute force. It's slow and only knows its own sawtooth. The engine, which only has a
// recording of a single oscillator, is measured against it.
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

struct Parts { double feedback = 1.0, drive = 0.5, lean = 0.0, ampLean = 0.0; };

// Runge-Kutta, `times` steps for every sample. The filter's delay stays in.
inline void card (std::vector<double>& x, const std::function<double (double)>& cutoff, const Parts& p, int times = 4)
{
    const double rest = p.lean / (1.0 + p.feedback), h = 1.0 / (rate * times), push = 0.7, flat = std::tanh (p.ampLean);
    double y[4] = { rest, rest, rest, rest };
    const auto speed = [&] (const double* at, double in, double w, double* d)
    {
        double from = std::tanh (p.drive * (1.0 + p.feedback) * in - p.feedback * at[3] + p.lean);
        for (int i = 0; i < 4; ++i) { const double to = std::tanh (at[i]); d[i] = w * (from - to); from = to; }
    };
    double last = 0.0;
    for (size_t n = 0; n < x.size(); ++n)
    {
        const double w = 2.0 * pi * std::min (20000.0, cutoff ((double) n / rate)), now = x[n];
        for (int part = 0; part < times; ++part)
        {
            const double a = last + (now - last) * part / times, c = last + (now - last) * (part + 1) / times, b = 0.5 * (a + c);
            double d[4][4], z[4];
            speed (y, a, w, d[0]);
            for (int i = 0; i < 4; ++i) z[i] = y[i] + 0.5 * h * d[0][i];
            speed (z, b, w, d[1]);
            for (int i = 0; i < 4; ++i) z[i] = y[i] + 0.5 * h * d[1][i];
            speed (z, b, w, d[2]);
            for (int i = 0; i < 4; ++i) z[i] = y[i] + h * d[2][i];
            speed (z, c, w, d[3]);
            for (int i = 0; i < 4; ++i) y[i] += h / 6.0 * (d[0][i] + 2.0 * d[1][i] + 2.0 * d[2][i] + d[3][i]);
        }
        last = now;
        x[n] = (std::tanh (push * y[3] + p.ampLean) - flat) / (p.drive * push * (1.0 - flat * flat));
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

// Three cards, so nine oscillators. The same settings as the engine's Analog at 65%.
inline Channel play (double hz, double detune, std::uint32_t seed)
{
    constexpr double analog = 0.65;
    const double push = std::pow (analog, 1.6);
    Random random (seed);
    std::vector<double> all ((size_t) (2.0 * rate), 0.0);
    const auto loudness = [&] (const std::vector<double>& x) { double sum = 0.0; for (double v : x) sum += v * v; return std::sqrt (sum / (double) x.size()); };
    for (int voice = 0; voice < 3; ++voice)
    {
        std::vector<double> x (all.size(), 0.0);
        for (int o = -1; o <= 1; ++o)
            addSaw (x, hz, 0.9 * o * detune + random.between (-1.0f, 1.0f) * (0.15 * detune + 3.0 * analog) + random.between (-4.0f, 4.0f) * analog, 0.3 * analog, random);
        const double offset = analog * random.between (-0.24f, 0.24f), opening = analog * random.between (1.3f, 1.9f), pace = random.between (0.14f, 0.36f);
        for (size_t i = 0; i < x.size(); ++i) x[i] *= envelope ((double) i / rate); // (the recording has its envelope before the filter)
        Parts parts { 1.0, 0.9 * push / (0.5 * std::sqrt (3.0 / 3.0) * 0.85), analog * random.between (-0.12f, 0.12f), analog * random.between (-0.12f, 0.12f) };
        card (x, [&] (double t) { return std::exp2 (14.7 - (5.2 - analog) * analog + std::log2 (hz / 110.0) / 3.0 + offset + opening * std::exp (-t / pace)); }, parts);
        for (size_t i = 0; i < x.size(); ++i) all[i] += x[i];
    }
    const double level = loudness (all) * 1.3; // (its loud parts)
    Channel out;
    for (double v : all) out.push_back ((float) std::tanh (0.6 * push * v / level));
    return out;
}
} // namespace stack
