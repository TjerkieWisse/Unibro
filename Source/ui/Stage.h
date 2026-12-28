#pragma once

#include "PluginProcessor.h"
#include "Theme.h"

// The button everything is about. Off: a circle. On: it's lit, and its rim has come apart into one ring
// per voice, each turning at its own pace.
class UnisonButton : public juce::Button
{
public:
    UnisonButton();
    static constexpr float radius = 96.0f;
    void setMotion (float bloomNow, double secondsNow, float levelNow, int voicesNow, bool readyNow, bool workingNow, bool hoverNow);
    bool hitTest (int x, int y) override;
    void paintButton (juce::Graphics&, bool over, bool down) override;

private:
    float bloom = 0.0f, level = 0.0f;
    double seconds = 0.0;
    int voices = 7;
    bool ready = false, working = false, hover = false;
};

// The sound comes in from the left as one line, goes through the button, and comes out as many. Every line
// on the right is a real voice: its height is its detune, its shape its own waveform.
class Stage : public juce::Component
{
public:
    Stage();
    std::function<void()> onBrowse, onDragOut, onPress;
    std::function<void (float)> onPlayFrom; // 0 to 1 in the sound

    UnisonButton button;

    void setView (const UnisonProcessor::View&);
    void setHover (bool); // a file is held over the window
    // Once per frame.
    void advance (double seconds, bool on, float playhead, float level, float detune, float blend, float width);
    float getBloom() const { return bloom; }
    juce::Point<float> centre() const { return { (float) getWidth() / 2.0f, 194.0f }; }
    static constexpr float textBelow = 164.0f; // from the button's middle to the row of words and small buttons

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;

private:
    bool ready() const { return view.sound != nullptr; }
    void drawLine (juce::Graphics&, const std::vector<float>& outline, float x0, float x1, float y, float spread, float height, const juce::FillType&, float thickness, bool cover);

    UnisonProcessor::View view;
    float peak = 1.0f;
    double time = 0.0;
    float bloom = 0.0f, speed = 0.0f; // the fan: 0 closed, 1 open (it overshoots a little)
    float playhead = -1.0f, level = 0.0f, spread = 60.0f, blend = 0.75f, width = 0.8f, arrival = 0.0f;
    bool hover = false, dragging = false;
    int over = 0; // -1 the incoming line, 1 the outgoing ones
};
