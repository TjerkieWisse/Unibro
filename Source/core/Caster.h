#pragma once

#include "Sound.h"

namespace uni
{
// Chooses the voices. On a synth their phases are a lottery: some notes come out full, some thin. Here the
// sound is known beforehand, so the caster can work out how hundreds of line-ups would beat, and keep the
// one that stays full, in both ears and in mono, from the attack to the end.
struct Caster
{
    static std::vector<Voice> cast (const Heard&, const Settings&, double rate);
    // How many voice cards it takes for this many oscillators (the original included): three fit on one.
    static int cards (int voices) { return (voices + 2) / 3; }
    // How uneven a line-up is on one segment: 0 would be as steady as the original. (Also for the tests.)
    static double unevenness (const std::vector<Voice>&, const Segment&, size_t segment, double seconds, float splitHz, float detune);
};
} // namespace uni
