// The button without the plugin:
//   UniTool in.wav out.wav [voices=8] [detune=12] [width=75] [age=50] [cutoff=6000] [resonance=25] [drive=50] [take=0]
#include "core/Listener.h"
#include "core/Take.h"
#include "media/MediaReader.h"

#include <iostream>

int main (int argc, char* argv[])
{
    if (argc < 3)
    {
        std::cout << "Usage: UniTool <in.wav, or 'oscillators'> <out.wav> [voices=8] [detune=12] [width=75] [age=50] [cutoff=6000] [resonance=25] [drive=50] [take=0]\n";
        return 2;
    }
    const auto here = juce::File::getCurrentWorkingDirectory();
    const auto path = [&] (int i) { return here.getChildFile (juce::String::fromUTF8 (argv[i])); };
    std::shared_ptr<const uni::Source> source;
    uni::Patch patch;
    if (juce::String (argv[1]) == "oscillators") source = uni::Source::oscillators();
    else
    {
        const auto in = MediaReader::read (path (1));
        if (in.error.isNotEmpty()) { std::cout << in.error << "\n"; return 1; }
        const auto heard = uni::Listener::listen (in.audio);
        const char* kinds[] { "silence", "a note", "a chord", "noise" };
        std::cout << "Heard " << kinds[(int) heard.kind];
        if (heard.midi >= 0) std::cout << " on " << juce::MidiMessage::getMidiNoteName (heard.midi, true, true, 3);
        std::cout << ", " << heard.segments.size() << " attack(s)" << (heard.loops ? ", it loops" : "") << "\n";
        source = uni::Source::recording (std::make_shared<uni::Audio> (in.audio), heard);
        patch = patch.suitedTo (heard);
    }
    if (source == nullptr) { std::cout << "Nothing to work with\n"; return 1; }
    int take = 0;
    for (int i = 3; i < argc; ++i)
    {
        const auto name = juce::String (argv[i]).upToFirstOccurrenceOf ("=", false, false);
        const float value = juce::String (argv[i]).fromFirstOccurrenceOf ("=", false, false).getFloatValue(), part = juce::jlimit (0.0f, 1.0f, value / 100.0f);
        if (name == "voices") patch.voices = juce::jlimit (2, uni::Rack::cards, (int) value);
        else if (name == "detune") patch.detune = juce::jlimit (0.0f, 100.0f, value);
        else if (name == "width") patch.width = part;
        else if (name == "age") patch.age = part;
        else if (name == "cutoff") patch.cutoff = juce::jlimit (60.0f, 20000.0f, value);
        else if (name == "resonance") patch.resonance = part;
        else if (name == "drive") patch.drive = part;
        else if (name == "take") take = (int) value;
        else { std::cout << "What's " << name << "?\n"; return 2; }
    }
    const auto made = uni::Take::record (*source, patch, std::make_shared<const uni::Rack::Deck> ((std::uint32_t) take));
    if (! MediaReader::writeWav (path (2), made.audio)) { std::cout << "Can't write there\n"; return 1; }
    std::cout << patch.voices << " voices, +/-" << patch.detune << " cents, filters at " << patch.cutoff << " Hz\n";
    return 0;
}
