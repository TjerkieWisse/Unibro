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
    juce::TextButton loadButton { "Load" }, exportButton { "Export" }, playButton { "Play" }, takeButton { "New take" }, oscillatorButton { "Built-in oscillators" };
    Dial voices { "voices", "", "How many voice cards play every note" };
    Dial detune { "detune", "cents", "How far apart the cards are tuned" };
    Dial width { "width", "%", "How far the cards spread over left and right. The lowest lows stay in the middle" };
    Dial age { "age", "%", "How far the parts on every card are off, and how much they drift. 0: a perfect machine. 50: a well kept old one. 100: it needs a technician" };
    Dial cutoff { "filter", "Hz", "How far every card's own filter opens. It follows the keys" };
    Dial resonance { "resonance", "%", "How much the filters ring. At 100 they sing by themselves" };
    Dial drive { "drive", "%", "How hard the filters and the mixer are pushed: warm, then growling" };
    Dial volume { "volume", "dB", "How loud it plays here. The files you drag out stay as loud as they are" };
    std::array<Dial*, 8> dials { &voices, &detune, &width, &age, &cutoff, &resonance, &drive, &volume };
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> attachments;
    double lastFrame = 0.0;
    juce::uint32 lastRefresh = 0;
    juce::VBlankAttachment screen { this, [this] (double now) { lastRefresh = juce::Time::getMillisecondCounter(); frame (now); } }; // exactly once per picture on the screen
    std::unique_ptr<juce::FileChooser> chooser;
    juce::TooltipWindow tooltips { this, 900 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UnisonEditor)
};
