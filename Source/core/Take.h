#pragma once

#include "Rack.h"

#include <functional>

namespace uni
{
// The unison, played once from start to end: what the Play button plays and what you drag into your track.
struct Take
{
    struct Voice
    {
        float cents = 0.0f, pan = 0.0f;
        std::vector<float> outline; // a small picture of it
    };
    Audio audio;
    float trim = 1.0f;              // what makes the rack's output that loud (see Take::record)
    std::vector<Voice> voices;      // from flat to sharp
    bool usable() const { return audio.length() > 0; }

    static constexpr std::uint32_t seed = 1; // the press that's the same every time
    static constexpr int columns = 220;

    // `louder`: how much louder than the original it should be, in dB, to an ear.
    static Take record (const Source&, const Patch&, const std::shared_ptr<const Rack::Deck>&, float louder = 2.0f, const std::function<bool()>& cancelled = {});
    // One card, straight through the middle: what own oscillators sound like with the button off.
    static Audio single (const Source&, const Patch&, const std::shared_ptr<const Rack::Deck>&);
};
} // namespace uni
