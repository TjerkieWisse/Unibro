#pragma once

#include <algorithm>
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
    float splitHz = 120; // below this, unison only does harm: it stays as it is, in the middle
    bool loops = false;  // the end runs on into the start
    std::vector<Segment> segments;
    int voices = 7;      // what suits this sound
    float detune = 18.0f;
};

struct Settings
{
    int voices = 7;       // the original counts as one: 3 to 16
    float detune = 18.0f; // how far the outermost voices are from the middle, in cents
    float analog = 0.65f; // 0 to 1: from seven clean copies to a stack of old oscillators in one warm circuit
    int take = 0;         // another take: another synth, so to say, with other errors
    int press = 0;        // the same one, but the key was pressed again: other phases, and it's never quite the same
    bool operator== (const Settings& o) const { return voices == o.voices && detune == o.detune && analog == o.analog && take == o.take && press == o.press; }
};

// One of the added voices.
struct Voice
{
    float cents = 0.0f, pan = 0.0f, gain = 1.0f;
    int card = 0;                 // which voice card it's on, with two others
    std::uint32_t seed = 0;       // for how it wanders, and for the shape of its wave
    std::vector<float> shift;     // per segment: how far into its wave it starts, in seconds
    std::vector<float> tune;      // per segment: how far this voice is out on that note, in cents
    std::vector<float> outline;   // a small picture of it
};

// The finished sound in layers, so that the button, Blend and Width work while it plays:
//   stack = lows + (what's left of) notes + own + middle +/- width * sides
//   out   = original - lows - notes + the stack, warmed (see Warmth in UnisonMaker.h)
struct Stems
{
    std::shared_ptr<const Audio> original, notes, lows; // lows and notes: what's played, below and above the split
    std::shared_ptr<const Audio> own;                   // the notes once more, through the first voice card
    Audio middle, sides;
    double notesEnergy = 0.0, middleEnergy = 0.0, sidesEnergy = 0.0;
    float drive = 0.0f;  // how hard the stack is driven (0: not at all) ...
    float makeup = 1.0f; // ... and what it takes to be as loud as before
    bool loops = false;
    std::vector<Voice> voices;
    bool usable() const { return original != nullptr && notes != nullptr && lows != nullptr && own != nullptr && original->length() > 0; }
};
} // namespace uni
