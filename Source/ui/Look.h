#pragma once

#include "Theme.h"

// Pill buttons: outlined, or solid white when the button's "primary" property is set or it's switched on.
class Look : public juce::LookAndFeel_V4
{
public:
    Look();
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool, bool) override;
};

// A setting: its name, a big number, and a line that shows where it is. Drag anywhere on it; double-click
// for the default.
class Dial : public juce::Slider
{
public:
    static constexpr int room = 6; // on either side, so the knob fits at both ends of its line
    Dial (const juce::String& name, const juce::String& unit, const juce::String& tip);
    void setAlive (float amount); // 1: in colour (the unison is on), 0: white
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent& e) override { juce::Slider::mouseEnter (e); repaint(); }
    void mouseExit (const juce::MouseEvent& e) override { juce::Slider::mouseExit (e); repaint(); }

private:
    juce::String unit;
    float alive = 0.0f;
};
