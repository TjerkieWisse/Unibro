// The plugin's own engine, compiled to WebAssembly for the web demo. The page only talks to these functions.
#include "core/Listener.h"
#include "core/Synth.h"
#include "core/UnisonMaker.h"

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
std::shared_ptr<const uni::UnisonMaker::Prepared> prepared;
uni::Stems stems;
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

EXPORT (example) void example() { sound = std::make_shared<uni::Audio> (synth::example()); }

// layer: 0 the original, 1 its notes, 2 the voices' middle, 3 their sides, 4 its lows, 5 the notes through a filter.
EXPORT (channel) float* channel (int layer, int c)
{
    const uni::Audio* a = layer == 0 ? sound.get() : layer == 1 ? stems.notes.get() : layer == 2 ? &stems.middle
                        : layer == 3 ? &stems.sides : layer == 4 ? stems.lows.get() : stems.own.get();
    return a != nullptr && c < a->width() ? const_cast<float*> (a->channels[(size_t) c].data()) : nullptr;
}
EXPORT (length) int length() { return sound->length(); }
EXPORT (width) int width() { return sound->width(); }
EXPORT (rate) double rate() { return sound->rate; }

EXPORT (listen) const char* listen()
{
    heard = uni::Listener::listen (*sound);
    prepared = uni::UnisonMaker::prepare (sound, heard);
    text = format (R"({"kind":%d,"midi":%d,"loops":%d,"hits":%d,)", (int) heard.kind, heard.midi, heard.loops ? 1 : 0, (int) heard.segments.size())
         + format (R"("voices":%d,"detune":%.3f,"ready":%d})", heard.voices, (double) heard.detune, prepared != nullptr ? 1 : 0);
    return text.c_str();
}

EXPORT (make) const char* make (int voices, float detune, float analog, int take)
{
    if (prepared == nullptr) return "{}";
    stems = uni::UnisonMaker::make (*prepared, { voices, detune, analog, take });
    text = format (R"({"energies":[%.9g,%.9g,%.9g],)", stems.notesEnergy, stems.middleEnergy, stems.sidesEnergy)
         + format (R"("drive":%.9g,"makeup":%.9g,"voices":[)", (double) stems.drive, (double) stems.makeup);
    for (auto& v : stems.voices)
    {
        text += format (R"(%s{"cents":%.2f,"pan":%.3f,"outline":[)", &v != stems.voices.data() ? "," : "", (double) v.cents, (double) v.pan);
        for (size_t i = 0; i < v.outline.size(); ++i) text += format (i > 0 ? ",%.4f" : "%.4f", (double) v.outline[i]);
        text += "]}";
    }
    text += "]}";
    return text.c_str();
}
