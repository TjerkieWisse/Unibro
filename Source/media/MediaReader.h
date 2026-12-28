#pragma once

#include "core/Sound.h"

#include <juce_audio_formats/juce_audio_formats.h>

// Reads and writes sound files.
struct MediaReader
{
    static constexpr double maxSeconds = 60.0; // longer files: their first minute

    struct Result
    {
        uni::Audio audio;
        double fileSeconds = 0.0;
        juce::String error; // what to tell the user, or empty
    };
    static Result read (const juce::File&);
    static bool canRead (const juce::File&);
    static juce::String wildcard();

    // 24 bit. Turned down if it would clip otherwise.
    static bool writeWav (const juce::File&, uni::Audio);

    // The way it's kept in a project: lossless, about half the size.
    static juce::MemoryBlock pack (const uni::Audio&, float& gain);
    static uni::Audio unpack (const juce::MemoryBlock&, float gain);
};
