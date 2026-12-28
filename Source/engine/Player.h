#pragma once

#include "core/Take.h"

#include <juce_audio_basics/juce_audio_basics.h>

// Plays the synth: from MIDI (nine keys at once, each on eight cards of its own) and from the window's Play
// button. Everything is worked out while it plays, so every dial and the button respond at once and can be
// automated. With the button off you hear the recording as it is; own oscillators play on one card then.
class Player
{
public:
    struct Sound
    {
        std::shared_ptr<const uni::Source> source;
        std::shared_ptr<const uni::Take> take; // the same thing, played once: what you drag out, and how loud that is
        std::shared_ptr<const uni::Rack::Deck> deck;
        uni::Patch patch;   // what the take was made with
        int root = 60;      // the key on which a recording sounds as it is
        int file = 0;       // two versions of the same file have the same number
    };
    using SoundPtr = std::shared_ptr<const Sound>;

    void prepare (double sampleRate);
    void render (juce::AudioBuffer<float>&, const juce::MidiBuffer&); // adds nothing: overwrites
    void setUp (bool on, const uni::Patch& p) { mixOn = on; patch = p; } // for the next render(), from the same thread

    // From any thread but the audio thread. Another version of the same file goes on in mid-note.
    void setSound (SoundPtr);
    void collect(); // now and then: frees what's no longer played

    void startPreview (double from = 0.0) { previewFrom = from; previewCommand = 1; }
    void stopPreview() { previewCommand = 2; }
    bool isPreviewing() const { return previewing; }
    bool isSilent() const { return silent; } // nothing was playing at the end of the last block
    float position() const { return playhead; }     // 0 to 1 in the sound that plays, or -1
    float takeLevel() { return level.exchange (0.0f); } // the loudest since the last time it was asked

private:
    // One key. Its place in the row is its place in the rack; the first one is for the Play button.
    struct Note
    {
        SoundPtr sound;
        double at = 0.0, step = 1.0; // in the recording as it is
        float velocity = 1.0f, fade = 0.0f, fadeStep = 0.0f; // fade goes from 0 to 1 at the start, and to 0 at the end
        int key = -1; // -1: the preview, -2: on its way out
        bool held = false, racked = false; // racked: the cards play it too
        juce::uint32 age = 0;
        bool active() const { return sound != nullptr; }
        bool own() const { return sound->source->own(); }
    };

    void handle (const juce::MidiMessage&);
    void begin (int slot, int key, float velocity, double from);
    void rackUp (int slot);
    void release (int slot, double seconds);
    void playAsItIs (Note&, float* left, float* right, int samples);
    int freeSlot (int key);

    double rate = 44100.0;
    uni::Interpolator interpolator;
    std::unique_ptr<uni::Rack> rack = std::make_unique<uni::Rack>();
    std::array<Note, uni::Rack::slots> notes;
    std::vector<float> scratch;
    juce::uint32 clock = 0;
    int turn = 0;
    float bloom = 0.0f, trim = 1.0f; // smoothed
    double waitingPreview = -1.0;    // where the preview starts when the last one has gone
    bool pedal = false, mixOn = false;
    uni::Patch patch;

    juce::SpinLock lock;
    SoundPtr waiting, current; // `waiting` belongs to the lock
    std::vector<SoundPtr> kept; // every sound the audio thread may have (not for the audio thread)
    juce::CriticalSection keptLock;

    std::atomic<bool> previewing { false }, silent { true };
    std::atomic<float> playhead { -1.0f }, level { 0.0f };
    std::atomic<double> previewFrom { 0.0 };
    std::atomic<int> previewCommand { 0 };
};
