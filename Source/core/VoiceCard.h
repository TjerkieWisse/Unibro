#pragma once

#include "Sound.h"

#include <functional>

namespace uni
{
// A voice card of an old synth: three oscillators go into one mixer, one ladder filter and one amplifier.
//
// None of those is a straight line. The filter is four pairs of transistors on top of each other, and every
// pair gives way (as tanh does) when it's pushed. So a louder sound comes out rounder and darker, its
// resonance backs off, and oscillators that share a card push each other around: between two that are
// detuned, new tones appear that belong to neither. That's what growls, and copies that were each filtered
// by themselves can't do it.
//
// It's worked out sample by sample from the circuit's own equations (Huovilainen, 2004), at about 192 kHz:
//   stage 1: dy/dt = w * (tanh (in - feedback * stage 4) - tanh (y))
//   stage 2 to 4: dy/dt = w * (tanh (the one before) - tanh (y))
struct VoiceCard
{
    // A key goes down: the filter opens in a millisecond and closes again at the card's own pace.
    struct Press { int at = 0; float cutoff = 1000.0f, opening = 0.0f, pace = 0.25f; }; // Hz once it's closed, octaves, seconds

    std::vector<Press> presses;           // in order; the first one counts from the start
    float feedback = 1.0f;                // 1: a rise of 2 dB before it falls off; at 4 it would sing by itself
    float drive = 0.5f;                   // from the sound's own level to that of the circuit, where 1 is where it bends
    float lean = 0.0f, ampLean = 0.0f;    // no pair is perfectly matched, which adds even overtones

    // Cards as they come out of the box: no two are the same, but each is always the same one.
    static VoiceCard fromTheBox (std::uint32_t seed, float analog, const Heard&, int press);

    struct Lane { const VoiceCard* card = nullptr; const Channel* in = nullptr; Channel* out = nullptr; };
    // Every lane by itself; the result lines up with what went in. `loops`: the end runs on into the start.
    // False when it was cancelled.
    static bool run (const std::vector<Lane>&, double rate, bool loops, const std::function<bool()>& cancelled = {});
};
} // namespace uni
