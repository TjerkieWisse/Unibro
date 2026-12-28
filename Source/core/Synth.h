#pragma once

#include "Dsp.h"
#include "Sound.h"

// A small synth. It plays the example sound, and in the tests it's what the engine is measured against: it
// can start any number of oscillators, so it knows what unison should sound like.
namespace synth
{
using namespace uni;

struct Note
{
    double hz = 220.0, start = 0.0, length = 1.6, cents = 0.0, shift = 0.0; // shift: how far into its wave it starts (s)
    double attack = 0.004, decay = 0.35, sustain = 0.55, release = 0.12, brightness = 5000.0, level = 0.25;
};

// A sawtooth through a low-pass filter with an envelope, one overtone at a time, so there's no aliasing.
inline void add (Channel& out, double rate, const Note& n)
{
    const double r = ratio (n.cents), end = n.length + n.release * 1.5;
    const int from = (int) std::ceil (n.start * rate), to = std::min ((int) out.size(), (int) ((n.start + end) * rate));
    const int overtones = std::max (1, (int) (std::min (18000.0, rate * 0.42) / (n.hz * 1.06)));
    std::vector<float> envelope, cutoff;
    for (int i = from; i < to; ++i)
    {
        const double t = i / rate - n.start;
        double e = t < n.attack ? t / n.attack : n.sustain + (1.0 - n.sustain) * std::exp (-(t - n.attack) / n.decay);
        if (t > n.length) e *= std::exp (-4.0 * (t - n.length) / n.release) * std::min (1.0, (end - t) / 0.02);
        envelope.push_back ((float) (e * n.level));
        cutoff.push_back ((float) (n.brightness * (0.35 + 0.65 * std::exp (-t / 0.5))));
    }
    for (int h = 1; h <= overtones; ++h)
    {
        const double step = 2.0 * pi * h * n.hz * r / rate, phase = -2.0 * pi * h * n.hz * n.shift + 2.0 * pi * h * n.hz * r * (from / rate - n.start);
        double c = std::cos (phase), s = std::sin (phase);
        const double dc = std::cos (step), ds = std::sin (step);
        for (int i = from; i < to; ++i)
        {
            const auto j = (size_t) (i - from);
            const float q = (float) (h * n.hz) / cutoff[j];
            out[(size_t) i] += (float) s * envelope[j] / (h * std::sqrt (1.0f + q * q * q * q));
            const double next = c * dc - s * ds;
            s = s * dc + c * ds;
            c = next;
        }
    }
}

inline Audio empty (double seconds, double rate = 48000.0, int channels = 1)
{
    return { rate, std::vector<Channel> ((size_t) channels, Channel ((size_t) (seconds * rate), 0.0f)) };
}
inline Audio play (const std::vector<Note>& notes, double seconds, double rate = 48000.0)
{
    auto a = empty (seconds, rate);
    for (auto& n : notes) add (a.channels[0], rate, n);
    return a;
}

// The example: a saw chord, one voice per note. Exactly the kind of sound that asks for the button.
inline Audio example()
{
    std::vector<Note> notes;
    for (const double hz : { 110.0, 220.0, 261.63, 329.63, 493.88 })
    {
        Note n { hz, 0.0, 2.2 };
        n.brightness = 4200.0;
        n.decay = 0.9;
        n.sustain = 0.45;
        n.release = 0.5;
        n.level = hz < 200.0 ? 0.3 : 0.17;
        n.shift = 0.0007 * (double) (notes.size() + 1);
        notes.push_back (n);
    }
    return play (notes, 3.0, 44100.0);
}
} // namespace synth
