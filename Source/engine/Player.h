#pragma once

#include "core/Dsp.h"
#include "core/UnisonMaker.h"

#include <juce_audio_basics/juce_audio_basics.h>

// Plays the sound: from MIDI (pitched, up to 24 notes at once) and from the window's Play button. The
// button, Blend and Width are mixed here, while it plays, so they respond at once and can be automated.
class Player
{
public:
    struct Sound
    {
        std::shared_ptr<const uni::Stems> stems;
        // The same key pressed again. An old synth never does the same thing twice, so keys take turns with
        // these. The Play button and the file you drag out always use `stems`.
        std::vector<std::shared_ptr<const uni::Stems>> again;
        int root = 60;      // the key on which it sounds as it is
        bool loops = false; // goes round for as long as a key is held
        int file = 0;       // two versions of the same file have the same number
    };
    using SoundPtr = std::shared_ptr<const Sound>;

    void prepare (double sampleRate);
    void render (juce::AudioBuffer<float>&, const juce::MidiBuffer&); // adds nothing: overwrites
    void setMix (bool on, float blendNow, float widthNow) { mixOn = on; mixBlend = blendNow; mixWidth = widthNow; }

    // From any thread but the audio thread. A new version of the same file takes over in mid-note (unless only
    // `again` is new).
    void setSound (SoundPtr);
    void collect(); // now and then: frees what's no longer played

    void startPreview (double from = 0.0) { previewFrom = from; previewCommand = 1; }
    void stopPreview() { previewCommand = 2; }
    bool isPreviewing() const { return previewing; }
    bool isSilent() const { return silent; } // nothing was playing at the end of the last block
    float position() const { return playhead; }     // 0 to 1 in the sound that plays, or -1
    float takeLevel() { return level.exchange (0.0f); } // the loudest since the last time it was asked

private:
    struct Note
    {
        SoundPtr sound;
        const uni::Stems* stems = nullptr; // one of the sound's
        double at = 0.0, step = 1.0;
        float velocity = 1.0f, fade = 0.0f, fadeStep = 0.0f; // fade goes from 0 to 1 at the start, and to 0 at the end
        int key = -1; // -1: the preview
        bool held = false;
        juce::uint32 age = 0;
        bool active() const { return sound != nullptr; }
    };

    void handle (const juce::MidiMessage&);
    void begin (int key, float velocity, double from);
    void release (Note&, double seconds);
    void play (Note&, float* left, float* right, int samples);
    Note& freeNote();

    double rate = 44100.0;
    uni::Interpolator interpolator;
    std::array<Note, 32> notes;
    std::vector<float> scratch[2];
    juce::uint32 clock = 0;
    size_t presses = 0; // of keys
    float bloom = 0.0f, bloomBefore = 0.0f, blend = 0.75f, width = 0.8f; // smoothed
    bool pedal = false;

    juce::SpinLock lock;
    SoundPtr waiting, current; // `waiting` belongs to the lock
    std::vector<SoundPtr> kept; // every sound the audio thread may have (not for the audio thread)
    juce::CriticalSection keptLock;

    std::atomic<bool> mixOn { false }, previewing { false }, silent { true };
    std::atomic<float> mixBlend { 0.75f }, mixWidth { 0.8f }, playhead { -1.0f }, level { 0.0f };
    std::atomic<double> previewFrom { 0.0 };
    std::atomic<int> previewCommand { 0 };
};
