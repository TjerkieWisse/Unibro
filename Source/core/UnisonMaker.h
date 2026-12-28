#pragma once

#include "Sound.h"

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
struct UnisonMaker
{
    // Everything that stays the same whatever the settings are, so turning a knob only makes the voices again.
    struct Prepared;
    static std::shared_ptr<const Prepared> prepare (std::shared_ptr<const Audio>, const Heard&);

    // `cancelled` is asked regularly; when it says yes the result is empty.
    static Stems make (const Prepared&, const Settings&, const std::function<bool()>& cancelled = {});

    // Only what's played: without the hits, clicks and lows, which stay as they are in the middle.
    static Audio notesOf (const Audio&, float splitHz);

    // One voice by itself (for the tests): `sound` at another pitch, exactly as long, with its own phase.
    static Audio voiceOf (const Audio& sound, const Heard&, const Voice&, float drift);
};

// How much of each layer you hear.
struct Balance { float original = 1.0f, notes = 0.0f, middle = 0.0f, sides = 0.0f; };

// blend: 0 only the original, 0.75 all voices about as loud, 1 only the added voices. width: 0 to 1.
// The loudness stays that of the original, whatever the settings.
Balance balance (const Stems&, float blend, float width);

// The finished stereo sound.
Audio mixDown (const Stems&, const Balance&);
} // namespace uni
