#pragma once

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
    float drift = 0.2f;   // 0 to 1: how much the voices wander
    int take = 0;         // another take: other phases, other spacing
    bool operator== (const Settings& o) const { return voices == o.voices && detune == o.detune && drift == o.drift && take == o.take; }
};

// One of the added voices.
struct Voice
{
    float cents = 0.0f, pan = 0.0f, gain = 1.0f;
    std::uint32_t seed = 0;       // for how it wanders
    std::vector<float> shift;     // per segment: how far into its wave it starts, in seconds
    std::vector<float> outline;   // a small picture of it
};

// The finished sound in layers, so that the button, Blend and Width work while it plays:
//   out = original + (a - 1) * notes + b * (middle +/- width * sides)
struct Stems
{
    std::shared_ptr<const Audio> original, notes;
    Audio middle, sides;
    double notesEnergy = 0.0, middleEnergy = 0.0, sidesEnergy = 0.0;
    std::vector<Voice> voices;
    bool usable() const { return original != nullptr && notes != nullptr && original->length() > 0; }
};
} // namespace uni
