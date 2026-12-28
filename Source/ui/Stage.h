#pragma once

#include "PluginProcessor.h"
#include "Theme.h"

// A picture that JUCE draws itself, in as many pixels as the screen has there, before the system gets it. A
// Mac takes about 6 ms for every line with colours in it, and there can be nearly thirty of them, sixty times a second.
struct Picture
{
    template <typename Draw> void paint (juce::Graphics& g, juce::Component& c, juce::Colour ground, Draw&& draw)
    {
        const float scale = juce::jlimit (1.0f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
        const int across = (int) std::ceil ((float) c.getWidth() * scale), down = (int) std::ceil ((float) c.getHeight() * scale);
        if (image.getWidth() != across || image.getHeight() != down) image = juce::Image (juce::Image::ARGB, across, down, false, juce::SoftwareImageType());
        image.clear (image.getBounds(), ground);
        {
            juce::Graphics inside (image);
            inside.addTransform (juce::AffineTransform::scale (scale));
            draw (inside);
        }
        g.drawImageTransformed (image, juce::AffineTransform::scale (1.0f / scale));
    }
    juce::Image image;
};

// The button everything is about. Off: a circle. On: it's lit, and its rim has come apart into one ring
// per voice, each turning at its own pace.
class UnisonButton : public juce::Button
{
public:
    UnisonButton();
    static constexpr float radius = 96.0f;
    void setMotion (float bloomNow, double secondsNow, float levelNow, float voicesNow, bool readyNow, bool workingNow, bool hoverNow);
    bool hitTest (int x, int y) override;
    void paintButton (juce::Graphics&, bool over, bool down) override;

private:
    void drawRings (juce::Graphics&) const;
    Picture rings;
    float bloom = 0.0f, level = 0.0f;
    double seconds = 0.0;
    float voices = 7.0f; // (on its way from one number to another it's in between)
    bool ready = false, working = false, hover = false;
};

// The sound comes in from the left as one line, goes through the button, and comes out as many. Every line
// on the right is a real voice: its height is its detune, its shape its own waveform. Nothing here ever
// jumps: whatever changes, the lines glide there.
class Stage : public juce::Component
{
public:
    Stage();
    std::function<void()> onBrowse, onDragOut, onPress;
    std::function<void (float)> onPlayFrom; // 0 to 1 in the sound

    UnisonButton button;

    void setView (const UnisonProcessor::View&);
    void setHover (bool); // a file is held over the window
    // Once per frame. `loudest`: the highest peak since the last frame.
    void advance (double seconds, bool on, float loudest, float detune, float blend, float width);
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
    using Shape = std::vector<float>; // 0 to 1, from the start of the sound to its end
    struct Line
    {
        float place = 0.0f, pan = 0.0f, presence = 0.0f; // place: -1 the highest, 1 the lowest
        Shape shape;
        float placeGoal = 0.0f, panGoal = 0.0f, presenceGoal = 0.0f;
        Shape shapeGoal;
    };
    bool ready() const { return view.sound != nullptr; }
    void aim (std::vector<Line>&, std::vector<const uni::Voice*>, float widest, bool fresh);
    bool glide (Line&, float amount) const;
    float ripple (float x, float phase) const;
    void drawLines (juce::Graphics&) const;
    void drawLine (juce::Graphics&, const Shape&, float x0, float x1, float offset, float height, float swing, float phase, const juce::FillType&, float thickness, bool cover) const;

    UnisonProcessor::View view;
    Picture fan;
    float peak = 1.0f;
    double time = 0.0;
    float bloom = 0.0f, speed = 0.0f; // the fan: 0 closed, 1 open
    float held = 0.0f, level = 0.0f, swell = 0.0f; // how loud it is, smoother and smoother
    float spread = 60.0f, blend = 0.75f, width = 0.45f, count = 7.0f, arrival = 0.0f;
    Shape own;
    std::vector<Line> above, below; // the voices tuned up and down, the outermost first
    bool hover = false, dragging = false;
    int over = 0; // -1 the incoming line, 1 the outgoing ones
};
