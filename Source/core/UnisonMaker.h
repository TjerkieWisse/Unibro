#pragma once

#include "Sound.h"

#include <cmath>
#include <functional>
#include <memory>

namespace uni
{
// Turns one recording into many voices.
//
// On a synth, unison is easy: start seven oscillators instead of one. A finished sound can't do that, and
// copies of it that are pitched a little higher and lower go wrong in four ways: they start in step (which
// gives a "laser zap"), they run out of time with each other, they smear attacks, and they make lows come
// and go. So this takes the sound's overtones one by one and lets every voice turn each of them round at
// its own speed, inside the original's timing, which is what a detuned oscillator does.
//
// With `analog` up it's a particular synth: an old one with all its oscillators on one key. Those are never
// quite in tune and never make quite the same wave. They sit on cards of three with a mixer, a ladder filter
// and an amplifier each (see VoiceCard), and all cards end up in one circuit that can't quite hold them.
struct UnisonMaker
{
    // Everything that stays the same whatever the settings are, so turning a knob only makes the voices again.
    struct Prepared;
    static std::shared_ptr<const Prepared> prepare (std::shared_ptr<const Audio>, const Heard&);

    // `cancelled` is asked regularly; when it says yes the result is empty.
    static Stems make (const Prepared&, const Settings&, const std::function<bool()>& cancelled = {});

    // Only what's played, without hits and clicks: above the split (what voices are made of) and below it.
    struct Played { Audio notes, lows; };
    static Played playedIn (const Audio&, float splitHz);

    // One voice by itself, straight from its oscillator (for the tests): `sound` at another pitch, exactly as
    // long, with its own phase.
    static Audio voiceOf (const Audio& sound, const Heard&, const Voice&, float analog);
};

// The circuit all cards go through together. When they happen to add up it gives way, and when they cancel
// out it doesn't, so what would be a swell and a dip in loudness becomes a slow change of colour.
struct Warmth
{
    float drive = 0.0f;
    float bend (float x) const { return std::sqrt (1.0f + drive * drive * x * x); }

    // The curve is x / sqrt (1 + x^2). A bent wave has overtones above what a file can hold, and those come
    // back as false notes. Averaging the curve between one sample and the next keeps most of them out
    // (Parker et al., 2016), and for this curve that average is just (x + before) / (bend (x) + bend (before)).
    // Only the difference with a straight line is averaged, so the highs stay as they are.
    float operator() (float x, float before) const { return x + (x + before) * (1.0f / (bend (x) + bend (before)) - 0.5f); }
};

// How much of each layer you hear.
struct Balance
{
    float on = 0.0f; // 0: just the original
    float notes = 1.0f, own = 0.0f, middle = 0.0f, sides = 0.0f, makeup = 1.0f;
    Warmth warmth;
};

// What goes into the circuit, on the left (side 0) or the right.
struct Stack
{
    Stack (const Stems& s, const Balance& b, size_t side)
        : lows (of (*s.lows, side)), notes (of (*s.notes, side)), own (of (*s.own, side)), middle (of (s.middle, side)), sides (of (s.sides, side)),
          mix (b), width (side == 0 ? -b.sides : b.sides) {}
    float operator[] (int i) const
    {
        const auto j = (size_t) i;
        return lows[j] + mix.notes * notes[j] + mix.own * own[j] + mix.middle * middle[j] + width * sides[j];
    }

private:
    static const Channel& of (const Audio& a, size_t side) { return a.channels[std::min (side, a.channels.size() - 1)]; }
    const Channel &lows, &notes, &own, &middle, &sides;
    const Balance& mix;
    float width;
};

// blend: 0 only the original, 0.75 all voices about as loud, 1 only the added voices. width: 0 to 1.
// The loudness stays that of the original, whatever the settings.
Balance balance (const Stems&, float blend, float width);

// The finished stereo sound.
Audio mixDown (const Stems&, const Balance&);
} // namespace uni
