// The plugin's own engine, compiled to WebAssembly for the web demo. The page only talks to these functions.
#include "core/Listener.h"
#include "core/Take.h"

#include <cstdio>
#include <string>

// Without exceptions there's nobody to catch one: running out of memory just stops the engine.
extern "C" void* __cxa_allocate_exception (size_t) noexcept { __builtin_trap(); }
extern "C" void __cxa_throw (void*, void*, void (*) (void*)) { __builtin_trap(); }

#define EXPORT(name) extern "C" __attribute__ ((export_name (#name)))

namespace
{
std::shared_ptr<uni::Audio> sound = std::make_shared<uni::Audio>();
uni::Heard heard;
std::shared_ptr<const uni::Source> source;
std::shared_ptr<const uni::Rack::Deck> deck;
uni::Take take;
std::string text;

template <typename... Args> std::string format (const char* pattern, Args... args)
{
    char line[96];
    std::snprintf (line, sizeof (line), pattern, args...);
    return line;
}
} // namespace

// Makes room for a sound; the page then writes into channel(0) and channel(1).
EXPORT (room) void room (int channels, int length, double rate)
{
    sound = std::make_shared<uni::Audio>();
    sound->rate = rate;
    sound->channels.assign ((size_t) channels, uni::Channel ((size_t) length, 0.0f));
}

// layer: 0 the original, 1 the unison.
EXPORT (channel) float* channel (int layer, int c)
{
    auto& a = layer == 0 ? *sound : take.audio;
    return c < a.width() ? a.channels[(size_t) c].data() : nullptr;
}
EXPORT (length) int length (int layer) { return (layer == 0 ? *sound : take.audio).length(); }
EXPORT (width) int width() { return sound->width(); }
EXPORT (rate) double rate() { return sound->rate; }

// Listens to the sound. Without one (own: 1), the synth's own oscillators.
EXPORT (listen) const char* listen (int own)
{
    deck = std::make_shared<const uni::Rack::Deck> (0);
    take = {};
    if (own != 0)
    {
        source = uni::Source::oscillators();
        heard = {};
        heard.kind = uni::Heard::Kind::note;
        heard.hz = source->hz();
        sound = std::make_shared<uni::Audio> (uni::Take::single (*source, uni::Patch().suitedTo (heard), deck));
    }
    else
    {
        heard = uni::Listener::listen (*sound);
        source = uni::Source::recording (sound, heard);
    }
    const auto suits = uni::Patch().suitedTo (heard);
    text = format (R"({"kind":%d,"midi":%d,"loops":%d,"hits":%d,)", (int) heard.kind, heard.midi, heard.loops ? 1 : 0, (int) heard.segments.size())
         + format (R"("own":%d,"detune":%.3f,"cutoff":%.1f,"ready":%d})", own, (double) suits.detune, (double) suits.cutoff, source != nullptr ? 1 : 0);
    return text.c_str();
}

EXPORT (make) const char* make (int voices, float detune, float width, float age, float cutoff, float resonance, float drive, int number)
{
    if (source == nullptr) return "{}";
    if ((int) deck->take != number) deck = std::make_shared<const uni::Rack::Deck> ((std::uint32_t) number);
    take = uni::Take::record (*source, { voices, detune, width, age, cutoff, resonance, drive }, deck);
    text = R"({"voices":[)";
    for (auto& v : take.voices)
    {
        text += format (R"(%s{"cents":%.2f,"pan":%.3f,"outline":[)", &v != take.voices.data() ? "," : "", (double) v.cents, (double) v.pan);
        for (size_t i = 0; i < v.outline.size(); ++i) text += format (i > 0 ? ",%.4f" : "%.4f", (double) v.outline[i]);
        text += "]}";
    }
    text += "]}";
    return text.c_str();
}
