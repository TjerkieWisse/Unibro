#include "Take.h"
#include "Ear.h"

namespace uni
{
namespace
{
double loudness (const Audio& a, int length)
{
    double sum = 0.0;
    for (auto& c : a.channels)
    {
        Ear ear (a.rate);
        for (int i = 0; i < std::min (length, (int) c.size()); ++i) ear (c[(size_t) i]);
        sum += ear.sum / (double) a.channels.size();
    }
    return sum;
}

// Plays it once. A loop gets a run-up, and its end is faded into the run-up's, so it goes round.
Audio play (Rack& rack, const Source& source, const std::function<bool()>& cancelled, std::uint32_t seed)
{
    const int before = source.loops ? std::min (source.length, (int) (source.rate * 0.6)) : 0, tail = source.own() ? (int) (source.rate * 0.25) : 0; // (a recording stays exactly as long as it was)
    Audio all { source.rate, std::vector<Channel> (2, Channel ((size_t) (before + source.length + tail), 0.0f)) };
    Rack::Press press;
    press.source = &source;
    press.seed = seed;
    press.from = before > 0 ? source.length - before : 0;
    rack.begin (0, press);
    for (int at = 0; at < all.length();)
    {
        if (cancelled && cancelled()) return {};
        const int n = std::min (2048, all.length() - at);
        rack.render (all.channels[0].data() + at, all.channels[1].data() + at, n);
        at += n;
    }
    if (before == 0)
    {
        const int fade = std::min (all.length(), (int) (source.rate * 0.003));
        for (auto& c : all.channels) for (int i = 0; i < fade; ++i) c[c.size() - 1 - (size_t) i] *= (float) i / (float) fade;
        return all;
    }
    const int blend = std::min (before / 2, (int) (source.rate * 0.03));
    for (auto& c : all.channels)
    {
        for (int i = 0; i < blend; ++i)
        {
            const double x = 0.5 * pi * (i + 0.5) / blend;
            auto& end = c[(size_t) (before + source.length - blend + i)];
            end = (float) (std::cos (x) * end + std::sin (x) * c[(size_t) (before - blend + i)]);
        }
        c.erase (c.begin(), c.begin() + before);
    }
    return all;
}
} // namespace

Take Take::record (const Source& source, const Patch& patch, const std::shared_ptr<const Rack::Deck>& deck, float louder, const std::function<bool()>& cancelled)
{
    Take t;
    auto rack = std::make_unique<Rack> (deck);
    rack->prepare (source.rate);
    rack->setPatch (patch, true);
    Rack::Trace trace;
    trace.samples = (double) source.length / columns;
    for (auto& p : trace.peaks) p.assign ((size_t) columns, 0.0f);
    rack->trace = &trace;
    auto audio = play (*rack, source, cancelled, seed);
    if (audio.length() == 0) return t;
    // Own oscillators: against one card.
    const double was = loudness (source.original != nullptr ? *source.original : single (source, patch, deck), source.length), is = loudness (audio, source.length);
    if (is > 1.0e-12) t.trim = (float) std::sqrt (was / is * std::pow (10.0, louder / 10.0));
    for (auto& c : audio.channels) for (auto& x : c) x *= t.trim;
    t.audio = std::move (audio);
    t.voices.resize ((size_t) std::clamp (patch.voices, 1, Rack::cards));
    for (int i = 0; i < (int) t.voices.size(); ++i)
    {
        const int place = rack->placeOf (i, (int) t.voices.size());
        auto& v = t.voices[(size_t) place];
        v.cents = rack->centsOf (0, i);
        v.pan = Rack::panOf (place, (int) t.voices.size());
        v.outline = std::move (trace.peaks[(size_t) i]);
    }
    return t;
}

Audio Take::single (const Source& source, const Patch& patch, const std::shared_ptr<const Rack::Deck>& deck)
{
    auto rack = std::make_unique<Rack> (deck);
    rack->prepare (source.rate);
    rack->setPatch (patch, true);
    rack->setStack (false, true);
    return play (*rack, source, {}, seed);
}
} // namespace uni
