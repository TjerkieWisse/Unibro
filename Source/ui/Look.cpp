#include "Look.h"

Look::Look()
{
    setColour (juce::TooltipWindow::backgroundColourId, theme::ink);
    setColour (juce::TooltipWindow::textColourId, theme::ground);
    setColour (juce::TooltipWindow::outlineColourId, theme::ink);
}

void Look::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    const auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const float radius = r.getHeight() / 2.0f, alpha = b.isEnabled() ? 1.0f : 0.6f;
    if (((bool) b.getProperties()["primary"] && b.isEnabled()) || b.getToggleState())
    {
        g.setColour (theme::ink.darker (down ? 0.35f : over ? 0.15f : 0.0f).withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (r, radius);
        return;
    }
    g.setColour (theme::ground.brighter (down ? 0.2f : over ? 0.1f : 0.0f));
    g.fillRoundedRectangle (r, radius);
    g.setColour (juce::Colour (0xff3a3a3a).brighter (over ? 0.5f : 0.0f).withMultipliedAlpha (alpha));
    g.drawRoundedRectangle (r, radius, 1.0f);
}

void Look::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    const bool solid = ((bool) b.getProperties()["primary"] && b.isEnabled()) || b.getToggleState();
    g.setColour ((solid ? theme::ground : theme::ink).withAlpha (b.isEnabled() ? 1.0f : 0.4f));
    g.setFont (theme::text (13.0f));
    g.drawText (b.getButtonText(), b.getLocalBounds(), juce::Justification::centred);
}

Dial::Dial (const juce::String& name, const juce::String& u, const juce::String& tip) : unit (u)
{
    setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    setMouseDragSensitivity (220);
    setName (name);
    setTitle (name);
    setTooltip (tip);
    setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
}

void Dial::setAlive (float amount)
{
    if (std::abs (amount - alive) < 0.002f) return;
    alive = amount;
    repaint();
}

void Dial::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (room, 0.0f);
    const bool active = isMouseOverOrDragging();
    g.setColour (active ? theme::ink : theme::grey);
    g.setFont (theme::mono (11.0f));
    g.drawText (getName(), r.withHeight (16.0f), juce::Justification::centredLeft);

    const auto number = getTextFromValue (getValue());
    const auto font = theme::light (38.0f);
    g.setColour (theme::ink);
    g.setFont (font);
    const auto line = r.withTrimmedTop (22.0f).withHeight (42.0f);
    g.drawText (number, line, juce::Justification::centredLeft, false);
    g.setColour (theme::faint.brighter (0.15f));
    g.setFont (theme::mono (11.0f));
    g.drawText (unit, line.withTrimmedLeft (juce::GlyphArrangement::getStringWidth (font, number) + 7.0f).translated (0.0f, 7.0f), juce::Justification::centredLeft, false);

    const float y = r.getBottom() - 6.5f, left = r.getX(), right = r.getRight();
    const float at = left + (float) valueToProportionOfLength (getValue()) * (right - left);
    g.setColour (theme::track);
    g.fillRoundedRectangle (left, y - 1.0f, right - left, 2.0f, 1.0f);
    const juce::Rectangle<float> value (left, y - 1.0f, at - left, 2.0f);
    g.setColour (theme::ink);
    g.fillRoundedRectangle (value, 1.0f);
    if (alive > 0.0f)
    {
        g.setGradientFill (theme::flowGradient ({ left, y }, { right, y }, 0.0, 2.2, alive));
        g.fillRoundedRectangle (value, 1.0f);
    }
    const float radius = active ? 5.0f : 4.0f;
    g.setColour (theme::ink);
    g.fillEllipse (juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre ({ at, y }));
}
