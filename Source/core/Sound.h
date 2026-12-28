#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

// What the engine works with. Everything in core/ is plain C++ without JUCE, so the plugin, the tests and
// the web demo all run exactly the same code.
namespace uni
{
using Channel = std::vector<float>;

struct Audio
{
    double rate = 48000.0;
    std::vector<Channel> channels; // one or two
    int length() const { return channels.empty() ? 0 : (int) channels.front().size(); }
    int width() const { return (int) channels.size(); }
};

// One of the sound's overtones: what the caster needs to know to predict how voices will beat.
struct Partial { float hz = 0.0f, level = 0.0f; };

// A stretch from one attack to the next. Every one gets fresh phases, as every note on a synth does.
struct Segment
{
    int start = 0, end = 0;
    bool attack = true; // it starts with a hit (and not just because the file starts there)
    std::vector<Partial> partials;

    // The key that's played, more or less: the lowest overtone that matters.
    float pitch() const
    {
        float strongest = 0.0f, lowest = 0.0f;
        for (auto& p : partials) strongest = std::max (strongest, p.level);
        for (auto& p : partials) if (p.level > 0.15f * strongest && (lowest == 0.0f || p.hz < lowest)) lowest = p.hz;
        return lowest > 0.0f ? lowest : 220.0f;
    }
};

// Everything the listener found out about a sound.
struct Heard
{
    enum class Kind { silence, note, chord, noise };
    Kind kind = Kind::silence;
    float hz = 0.0f;     // the pitch of a note, or the lowest note of a chord
    int midi = -1;       // the nearest key, or -1
    bool loops = false;  // the end runs on into the start
    std::vector<Segment> segments;
    float brightHz = 5000; // nearly everything in it is below this
    float detune = 12.0f;  // what suits this sound, in cents
};

// How the synth is set.
struct Patch
{
    int voices = 8;          // how many cards play each key
    float detune = 12.0f;    // how far the outermost cards are tuned from the middle, in cents
    float width = 0.75f;     // 0 to 1: how far the cards spread over left and right
    float age = 0.5f;        // 0 to 1: how far everything is off, and how much it drifts. See Parts
    float cutoff = 6000.0f;  // Hz, on A2
    float resonance = 0.25f; // 0 to 1: at 1 the filters sing by themselves
    float drive = 0.5f;      // 0 to 1: how hard the filters and the mixer are pushed
    bool operator== (const Patch& o) const
    {
        return voices == o.voices && detune == o.detune && width == o.width && age == o.age && cutoff == o.cutoff && resonance == o.resonance && drive == o.drive;
    }
    bool operator!= (const Patch& o) const { return ! (*this == o); }

    // What suits this sound: its own detune, and filters that settle just inside it, so you hear every note
    // open them.
    Patch suitedTo (const Heard& h) const
    {
        Patch p = *this;
        p.detune = h.detune;
        const float hz = h.hz > 0.0f ? h.hz : 220.0f; // (the filters follow the keys: see Rack::play)
        const double open = std::clamp (0.9 * h.brightHz / std::pow (hz / 110.0, 0.4), 500.0, 18000.0), round = open < 2000.0 ? 50.0 : 100.0;
        p.cutoff = (float) (std::round (open / round) * round);
        return p;
    }
};
} // namespace uni
