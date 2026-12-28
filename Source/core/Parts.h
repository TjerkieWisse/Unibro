#pragma once

#include "Dsp.h"

namespace uni
{
// The parts on one voice card. No two resistors or capacitors are the same, and nobody trims eight cards to
// perfection, so every card is off in its own way, and stays off that way. All of it as it is with Age at 50;
// at 0 a card is perfect, at 100 it's twice as far off.
struct Parts
{
    float pitch = 0.0f;     // cents: what's left after tuning it (1 to 6)
    float scale = 0.0f;     // cents per octave away from C3: the volt-per-octave trimmer
    float cutoff = 0.0f;    // share: 1.5 to 4%, which is 15 to 40 Hz at 1 kHz
    float resonance = 0.0f; // share: 2 to 6%
    float attack = 0.0f, decay = 0.0f, release = 0.0f; // share: 2 to 8%
    float gain = 0.0f;      // dB: 0.2 to 0.8
    float pan = 0.0f;       // -1 to 1: 0.02 to 0.08
    float leak = 0.0f;      // 1/s: how fast the oscillator's capacitor loses its charge, which bends the ramp
    float slew = 0.0f;      // Hz: how fast it can fall back
    float offset = 0.0f;    // DC, as a share of the wave
    float pulse = 0.5f;     // how long the square wave is up
    float lean = 0.0f, ampLean = 0.0f; // how uneven the pairs of transistors at the filter's input and in the amplifier are
    float leakage = 0.0f;   // crosstalk with the next card, as a factor: -65 to -80 dB

    static Parts draw (std::uint32_t seed)
    {
        Random r (seed);
        // A part is never spot on: at least `low` off, at most `high`, either way.
        const auto off = [&] (float low, float high) { const float size = r.between (low, high); return r.unit() < 0.5f ? -size : size; };
        Parts p;
        p.pitch = off (1.0f, 6.0f);
        p.scale = off (0.2f, 1.2f);
        // The filter's cutoff is 1 / (2 pi R C): a 1% resistor and what a trimmer leaves of a 5% capacitor.
        p.cutoff = (1.0f + off (0.0f, 0.005f)) * (1.0f + off (0.02f, 0.035f)) - 1.0f;
        p.resonance = off (0.02f, 0.06f);
        // An envelope's times are R * C. One capacitor does all three, each with a resistor of its own.
        const float capacitor = off (0.03f, 0.07f);
        const auto time = [&] { return (1.0f + capacitor) * (1.0f + off (0.0f, 0.0085f)) - 1.0f; };
        p.attack = time();
        p.decay = time();
        p.release = time();
        p.gain = off (0.2f, 0.8f);
        p.pan = off (0.02f, 0.08f);
        p.leak = 1.0f / r.between (0.035f, 0.08f);
        p.slew = r.between (15000.0f, 24000.0f);
        p.offset = off (0.008f, 0.03f);
        p.pulse = 0.5f + off (0.004f, 0.03f);
        p.lean = off (0.02f, 0.1f);
        p.ampLean = off (0.02f, 0.08f);
        p.leakage = std::pow (10.0f, r.between (-80.0f, -65.0f) / 20.0f);
        return p;
    }
};

// Warming up, cooling down, a supply that isn't steady: noise with only what's between 0.05 and 0.3 Hz left.
// It never repeats and never gets far. The average size is 1.
class Drift
{
public:
    static constexpr double rate = 100.0; // how many times a second it's asked
    Drift() : filters { pass (0.26, 0.5412, false), pass (0.26, 1.3066, false), pass (0.055, 0.7071, true) } {}
    void restart (std::uint32_t seed)
    {
        random = Random (seed);
        for (auto& f : filters) f.z1 = f.z2 = 0.0;
        for (int i = 0; i < 3000; ++i) next();
    }
    float next()
    {
        double x = random.unit() + random.unit() + random.unit() - 1.5;
        for (auto& f : filters)
        {
            const double y = f.b0 * x + f.z1;
            f.z1 = f.b1 * x - f.a1 * y + f.z2;
            f.z2 = f.b0 * x - f.a2 * y;
            x = y;
        }
        before = after;
        return after = (float) (x * 30.9);
    }
    // In between it moves in a straight line: steps would be heard as a faint buzz around every overtone.
    float at (float between) const { return before + (after - before) * between; }

private:
    float before = 0.0f, after = 0.0f;
    struct Filter { double b0, b1, a1, a2, z1, z2; };
    static Filter pass (double hz, double q, bool high)
    {
        const double k = std::tan (pi * hz / rate), n = 1.0 + k / q + k * k, b = high ? 1.0 / n : k * k / n;
        return { b, high ? -2.0 * b : 2.0 * b, 2.0 * (k * k - 1.0) / n, (1.0 - k / q + k * k) / n, 0.0, 0.0 };
    }
    Random random { 1 };
    Filter filters[3];
};
} // namespace uni
