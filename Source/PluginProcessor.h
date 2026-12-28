#pragma once

#include "engine/Player.h"
#include "media/MediaReader.h"

#include <juce_audio_processors/juce_audio_processors.h>

class UnisonProcessor : public juce::AudioProcessor,
                        public juce::ChangeBroadcaster,
                        private juce::AudioProcessorValueTreeState::Listener,
                        private juce::Timer
{
public:
    // What the window shows. Cheap to copy: everything big is shared.
    struct View
    {
        juce::String name, error;
        double fileSeconds = 0.0;
        bool loading = false;   // a file is being read
        bool making = false;    // the file you'd drag out is being made
        bool shortened = false; // only the first minute was used
        uni::Heard heard;
        std::vector<float> outline;       // a small picture of the sound
        Player::SoundPtr sound;           // empty until there is one
    };

    UnisonProcessor();
    ~UnisonProcessor() override;

    void prepareToPlay (double sampleRate, int) override { player.prepare (sampleRate); gain.reset (sampleRate, 0.03); gain.setCurrentAndTargetValue (volumeGain()); }
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.5; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    //==============================================================================
    // For the window (message thread). A change message is sent when the view changes.
    View getView() const;
    void loadFile (const juce::File&);
    void useOscillators(); // no recording: the synth's own
    void newTake();
    bool isBusy() const { return jobs.load() > 0 || changed.load(); }

    // The unison as a WAV in `folder`; with the button off too. File() if it failed.
    juce::File writeUnison (const juce::File& target);
    juce::String unisonFileName() const;
    static juce::File dragFolder(); // where it's written while it's dragged into the DAW

    Player player;
    juce::AudioProcessorValueTreeState parameters;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    // Can come from the audio thread (automation), so it only leaves a note for the timer.
    void parameterChanged (const juce::String&, float) override { changed = true; }
    void timerCallback() override { if (changed.exchange (false)) remake(); player.collect(); }

    using Reader = std::function<MediaReader::Result()>;
    void load (juce::String name, Reader, bool suggest); // in the background
    void remake();                                       // another take, in the background
    void make (int file);
    uni::Patch patch() const;
    void set (const char* id, float value);
    float volumeGain() const { return juce::Decibels::decibelsToGain (volume->load(), -47.9f); }

    mutable juce::CriticalSection lock;
    View view;
    std::shared_ptr<const uni::Source> source;
    std::shared_ptr<const uni::Rack::Deck> deck;
    juce::MemoryBlock packed; // the file, for saving in the project
    float packedGain = 1.0f;
    int file = 0;             // goes up with every file: results for an older one are dropped
    std::atomic<int> take { 0 }, wanted { 0 }, jobs { 0 };
    std::atomic<bool> changed { false }; // a setting that needs another take
    std::unique_ptr<uni::Patch> suggested; // what suits a new sound, until the knobs are there

    std::atomic<float> *on = nullptr, *volume = nullptr;
    std::array<std::atomic<float>*, 7> dials {}; // in the order of uni::Patch
    juce::LinearSmoothedValue<float> gain;
    juce::ThreadPool pool { 1 };

    JUCE_DECLARE_WEAK_REFERENCEABLE (UnisonProcessor)
    juce::WeakReference<UnisonProcessor> self; // for messages that may arrive when this is gone
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UnisonProcessor)
};
