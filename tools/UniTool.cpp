// The button without the plugin:
//   UniTool in.wav out.wav [voices=7] [detune=18] [width=45] [blend=75] [analog=65] [take=0]
#include "core/Listener.h"
#include "core/Synth.h"
#include "core/UnisonMaker.h"
#include "media/MediaReader.h"

#include <iostream>

int main (int argc, char* argv[])
{
    if (argc < 3)
    {
        std::cout << "Usage: UniTool <in.wav, or 'example'> <out.wav> [voices=7] [detune=18] [width=45] [blend=75] [analog=65] [take=0]\n";
        return 2;
    }
    const auto here = juce::File::getCurrentWorkingDirectory();
    const auto path = [&] (int i) { return here.getChildFile (juce::String::fromUTF8 (argv[i])); };
    MediaReader::Result in;
    if (juce::String (argv[1]) == "example") in.audio = synth::example();
    else in = MediaReader::read (path (1));
    if (in.error.isNotEmpty()) { std::cout << in.error << "\n"; return 1; }

    const auto heard = uni::Listener::listen (in.audio);
    uni::Settings settings;
    settings.voices = heard.voices;
    settings.detune = heard.detune;
    float width = 0.45f, blend = 0.75f;
    for (int i = 3; i < argc; ++i)
    {
        const auto name = juce::String (argv[i]).upToFirstOccurrenceOf ("=", false, false);
        const float value = juce::String (argv[i]).fromFirstOccurrenceOf ("=", false, false).getFloatValue();
        if (name == "voices") settings.voices = juce::jlimit (3, 16, (int) value);
        else if (name == "detune") settings.detune = juce::jlimit (0.0f, 100.0f, value);
        else if (name == "analog") settings.analog = value / 100.0f;
        else if (name == "take") settings.take = (int) value;
        else if (name == "width") width = value / 100.0f;
        else if (name == "blend") blend = value / 100.0f;
        else { std::cout << "What's " << name << "?\n"; return 2; }
    }
    const char* kinds[] { "silence", "a note", "a chord", "noise" };
    std::cout << "Heard " << kinds[(int) heard.kind];
    if (heard.midi >= 0) std::cout << " on " << juce::MidiMessage::getMidiNoteName (heard.midi, true, true, 3);
    std::cout << ", " << heard.segments.size() << " attack(s)" << (heard.loops ? ", it loops" : "") << "\n";
    const auto prepared = uni::UnisonMaker::prepare (std::make_shared<uni::Audio> (in.audio), heard);
    if (prepared == nullptr) { std::cout << "Nothing to work with\n"; return 1; }
    const auto stems = uni::UnisonMaker::make (*prepared, settings);
    if (! MediaReader::writeWav (path (2), uni::mixDown (stems, uni::balance (stems, blend, width)))) { std::cout << "Can't write there\n"; return 1; }
    std::cout << settings.voices << " voices, +/-" << settings.detune << " cents\n";
    return 0;
}
