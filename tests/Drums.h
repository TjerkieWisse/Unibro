#pragma once

#include "core/Synth.h"

namespace synth
{
inline void addKick (Channel& out, double rate, double at)
{
    double phase = 0.0;
    for (int i = 0; i < (int) (0.25 * rate); ++i)
    {
        const double t = i / rate;
        phase += 2.0 * pi * (48.0 + 160.0 * std::exp (-t / 0.02)) / rate;
        if (const auto j = (size_t) (at * rate) + (size_t) i; j < out.size()) out[j] += (float) (0.7 * std::sin (phase) * std::exp (-t / 0.09));
    }
}
inline void addSnare (Channel& out, double rate, double at, uni::Random& random)
{
    for (int i = 0; i < (int) (0.12 * rate); ++i)
        if (const auto j = (size_t) (at * rate) + (size_t) i; j < out.size()) out[j] += (float) (0.45 * random.between (-1.0f, 1.0f) * std::exp (-i / rate / 0.022));
}
} // namespace synth
