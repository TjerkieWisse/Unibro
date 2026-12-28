#pragma once

#include "BinaryData.h"
#include <juce_gui_basics/juce_gui_basics.h>

// FortyVolts after dark: black, white type, hairlines, no cards, and the one flowing gradient, which here
// belongs to the voices.
namespace theme
{
inline const juce::Colour ground { 0xff000000 }, ink { 0xfff7f7f7 }, grey { 0xff969696 }, faint { 0xff6a6a6a },
                          hairline { 0xff232323 }, track { 0xff2c2c2c }, warning { 0xffff6b6b };

// The gradient's colours, going round: violet, sky, mint, amber, pink. `at` is a position on the round.
inline juce::Colour flow (double at)
{
    static const juce::Colour colours[] { juce::Colour (0xff7b61ff), juce::Colour (0xff00b7ff), juce::Colour (0xff00d9a0),
                                          juce::Colour (0xffffb547), juce::Colour (0xffff5c8a) };
    at -= std::floor (at / 5.0) * 5.0;
    const int i = std::min (4, (int) at);
    const float part = (float) (at - i);
    return colours[i].interpolatedWith (colours[(i + 1) % 5], part * part * (3.0f - 2.0f * part)); // (no corners)
}

// From one point to another, showing `span` colours, starting at `at`.
inline juce::ColourGradient flowGradient (juce::Point<float> a, juce::Point<float> b, double at, double span, float alpha = 1.0f)
{
    juce::ColourGradient g (flow (at).withMultipliedAlpha (alpha), a, flow (at + span).withMultipliedAlpha (alpha), b, false);
    constexpr int stops = 12;
    for (int i = 1; i < stops; ++i) g.addColour ((double) i / stops, flow (at + span * i / stops).withMultipliedAlpha (alpha));
    return g;
}

// Every typeface is made once, and kept until JUCE shuts down (which is when the last plugin closes).
// Not longer: at the very end of a Mac program, letting go of a typeface crashes it.
struct Faces : private juce::DeletedAtShutdown
{
    static Faces& get()
    {
        if (instance == nullptr) instance = new Faces();
        return *instance;
    }
    std::map<const char*, juce::Typeface::Ptr> made;

private:
    ~Faces() override { instance = nullptr; }
    static inline Faces* instance = nullptr;
};

inline juce::Font make (const char* data, int size, float height)
{
    auto& face = Faces::get().made[data];
    if (face == nullptr) face = juce::Typeface::createSystemTypefaceFor (data, (size_t) size);
    return juce::Font (juce::FontOptions (face).withHeight (height));
}
inline juce::Font text (float height)  { return make (BinaryData::GeistMedium_ttf, BinaryData::GeistMedium_ttfSize, height); }
inline juce::Font light (float height) { return make (BinaryData::GeistLight_ttf, BinaryData::GeistLight_ttfSize, height); }
inline juce::Font mono (float height)  { return make (BinaryData::GeistMonoRegular_ttf, BinaryData::GeistMonoRegular_ttfSize, height); }
inline juce::Font wide (float height)  { return make (BinaryData::MichromaRegular_ttf, BinaryData::MichromaRegular_ttfSize, height).withExtraKerningFactor (0.14f); }

inline juce::String dot() { return "  " + juce::String::charToString ((juce::juce_wchar) 0x00b7) + "  "; }
} // namespace theme
