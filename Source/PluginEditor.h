#pragma once

#include "PluginProcessor.h"
#include "ui/Look.h"
#include "ui/Stage.h"

class UnisonEditor : public juce::AudioProcessorEditor,
                     public juce::FileDragAndDropTarget,
                     private juce::ChangeListener,
                     private juce::Timer
{
public:
    explicit UnisonEditor (UnisonProcessor&);
    ~UnisonEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { stage.setHover (true); }
    void fileDragExit (const juce::StringArray&) override { stage.setHover (false); }
    void filesDropped (const juce::StringArray&, int, int) override;

    void press(); // the button

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }
    void timerCallback() override;
    void frame (double now); // in seconds
    void refresh();
    void browse();
    void save();
    void dragOut();
    bool isOn() const { return processor.parameters.getRawParameterValue ("unison")->load() > 0.5f; }

    UnisonProcessor& processor;
    Look look;
    std::unique_ptr<juce::Drawable> logo;
    Stage stage;
    juce::TextButton loadButton { "Load" }, exportButton { "Export" }, playButton { "Play" }, takeButton { "New take" }, exampleButton { "Try a saw chord" };
    Dial voices { "voices", "", "How many voices, the original included" };
    Dial detune { "detune", "cents", "How far apart the voices are tuned" };
    Dial width { "width", "%", "How far the voices spread over left and right. The lows always stay in the middle" };
    Dial blend { "blend", "%", "The original against the added voices. 75: all about as loud" };
    Dial analog { "analog", "%", "An old synth: oscillators that are never quite the same, three on every card, a filter that growls when it's pushed, and one warm circuit for all" };
    Dial volume { "volume", "dB", "How loud it plays here. Files you drag out keep the original's loudness" };
    std::array<Dial*, 6> dials { &voices, &detune, &width, &blend, &analog, &volume };
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> attachments;
    double lastFrame = 0.0;
    juce::uint32 lastRefresh = 0;
    juce::VBlankAttachment screen { this, [this] (double now) { lastRefresh = juce::Time::getMillisecondCounter(); frame (now); } }; // exactly once per picture on the screen
    std::unique_ptr<juce::FileChooser> chooser;
    juce::TooltipWindow tooltips { this, 900 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UnisonEditor)
};
