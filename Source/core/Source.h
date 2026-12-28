#pragma once

#include "Sound.h"

namespace uni
{
// What the cards' oscillators play: a recording, or, without one, their own waves.
struct Source
{
    // From one key press to the next, in samples of the recording.
    struct Gate { int start = 0, end = 0; float hz = 220.0f; bool attack = true; };

    static std::shared_ptr<const Source> recording (std::shared_ptr<const Audio>, const Heard&);
    // Without a recording: a riff for the Play button. Keys play the same oscillators.
    static std::shared_ptr<const Source> oscillators();

    bool own() const { return fine.empty(); }
    float hz() const { return gates.empty() ? 220.0f : gates.front().hz; }

    std::shared_ptr<const Audio> original; // the recording as it is
    double rate = 48000.0;
    int length = 0;
    bool loops = false, tuned = true;      // tuned: it has a pitch
    std::vector<Gate> gates;

    // The recording, ready to be read at any speed: `times` as many samples, and some to spare on both sides.
    static constexpr int spare = 64;
    int times = 1;
    std::vector<Channel> fine;
    float level = 1.0f;                    // how loud its loud parts are
    std::vector<float> fade;               // every 5 ms, how far it's below that note's peak, in octaves of level

    float fadeAt (double at) const
    {
        const auto i = (size_t) std::max (0.0, at / (rate * 0.005));
        return fade.empty() ? 0.0f : fade[std::min (i, fade.size() - 1)];
    }

    // A card that plays the recording a little too fast gets ahead of it. Now and then it has to go back, to a
    // place where the wave is the same. Finds the best one within `reach` of `around` (all in samples of the
    // recording) and says how much it looks alike: 1 is exactly.
    double splice (double from, double around, double reach, float& alike) const;

private:
    Channel mono; // for splice()
};
} // namespace uni
