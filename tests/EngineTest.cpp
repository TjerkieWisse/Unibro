#include "core/Ear.h"
#include "core/Listener.h"
#include "core/Synth.h"
#include "core/Take.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <functional>

using namespace uni;
using synth::Note;

namespace
{
int failures = 0;
void check (bool good, const char* what, double value = 0.0, const char* unit = "")
{
    std::printf ("%s  %s", good ? "ok  " : "FAIL", what);
    if (*unit != 0) std::printf (": %.2f %s", value, unit);
    std::printf ("\n");
    std::fflush (stdout);
    if (! good) ++failures;
}
void between (double low, double value, double high, const char* what, const char* unit) { check (value >= low && value <= high, what, value, unit); }

constexpr double rate = 48000.0;

double dB (double power) { return 10.0 * std::log10 (std::max (1.0e-30, power)); }
double power (const Channel& x, double from, double to, double r = rate)
{
    double sum = 0.0;
    const int a = std::max (0, (int) (from * r)), b = std::min ((int) x.size(), (int) (to * r));
    for (int i = a; i < b; ++i) sum += (double) x[(size_t) i] * x[(size_t) i];
    return sum / std::max (1, b - a);
}
// One sine in the sound: how strong (as a power), and where it is in its wave.
// (Cards drift by a cent or two, and a long look at a high tone is so narrow that it then misses: 0.1 s is
// short enough up to a few kHz.)
struct Tone { double power, phase; };
Tone tone (const Channel& x, double hz, double from, double seconds, double r = rate)
{
    double c = 0.0, s = 0.0, sum = 0.0;
    const int start = (int) (from * r), n = (int) (seconds * r);
    for (int i = 0; i < n && start + i < (int) x.size(); ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (2.0 * pi * (i + 0.5) / n), p = 2.0 * pi * std::fmod (hz * (start + i) / r, 1.0);
        c += w * x[(size_t) (start + i)] * std::cos (p);
        s += w * x[(size_t) (start + i)] * std::sin (p);
        sum += w;
    }
    c *= 2.0 / sum;
    s *= 2.0 / sum;
    return { 0.5 * (c * c + s * s), std::atan2 (-s, c) };
}
// How far a tone near `hz` is from it, in cents: how fast its phase runs away.
double cents (const Channel& x, double hz, double from, double seconds)
{
    const double half = seconds * 0.5;
    double turn = tone (x, hz, from + half, half).phase - tone (x, hz, from, half).phase;
    turn -= 2.0 * pi * std::round (turn / (2.0 * pi));
    return 1200.0 * std::log2 (1.0 + turn / (2.0 * pi * half * hz));
}

std::shared_ptr<const Audio> made (double seconds, const std::function<double (double)>& wave, double r = rate, int channels = 1)
{
    auto a = synth::empty (seconds, r, channels);
    for (auto& c : a.channels) for (size_t i = 0; i < c.size(); ++i) c[i] = (float) wave ((double) i / r);
    return std::make_shared<const Audio> (std::move (a));
}
std::function<double (double)> sine (double hz) { return [=] (double t) { return 0.5 * std::sin (2.0 * pi * hz * t); }; }
// A recording that goes round and has one pitch.
std::shared_ptr<const Source> loop (std::shared_ptr<const Audio> a, float hz)
{
    Heard h;
    h.kind = hz > 0.0f ? Heard::Kind::note : Heard::Kind::noise;
    h.hz = hz;
    h.loops = true;
    h.segments.push_back ({ 0, a->length(), false, { { hz > 0.0f ? hz : 220.0f, 1.0f } } });
    return Source::recording (a, h);
}
Take record (const Source& s, const Patch& p, std::uint32_t take) { return Take::record (s, p, std::make_shared<const Rack::Deck> (take)); }
std::shared_ptr<const Source> source (const Audio& a) { return Source::recording (std::make_shared<Audio> (a), Listener::listen (a)); }

// A rack with things to hold on to.
struct Bench
{
    explicit Bench (const Patch& p, std::uint32_t take = 0, double r = rate) : rack (std::make_unique<Rack> (take)), at (r)
    {
        rack->prepare (r);
        rack->setPatch (p, true);
    }
    // Perfect parts, except what you change.
    Bench& ideal (const std::function<void (int, Parts&)>& change = {})
    {
        for (int s = 0; s < Rack::slots; ++s)
            for (int c = 0; c < Rack::cards; ++c)
            {
                Parts p;
                p.slew = (float) (at * (at < 60000.0 ? 4 : at < 120000.0 ? 2 : 1) / pi); // no limit at all
                if (change) change (c, p);
                rack->solder (s, c, p);
            }
        return *this;
    }
    void key (int slot, const Source& s, float hz = 0.0f, std::uint32_t seed = 0, float velocity = 1.0f)
    {
        Rack::Press p;
        p.source = &s;
        p.hz = hz;
        p.seed = seed;
        p.velocity = velocity;
        rack->begin (slot, p);
    }
    Audio run (double seconds)
    {
        Audio a = synth::empty (seconds, at, 2);
        rack->render (a.channels[0].data(), a.channels[1].data(), a.length());
        return a;
    }
    std::unique_ptr<Rack> rack;
    double at;
};
const Source& oscillators()
{
    static const auto s = Source::oscillators();
    return *s;
}
Patch plain (int voices = 1) // one card, straight through, everything open
{
    Patch p;
    p.voices = voices;
    p.detune = 0.0f;
    p.width = 0.0f;
    p.cutoff = 20000.0f;
    p.resonance = 0.0f;
    p.drive = 0.0f;
    return p;
}

void parts()
{
    std::printf ("\n1. Every card has parts of its own\n");
    struct Range { const char* name; float low, high; float (*get) (const Parts&); };
    const Range ranges[] {
        { "pitch is 1 to 6 cents off", 1.0f, 6.0f, [] (const Parts& p) { return p.pitch; } },
        { "cutoff is 1.5 to 4% off: 15 to 40 Hz at 1 kHz", 0.0149f, 0.0405f, [] (const Parts& p) { return p.cutoff; } },
        { "resonance is 2 to 6% off", 0.02f, 0.06f, [] (const Parts& p) { return p.resonance; } },
        { "attack is 2 to 8% off", 0.02f, 0.08f, [] (const Parts& p) { return p.attack; } },
        { "decay is 2 to 8% off", 0.02f, 0.08f, [] (const Parts& p) { return p.decay; } },
        { "release is 2 to 8% off", 0.02f, 0.08f, [] (const Parts& p) { return p.release; } },
        { "gain is 0.2 to 0.8 dB off", 0.2f, 0.8f, [] (const Parts& p) { return p.gain; } },
        { "pan is 2 to 8% off", 0.02f, 0.08f, [] (const Parts& p) { return p.pan; } } };
    for (auto& r : ranges)
    {
        int wrong = 0, up = 0, count = 0;
        double sum = 0.0;
        for (std::uint32_t take = 0; take < 40; ++take)
        {
            const Rack rack (take);
            for (int s = 0; s < Rack::slots; ++s) for (int c = 0; c < Rack::cards; ++c)
            {
                const float v = r.get (rack.partsOf (s, c));
                wrong += std::abs (v) < r.low || std::abs (v) > r.high;
                up += v > 0.0f;
                sum += std::abs (v);
                ++count;
            }
        }
        check (wrong == 0 && up > 0.45 * count && up < 0.55 * count, r.name, sum / count * (r.high < 0.1f ? 100.0 : 1.0), r.high < 0.1f ? "% on average, as often up as down" : "on average, as often up as down");
    }

    // And you hear exactly that. One card at a time:
    double worst = 0.0, spread = 0.0;
    for (std::uint32_t take = 0; take < 10; ++take)
    {
        Bench b (plain(), take);
        b.key (0, oscillators(), 440.0f);
        b.run (0.1);
        double wanted = 0.0;
        Audio a = synth::empty (0.0, rate, 2);
        for (int i = 0; i < 40; ++i)
        {
            const auto piece = b.run (0.005);
            wanted += b.rack->centsOf (0, 0) / 40.0;
            a.channels[0].insert (a.channels[0].end(), piece.channels[0].begin(), piece.channels[0].end());
        }
        const double is = cents (a.channels[0], 440.0, 0.0, 0.2);
        worst = std::max (worst, std::abs (is - wanted));
        spread = std::max (spread, std::abs (is));
    }
    check (worst < 0.25 && spread > 3.0, "the sound is as far out of tune as the card, at most this wrong", worst, "cents");

    const auto card = [] (const std::function<void (Parts&)>& change, Patch p, double seconds, float hz = 110.0f, bool release = false)
    {
        Bench b (p);
        b.ideal ([&] (int c, Parts& q) { if (c == 0) change (q); });
        b.key (0, oscillators(), hz, 5);
        auto a = b.run (seconds);
        if (! release) return a;
        b.rack->release (0, 1.0);
        return b.run (1.0);
    };
    Patch low = plain();
    low.cutoff = 300.0f;
    const auto normal = card ([] (Parts&) {}, low, 1.6), higher = card ([] (Parts& p) { p.cutoff = 0.04f; }, low, 1.6);
    between (1.0, dB (tone (higher.channels[0], 1760.0, 1.0, 0.5).power / tone (normal.channels[0], 1760.0, 1.0, 0.5).power), 1.6, "a cutoff 4% higher lets the highs through", "dB (four stages: 1.36)");
    const auto left = card ([] (Parts& p) { p.gain = 0.8f; p.pan = -0.08f; }, plain(), 0.6), middle = card ([] (Parts&) {}, plain(), 0.6);
    between (0.7, dB (power (left.channels[0], 0.2, 0.6) / power (middle.channels[0], 0.2, 0.6)), 0.9, "a gain 0.8 dB higher is that much louder", "dB");
    Patch wide = plain();
    wide.width = 1.0f;
    const auto aside = card ([] (Parts& p) { p.pan = -0.08f; }, wide, 0.6, 1760.0f);
    between (0.8, dB (power (aside.channels[0], 0.2, 0.6) / power (aside.channels[1], 0.2, 0.6)), 1.5, "a card 8% to the left is louder there", "dB");
    const auto falls = [&] (float off) { const auto a = card ([=] (Parts& p) { p.release = off; }, plain(), 0.5, 220.0f, true); return dB (power (a.channels[0], 0.05, 0.1) / power (a.channels[0], 0.45, 0.5)); };
    between (1.05, falls (0.0f) / falls (0.07f), 1.09, "a release 7% longer takes that much longer to die away", "times");
}

void drift()
{
    std::printf ("\n2. They drift\n");
    Bench b (plain (8));
    b.ideal();
    b.key (0, oscillators(), 220.0f);
    b.run (0.5);
    constexpr int looks = 1500;
    constexpr double every = 0.1;
    std::vector<std::vector<double>> path (8, std::vector<double> (looks));
    Channel l (480), r (480);
    for (int i = 0; i < looks; ++i)
    {
        for (int c = 0; c < 8; ++c) path[(size_t) c][(size_t) i] = b.rack->centsOf (0, c) + 45.0 * b.rack->droop();
        for (int n = 0; n < (int) (every * 100); ++n) b.rack->render (l.data(), r.data(), 480);
    }
    double inside = 0.0, all = 0.0, slow = 0.0, size = 0.0, alike = 0.0, again = 0.0, top = 0.0;
    for (int c = 0; c < 8; ++c)
    {
        auto& p = path[(size_t) c];
        double mean = 0.0, square = 0.0;
        for (double v : p) mean += v / looks;
        for (double& v : p) { v -= mean; square += v * v / looks; top = std::max (top, std::abs (v)); }
        size += std::sqrt (square) / 8.0;
        for (int k = 1; k < looks / 2; ++k)
        {
            double re = 0.0, im = 0.0;
            for (int i = 0; i < looks; ++i) { re += p[(size_t) i] * std::cos (2.0 * pi * k * i / looks); im += p[(size_t) i] * std::sin (2.0 * pi * k * i / looks); }
            const double hz = k / (looks * every), e = re * re + im * im;
            all += e;
            if (hz >= 0.045 && hz <= 0.31) inside += e;
            if (hz < 0.045) slow += e;
        }
        for (int lag = 100; lag < looks / 2; ++lag) // does it ever do the same again?
        {
            double s = 0.0;
            for (int i = 0; i + lag < looks; ++i) s += p[(size_t) i] * p[(size_t) (i + lag)];
            again = std::max (again, s / (looks - lag) / square);
        }
    }
    for (int c = 0; c < 8; ++c) for (int d = 0; d < c; ++d)
    {
        double s = 0.0, x = 0.0, y = 0.0;
        for (int i = 0; i < looks; ++i) { s += path[(size_t) c][(size_t) i] * path[(size_t) d][(size_t) i]; x += path[(size_t) c][(size_t) i] * path[(size_t) c][(size_t) i]; y += path[(size_t) d][(size_t) i] * path[(size_t) d][(size_t) i]; }
        alike += s / std::sqrt (x * y) / 28.0;
    }
    check (inside > 0.85 * all, "nearly all of it is between 0.05 and 0.3 Hz", 100.0 * inside / all, "%");
    between (0.7, size, 1.8, "how far it goes, on average", "cents");
    check (top < 7.0, "and at most", top, "cents, in two and a half minutes");
    check (again < 0.6, "it never does the same again: at most this much alike", 100.0 * again, "%");
    between (-0.05, alike, 0.3, "every card goes its own way: alike", "(they share a supply: 0.1)");

    // The filters drift too: the same key twice, once with a steady rack.
    const auto wanders = [] (float age)
    {
        Patch p = plain();
        p.cutoff = 300.0f;
        p.age = age;
        Bench q (p);
        q.ideal();
        q.key (0, oscillators(), 110.0f, 5);
        q.run (3.0);
        const auto a = q.run (14.0);
        std::vector<double> levels;
        for (int i = 0; i < 140; ++i) levels.push_back (dB (tone (a.channels[0], 1760.0, i * 0.1, 0.1).power / tone (a.channels[0], 110.0, i * 0.1, 0.1).power));
        double mean = 0.0, square = 0.0;
        for (double v : levels) mean += v / (double) levels.size();
        for (double v : levels) square += (v - mean) * (v - mean) / (double) levels.size();
        return std::sqrt (square);
    };
    const double steady = wanders (0.0f), moves = wanders (0.5f);
    check (moves > 0.12 && moves < 0.8 && steady < 0.1 * moves, "the highs of one held note come and go with the filter", moves, "dB");
}

void running()
{
    std::printf ("\n3. Oscillators run on, and gates open sloppily\n");
    // Where is the wave at the start of a note?
    double x = 0.0, y = 0.0;
    std::vector<double> starts;
    Bench b (plain());
    b.ideal();
    for (int i = 0; i < 48; ++i)
    {
        b.key (0, oscillators(), 220.0f);
        const auto a = b.run (0.12);
        const double p = tone (a.channels[0], 220.0, 0.02, 0.09).phase;
        x += std::cos (p) / 48.0;
        y += std::sin (p) / 48.0;
        b.rack->release (0, 0.02);
        b.run (0.1);
    }
    check (std::hypot (x, y) < 0.35, "every note starts somewhere else in the wave; alike", 100.0 * std::hypot (x, y), "%");

    // A key that's pressed again while it sounds: the wave goes on where it was.
    Patch p = plain();
    p.age = 0.0f;
    Bench again (p);
    again.key (0, oscillators(), 220.0f);
    const auto before = again.run (0.5);
    again.key (0, oscillators(), 220.0f);
    auto after = again.run (0.5);
    after.channels[0].insert (after.channels[0].begin(), before.channels[0].begin(), before.channels[0].end());
    double turn = tone (after.channels[0], 220.0, 0.7, 0.2).phase - tone (after.channels[0], 220.0, 0.2, 0.2).phase;
    turn -= 2.0 * pi * std::round (turn / (2.0 * pi));
    check (std::abs (turn) < 0.05, "pressed again, it runs on without starting over", turn * 180.0 / pi, "degrees off");

    // When does each card open? Listen to them one by one, with a sound that's always there: noise.
    Random random (4);
    const auto noise = loop (made (1.0, [&] (double) { return random.between (-0.5f, 0.5f); }), 0.0f);
    std::vector<double> times;
    double same = 0.0;
    for (int press = 0; press < 24; ++press)
        for (int only = 0; only < 8; only += 7)
        {
            const auto opens = [&] (float age)
            {
                Patch q = plain (8);
                q.age = age;
                Bench c (q);
                c.ideal ([&] (int i, Parts& t) { if (i != only) t.gain = -400.0f; });
                c.key (0, *noise, 0.0f, (std::uint32_t) press + 1);
                const auto a = c.run (0.01);
                for (size_t i = 0; i < a.channels[0].size(); ++i) if (std::abs (a.channels[0][i]) > 0.002f) return 1000.0 * (double) i / rate;
                return 99.0;
            };
            // (With perfect parts nobody waits, but then a gain can't be off either; so that's one card by itself.)
            Bench c ([] { Patch q = plain(); q.age = 0.0f; return q; }());
            c.ideal();
            c.key (0, *noise, 0.0f, (std::uint32_t) press + 1);
            const auto a = c.run (0.01);
            size_t first = 0;
            while (std::abs (a.channels[0][first]) <= 0.002f) ++first;
            times.push_back (opens (0.5f) - 1000.0 * (double) first / rate);
            same = std::max (same, times.size() % 2 == 0 ? std::abs (times[times.size() - 1] - times[times.size() - 2]) : 0.0);
        }
    const auto [least, most] = std::minmax_element (times.begin(), times.end());
    check (*least > 0.03 && *most < 1.65 && *most - *least > 0.9, "gates open 0.1 to 1.5 ms late, at least", *least, "ms");
    check (*most < 1.65, "and at most (measured to about 0.1 ms)", *most, "ms");
    check (same > 0.1, "two cards of one key aren't on time together: apart, at most", same, "ms");

    // Eight cards, every time a different start, but never a hollow one.
    Patch stack = plain (8);
    double weakest = 1.0e9, strongest = 0.0;
    Bench many (stack);
    for (int i = 0; i < 24; ++i)
    {
        many.key (0, oscillators(), 55.0f);
        const auto a = many.run (0.35);
        many.rack->release (0, 0.02);
        many.run (0.1);
        const double level = tone (a.channels[0], 55.0, 0.04, 0.3).power;
        weakest = std::min (weakest, level);
        strongest = std::max (strongest, level);
    }
    check (dB (strongest / weakest) < 13.0 && dB (strongest / weakest) > 3.0, "no two notes hit alike, but none is hollow: loudest against softest lows", dB (strongest / weakest), "dB");
}

void waves()
{
    std::printf ("\n4. Waves that aren't perfect\n");
    // Two periods on top of each other: that leaves the sawtooth (the square is an octave lower, and cancels out).
    const auto ramp = [] (float leak, float slew, float hz)
    {
        Bench b (plain());
        b.ideal ([=] (int, Parts& p) { p.leak = leak; if (slew > 0.0f) p.slew = slew; });
        b.key (0, oscillators(), hz, 3);
        b.run (1.5);
        return b.run (0.5).channels[0];
    };
    const auto bow = [&] (float leak)
    {
        const auto x = ramp (leak, 0.0f, 60.0f);
        const int period = 800; // 60 Hz
        std::vector<double> one ((size_t) period);
        for (int i = 0; i < period; ++i) one[(size_t) i] = x[(size_t) (4000 + i)] + x[(size_t) (4000 + i + period)];
        const int reset = (int) (std::min_element (one.begin(), one.end()) - one.begin());
        const auto at = [&] (double part) { return one[(size_t) ((reset + (int) (part * period)) % period)]; };
        const double start = at (0.1), end = at (0.9);
        return ((at (0.5) - 0.5 * (start + end)) / (end - start));
    };
    const double straight = bow (0.0f), bent = bow (1.0f / 0.04f);
    between (0.03, bent - straight, 0.09, "the ramp bends like a capacitor that fills: above the straight line", "of its height at 60 Hz");
    const double wanted = [] { const double c = 1.0 / 0.04 / 60.0; const auto f = [=] (double p) { return 1.0 - std::exp (-c * p); }; return (f (0.5) - 0.5 * (f (0.1) + f (0.9))) / (f (0.9) - f (0.1)); }();
    check (std::abs (bent - straight - wanted) < 0.012, "a real capacitor's curve would be", wanted, "of its height");

    const auto quick = ramp (0.0f, 0.0f, 1000.0f), lazy = ramp (0.0f, 15000.0f, 1000.0f);
    const auto loses = [&] (double hz) { return dB (tone (lazy, hz, 0.0, 0.02).power / tone (quick, hz, 0.0, 0.02).power); };
    between (-3.6, loses (15000.0), -2.2, "falling back takes time: the highs at 15 kHz give in", "dB");
    check (loses (2000.0) > -0.2, "and nothing at 2 kHz", loses (2000.0), "dB");

    // Next to nothing folds back: a high note has only its own overtones. (Without drift, and not at 3000 Hz: that
    // fits 64 times in 192 kHz, so whatever folds back would hide right behind an overtone.)
    double loudest = -300.0;
    for (const float hz : { 1046.5f, 2960.0f, 4186.0f })
    {
        Patch p = plain();
        p.age = 0.0f;
        Bench b (p);
        b.ideal();
        b.key (0, oscillators(), hz, 3);
        b.run (0.5);
        const auto high = b.run (0.5).channels[0];
        const double fundamental = tone (high, hz, 0.0, 0.4).power;
        for (double x = 200.0; x < 20000.0; x += 5.0)
            if (std::abs (std::remainder (x, 0.5 * hz)) > 60.0) loudest = std::max (loudest, dB (tone (high, x, 0.0, 0.4).power / fundamental));
    }
    check (loudest < -80.0, "next to nothing folds back, up to the highest C: the worst", loudest, "dB");

    // A voltage that's a little off isn't audible by itself, but it makes everything after it bend unevenly.
    const auto second = [] (float offset)
    {
        const auto s = loop (made (1.0, sine (500.0)), 500.0f);
        Bench b (plain());
        b.ideal ([=] (int, Parts& p) { p.offset = offset; });
        b.key (0, *s, 0.0f, 3);
        b.run (1.0);
        const auto a = b.run (0.5).channels[0];
        return dB (tone (a, 1000.0, 0.0, 0.1).power / tone (a, 500.0, 0.0, 0.1).power);
    };
    check (std::abs (second (0.03f) - second (-0.03f)) > 0.5, "a DC offset changes the even overtones: up and down differ", std::abs (second (0.03f) - second (-0.03f)), "dB");
}

void mixer()
{
    std::printf ("\n5. The mixer bends\n");
    const auto one = loop (made (1.0, sine (1000.0)), 1000.0f), other = loop (made (1.0, sine (1300.0)), 1300.0f);
    const auto play = [] (const std::vector<const Source*>& all, float drive, int voices = 1, bool bright = true, float age = 0.5f)
    {
        Patch p = plain (voices);
        p.age = age;
        p.drive = drive;
        if (! bright) p.cutoff = 2000.0f;
        Bench b (p);
        b.ideal();
        int slot = 0;
        for (auto* s : all) b.key (slot++, *s, 0.0f, 3);
        b.run (1.0);
        return b.run (0.6).channels[0];
    };
    const auto both = play ({ one.get(), other.get() }, 0.5f), first = play ({ one.get() }, 0.5f), second = play ({ other.get() }, 0.5f);
    const double reference = tone (both, 1000.0, 0.05, 0.1).power;
    // Two keys only meet in the mixer: what's new when they sound together was made there.
    for (const double hz : { 300.0, 700.0, 1600.0 })
    {
        const double together = dB (tone (both, hz, 0.05, 0.1).power / reference), apart = dB ((tone (first, hz, 0.05, 0.1).power + tone (second, hz, 0.05, 0.1).power) / reference);
        char what[90];
        std::snprintf (what, sizeof what, "1000 and 1300 Hz make %.0f Hz together", hz);
        check (together > -55.0 && together < -14.0 && apart < together - 20.0, what, together, "dB");
    }
    check (dB (tone (first, 2000.0, 0.05, 0.1).power / tone (first, 1000.0, 0.05, 0.1).power) > -60.0, "it's uneven: even overtones too", dB (tone (first, 2000.0, 0.05, 0.1).power / tone (first, 1000.0, 0.05, 0.1).power), "dB");

    // The louder it gets, the more it gives way. (No drift here: keys that drift apart add up to less as well.)
    const auto level = [&] (int keys, float drive)
    {
        const auto x = play (std::vector<const Source*> ((size_t) keys, one.get()), drive, 1, true, 0.0f);
        return dB (power (x, 0.1, 0.5));
    };
    const double soft = level (4, 0.0f) - level (1, 0.0f), hard = level (4, 1.0f) - level (1, 1.0f);
    check (soft < 11.6, "four keys at once would be 12 dB louder than one; they are", soft, "dB");
    check (hard < soft - 2.0, "and pushed", hard, "dB");

    // As many cards as you like: about as loud.
    Patch few, many;
    few.voices = 2;
    const auto loud = [] (const Patch& p)
    {
        double sum = 0.0;
        for (int i = 0; i < 6; ++i) { Bench b (p, (std::uint32_t) i); b.key (0, oscillators(), 110.0f); sum += power (b.run (1.0).channels[0], 0.05, 1.0); }
        return dB (sum);
    };
    check (std::abs (loud (many) - loud (few)) < 2.0, "eight cards against two", loud (many) - loud (few), "dB");
}

// The same card, worked out the slow way: straight from the circuit's equations, in very small steps.
struct Circuit
{
    double w, k, push, y[4] = {};
    void slope (const double* s, double x, double* d) const
    {
        const double in = std::tanh (push * x) * (1.0 + 0.45 * k) - k * std::tanh (s[3]);
        d[0] = w * std::tanh (in - s[0]);
        for (int i = 1; i < 4; ++i) d[i] = w * std::tanh (s[i - 1] - s[i]);
    }
    void step (double x0, double x1, double dt)
    {
        double a[4], b[4], c[4], d[4], t[4];
        slope (y, x0, a);
        for (int i = 0; i < 4; ++i) t[i] = y[i] + 0.5 * dt * a[i];
        slope (t, 0.5 * (x0 + x1), b);
        for (int i = 0; i < 4; ++i) t[i] = y[i] + 0.5 * dt * b[i];
        slope (t, 0.5 * (x0 + x1), c);
        for (int i = 0; i < 4; ++i) t[i] = y[i] + dt * c[i];
        slope (t, x1, d);
        for (int i = 0; i < 4; ++i) y[i] += dt / 6.0 * (a[i] + 2.0 * b[i] + 2.0 * c[i] + d[i]);
    }
};

void filters()
{
    std::printf ("\n6. Filters that bend\n");
    const double hz = 300.0;
    const auto s = loop (made (1.0, sine (hz)), (float) hz);
    double worst = 0.0, worstTurn = 0.0;
    for (const float resonance : { 0.0f, 0.4f, 0.85f })
        for (const float drive : { 0.0f, 0.5f, 1.0f })
        {
            Patch p = plain();
            p.age = 0.0f;
            p.cutoff = 600.0f;
            p.resonance = resonance;
            p.drive = drive;
            Bench b (p);
            b.ideal();
            b.key (0, *s, 0.0f, 3);
            b.run (4.0);
            const auto is = b.run (0.5).channels[0];

            const double push = 0.35 * std::exp2 (2.6 * drive), cutoff = 600.0 * std::exp2 (0.4 * std::log2 (hz / 110.0) + 1.4 * 0.3);
            Circuit c { 2.0 * pi * cutoff, 4.1 * resonance, push };
            const double bus = 0.6 * std::exp2 (1.6 * drive), rest = std::tanh (0.02), dt = 1.0 / (rate * 16);
            Channel truth;
            for (int i = 0; i < (int) (1.0 * rate * 16); ++i)
            {
                const auto in = [&] (int n) { return 0.32 * std::sqrt (2.0) * std::sin (2.0 * pi * hz * n * dt); };
                c.step (in (i), in (i + 1), dt);
                if (i % 16 != 15 || i < 0.5 * rate * 16) continue;
                const double v = std::tanh (1.2 * c.y[3]) / (1.2 * std::pow (push, 0.8));
                truth.push_back ((float) ((std::tanh (v * bus + 0.02) - rest) / (bus * (1.0 - rest * rest))));
            }
            const auto base = tone (is, hz, 0.0, 0.45), trueBase = tone (truth, hz, 0.0, 0.45);
            for (int h = 1; h < 10; h += 2)
            {
                const auto x = tone (is, hz * h, 0.0, 0.45), t = tone (truth, hz * h, 0.0, 0.45);
                if (dB (t.power / trueBase.power) < -60.0) continue;
                worst = std::max (worst, std::abs (dB (x.power / t.power)));
                worstTurn = std::max (worstTurn, std::abs (std::remainder (x.phase - h * base.phase - t.phase + h * trueBase.phase, 2.0 * pi)));
            }
        }
    check (worst < 0.4, "overtones against the circuit's own equations, nine settings: at most this far off", worst, "dB");
    check (worstTurn < 0.16, "and their phases (what keeps DC out turns them a little)", worstTurn * 180.0 / pi, "degrees");

    // How much a tone at the cutoff sticks out: a lot when it's soft, less when it's pushed.
    const auto rings = [&] (float drive)
    {
        const double f = 1000.0;
        const auto level = [&] (double at)
        {
            Patch p = plain();
            p.age = 0.0f;
            p.resonance = 0.9f;
            p.drive = drive;
            p.cutoff = (float) (f / std::exp2 (0.4 * std::log2 (at / 110.0) + 1.4 * 0.3));
            const auto t = loop (made (1.0, sine (at)), (float) at);
            Bench b (p);
            b.ideal();
            b.key (0, *t, 0.0f, 3, 1.0f);
            b.run (2.5);
            return dB (tone (b.run (0.5).channels[0], at, 0.0, 0.1).power);
        };
        return level (f) - level (125.0);
    };
    const double gentle = rings (0.0f), pushed = rings (1.0f);
    check (gentle > 4.0 && pushed < gentle - 3.0, "resonance sticks out when it's soft", gentle, "dB");
    check (pushed < gentle - 3.0, "and is held back when it's pushed", pushed, "dB");

    // All the way up it sings, but it stays where it is.
    Patch p = plain();
    p.resonance = 1.0f;
    p.cutoff = 700.0f;
    Bench b (p);
    b.key (0, oscillators(), 55.0f);
    b.run (1.0);
    const auto a = b.run (2.0).channels[0];
    float top = 0.0f;
    for (float v : a) top = std::max (top, std::abs (v));
    check (std::isfinite (top) && top < 1.5f, "all the way up it doesn't run away: peak", top, "x full scale");
}

void supply()
{
    std::printf ("\n7. One supply, and cards that hear each other\n");
    const auto sags = [] (int keys, int voices, float velocity, float drive, double* after)
    {
        Patch p;
        p.voices = voices;
        p.drive = drive;
        Bench b (p);
        const float hz[] { 55.0f, 110.0f, 130.8f, 164.8f, 196.0f, 220.0f };
        for (int i = 0; i < keys; ++i) b.key (i, oscillators(), hz[i], 0, velocity);
        double deepest = 0.0;
        for (int i = 0; i < 200; ++i) { b.run (0.001); deepest = std::max (deepest, (double) b.rack->droop()); }
        for (int i = 0; i < keys; ++i) b.rack->release (i, 0.03);
        b.run (0.4);
        if (after != nullptr) *after = b.rack->droop();
        return 100.0 * deepest;
    };
    double after = 0.0;
    const double full = sags (6, 8, 1.0f, 0.5f, &after), single = sags (1, 8, 1.0f, 0.5f, nullptr), quiet = sags (1, 1, 0.4f, 0.0f, nullptr);
    between (2.0, full, 9.0, "six keys on eight cards pull it down by", "%");
    between (0.6, single, 4.0, "one key by", "%");
    check (quiet < 0.5 * single, "one soft card by hardly anything", quiet, "%");
    check (100.0 * after < 0.15 * full, "0.4 s later it's back", 100.0 * after, "%");

    // It pulls the pitch and the level down with it: the same soft note, with and without loud ones next to it.
    const auto quietTone = loop (made (1.0, sine (3000.0)), 3000.0f), loud = loop (made (1.0, sine (200.0)), 200.0f);
    const auto listen = [&] (bool crowd, std::uint32_t take)
    {
        Bench b (plain (1), take);
        b.ideal();
        b.key (0, *quietTone, 0.0f, 3, 0.25f);
        b.run (0.5);
        if (crowd) for (int i = 1; i < 7; ++i) b.key (i, *loud);
        const auto a = b.run (0.5).channels[0];
        std::pair<double, double> all;
        for (int i = 0; i < 40; ++i) { all.first += cents (a, 3000.0, 0.05 + 0.01 * i, 0.05) / 40.0; all.second += tone (a, 3000.0, 0.05 + 0.01 * i, 0.05).power / 40.0; }
        return all;
    };
    double flatter = 0.0, softer = 0.0;
    for (std::uint32_t take = 0; take < 8; ++take)
    {
        const auto alone = listen (false, take), crowded = listen (true, take);
        flatter += (alone.first - crowded.first) / 8.0;
        softer += dB (alone.second / crowded.second) / 8.0;
    }
    between (0.3, flatter, 4.0, "a soft note next to six loud ones goes flat by", "cents");
    between (0.2, softer, 14.0, "and softer by", "dB");

    // Crosstalk: two cards, hard left and right, half an octave apart. What's left of the one on the other's side?
    double least = 0.0, most = -200.0, wrong = 0.0;
    for (std::uint32_t take = 0; take < 8; ++take)
    {
        const float leakage = Rack (take).partsOf (0, 0).leakage;
        double low = 0.0;
        const auto play = [&] (float leaks)
        {
            Patch p = plain (2);
            p.width = 1.0f;
            p.detune = 300.0f;
            Bench b (p);
            b.ideal ([&] (int c, Parts& q) { if (c < 2) q.leakage = leaks; });
            b.key (0, oscillators(), 1000.0f, 3);
            b.run (2.0);
            const auto a = b.run (0.5);
            low = 1000.0 * std::exp2 (b.rack->centsOf (0, b.rack->placeOf (0, 2)) / 1200.0);
            return a;
        };
        // (Where the flat one is: left. What's added on the right when they leak is what leaks.)
        const auto with = play (leakage), without = play (0.0f);
        auto added = with.channels[1];
        for (size_t i = 0; i < added.size(); ++i) added[i] -= without.channels[1][i];
        const double is = dB (tone (added, low, 0.0, 0.5).power / tone (with.channels[0], low, 0.0, 0.5).power);
        least = std::min (least, is);
        most = std::max (most, is);
        wrong = std::max (wrong, std::abs (is - 20.0 * std::log10 (leakage)));
    }
    check (most < -63.0 && most > -72.0, "a card hears the one next to it: at most", most, "dB");
    check (least > -82.0 && least < -70.0, "and at least", least, "dB");
    check (wrong < 3.0, "which is what its parts say, to within", wrong, "dB");
}

void recordings()
{
    std::printf ("\nYour own sound\n");
    // With everything perfect and one card, it's the recording through a filter: in tune and on time.
    const auto line = synth::play ({ { 110.0, 0.0, 0.4 }, { 164.8, 0.5, 0.4 }, { 130.8, 1.0, 0.4 }, { 220.0, 1.5, 0.4 } }, 2.2);
    const auto s = source (line);
    check (s->gates.size() == 4, "hears four notes", (double) s->gates.size(), "gates");
    Patch p;
    p.detune = 20.0f;
    const auto t = record (*s, p, 0);
    check (t.audio.length() == line.length(), "takes exactly as long as the recording", t.audio.length() / rate, "s");
    const auto on = Listener::listen (t.audio);
    double late = 0.0;
    for (size_t i = 0; i < std::min (on.segments.size(), s->gates.size()); ++i) late = std::max (late, std::abs (on.segments[i].start - s->gates[i].start) / rate * 1000.0);
    check (on.segments.size() == s->gates.size() && late < 25.0, "every note stays in its place, to within", late, "ms");
    const auto loudness = [] (const Audio& a, int n) { double sum = 0.0; for (auto& c : a.channels) { Ear e (a.rate); for (int i = 0; i < n; ++i) e (c[(size_t) i]); sum += e.sum / a.width(); } return dB (sum); };
    between (1.95, loudness (t.audio, line.length()) - loudness (line, line.length()), 2.05, "louder to an ear by", "dB");

    // The attack isn't smeared out: how fast each note gets to half its strength.
    const auto rises = [&] (const Channel& x, double at)
    {
        double top = 0.0;
        for (int i = 0; i < 40; ++i) top = std::max (top, power (x, at + i * 0.002, at + i * 0.002 + 0.01));
        for (int i = 0; i < 400; ++i) if (power (x, at + i * 0.0005 - 0.005, at + i * 0.0005 + 0.005) > 0.25 * top) return i * 0.5;
        return 200.0;
    };
    double was = 0.0, is = 0.0;
    for (auto& g : s->gates) { was += rises (line.channels[0], g.start / rate) / 4.0; is += rises (t.audio.channels[0], g.start / rate) / 4.0; }
    check (is < was + 3.0, "notes start as fast as they did: half as loud after", is, "ms");

    // A long note, far out of tune: the card has to go back time and again. You shouldn't hear it do so.
    const auto held = loop (made (4.0, [] (double x) { double y = 0.0; for (int h = 1; h < 12; ++h) y += 0.2 / h * std::sin (2.0 * pi * 220.0 * h * x + h * h); return y; }), 220.0f);
    Patch far = plain (2);
    far.detune = 50.0f;
    far.cutoff = 3000.0f;
    Bench b (far);
    b.ideal ([] (int c, Parts& q) { if (c != 0) q.gain = -400.0f; });
    b.key (0, *held, 0.0f, 3);
    b.run (1.0);
    double worst = -200.0, tuned = 0.0;
    for (int i = 0; i < 160; ++i)
    {
        auto piece = b.run (0.05).channels[0];
        const double hz = 220.0 * std::exp2 (b.rack->centsOf (0, 0) / 1200.0), all = power (piece, 0.0, 0.05);
        if (i % 10 == 0) tuned = std::max (tuned, std::abs (std::abs (b.rack->centsOf (0, 0)) - 50.0));
        // Take its overtones out; what's left is what doesn't belong there.
        for (int pass = 0; pass < 3; ++pass)
            for (int h = 1; h < 24; ++h)
            {
                double c = 0.0, q = 0.0;
                for (size_t n = 0; n < piece.size(); ++n) { c += piece[n] * std::cos (2.0 * pi * hz * h * (double) n / rate); q += piece[n] * std::sin (2.0 * pi * hz * h * (double) n / rate); }
                c *= 2.0 / (double) piece.size();
                q *= 2.0 / (double) piece.size();
                for (size_t n = 0; n < piece.size(); ++n) piece[n] -= (float) (c * std::cos (2.0 * pi * hz * h * (double) n / rate) + q * std::sin (2.0 * pi * hz * h * (double) n / rate));
            }
        worst = std::max (worst, dB (power (piece, 0.0, 0.05) / all));
    }
    check (tuned < 8.0, "a card 50 cents out of tune, plus its drift of", tuned, "cents");
    check (worst < -30.0, "going back isn't audible: what doesn't belong is", worst, "dB");
    const double lag = b.rack->position (0);
    check (lag >= 0.0 && lag <= held->length, "and it's still where it should be");

    // Both sides of a stereo recording stay where they are.
    auto stereo = synth::empty (1.0, rate, 2);
    for (size_t i = 0; i < stereo.channels[0].size(); ++i) { stereo.channels[0][i] = (float) sine (400.0) ((double) i / rate); stereo.channels[1][i] = (float) sine (600.0) ((double) i / rate); }
    Bench two (plain (8));
    const auto st = loop (std::make_shared<Audio> (stereo), 400.0f);
    two.key (0, *st, 0.0f, 3);
    two.run (0.5);
    const auto out = two.run (0.4);
    check (dB (tone (out.channels[0], 400.0, 0.0, 0.4).power / tone (out.channels[1], 400.0, 0.0, 0.4).power) > 14.0, "left stays left", dB (tone (out.channels[0], 400.0, 0.0, 0.4).power / tone (out.channels[1], 400.0, 0.0, 0.4).power), "dB");
}

void loops()
{
    std::printf ("\nLoops\n");
    Audio pad = synth::empty (2.0);
    for (const double hz : { 110.0, 165.0, 220.0, 277.5 })
        for (int h = 1; h < 20; ++h)
            for (size_t i = 0; i < pad.channels[0].size(); ++i) pad.channels[0][i] += (float) (0.1 / h * std::sin (2.0 * pi * hz * h * (double) i / 48000.0 + h * hz));
    const auto s = source (pad);
    check (s->loops, "hears that a pad goes round");
    const auto t = record (*s, {}, 0);
    check (t.audio.length() == pad.length(), "stays exactly as long");
    const auto& x = t.audio.channels[0];
    double usual = 0.0;
    for (size_t i = 20000; i < 60000; ++i) usual = std::max (usual, (double) std::abs (x[i] - x[i - 1]));
    check (std::abs (x.front() - x.back()) < usual, "goes round without a click", std::abs (x.front() - x.back()) / usual * 100.0, "% of the biggest normal step");
    // Held, it goes on.
    Bench b ({});
    b.key (0, *s);
    b.run (5.0);
    check (b.rack->sounding (0) && power (b.run (0.5).channels[0], 0.0, 0.5) > 1.0e-4, "goes on for as long as you hold the key");
    b.rack->release (0);
    b.run (1.0);
    check (! b.rack->sounding (0), "and stops when you let go");
}

void playing()
{
    std::printf ("\nPlaying\n");
    const auto s = source (synth::play ({ { 110.0, 0.0, 0.4 }, { 164.8, 0.5, 0.4 } }, 1.2));
    const auto a = record (*s, {}, 3), b = record (*s, {}, 3), c = record (*s, {}, 4);
    check (a.audio.channels == b.audio.channels, "the same take is the same, to the last bit");
    check (a.audio.channels != c.audio.channels, "a new take is a different one");
    // What you hear when you press Play is what you drag out.
    Bench live ({}, 3);
    live.key (0, *s, 0.0f, Take::seed);
    const auto heard = live.run (1.0);
    double far = 0.0;
    for (size_t i = 0; i < heard.channels[0].size(); ++i) far = std::max (far, (double) std::abs (heard.channels[0][i] * a.trim - a.audio.channels[0][i]));
    check (far < 1.0e-5, "what you hear is what you drag out: at most", dB (far * far + 1e-20), "dB apart");
    // And again, after something else.
    live.run (1.0);
    live.key (4, oscillators(), 110.0f);
    live.run (0.5);
    live.rack->release (4, 0.02);
    live.run (0.5);
    live.key (0, *s, 0.0f, Take::seed);
    check (live.run (1.0).channels == heard.channels, "every time you press Play");
    // Two presses of the same key are never the same.
    Bench twice ({});
    twice.key (1, *s);
    const auto one = twice.run (0.3);
    twice.rack->release (1, 0.01);
    twice.run (0.3);
    twice.key (1, *s);
    check (one.channels != twice.run (0.3).channels, "two presses are never the same");

    // Dials move without a click: a big step in every one of them at once.
    Bench dials ({});
    dials.key (0, oscillators(), 220.0f);
    dials.run (1.0);
    const auto steps = [] (const Audio& x) { double most = 0.0; for (size_t i = 2; i < x.channels[0].size(); ++i) most = std::max (most, (double) std::abs (x.channels[0][i] - 2.0f * x.channels[0][i - 1] + x.channels[0][i - 2])); return most; };
    const double calm = steps (dials.run (0.3));
    Patch other;
    other.voices = 4;
    other.width = 0.1f;
    other.detune = 30.0f;
    other.cutoff = 900.0f;
    dials.rack->setPatch (other);
    check (steps (dials.run (0.3)) < 2.0 * calm, "turning the dials doesn't click");
    dials.rack->setStack (false);
    check (steps (dials.run (0.3)) < 2.0 * calm, "nor does the button");

    // Every key at once, let go, and it's quiet again.
    Bench all ({});
    for (int i = 0; i < Rack::slots; ++i) all.key (i, oscillators(), 55.0f * (float) (i + 1));
    float top = 0.0f;
    const auto ten = all.run (1.0);
    for (float v : ten.channels[0]) top = std::max (top, std::abs (v));
    check (top < 2.0f, "ten keys at once: peak", top, "x full scale");
    for (int i = 0; i < Rack::slots; ++i) all.rack->release (i);
    all.run (1.5);
    bool quiet = true;
    for (int i = 0; i < Rack::slots; ++i) quiet = quiet && ! all.rack->sounding (i);
    const auto rest = all.run (0.2);
    for (float v : rest.channels[0]) quiet = quiet && std::abs (v) < 1.0e-4f;
    check (quiet, "all let go: silence");
}

void listening()
{
    std::printf ("\nListening\n");
    for (const double hz : { 41.2, 65.41, 110.0, 261.63, 698.46, 1318.5 })
    {
        const auto h = Listener::listen (synth::play ({ { hz } }, 1.8));
        const int midi = (int) std::lround (69.0 + 12.0 * std::log2 (hz / 440.0));
        char what[80];
        std::snprintf (what, sizeof what, "a note of %.1f Hz", hz);
        check (h.kind == Heard::Kind::note && h.midi == midi, what, h.hz, "Hz heard");
    }
    Audio sine = synth::empty (1.0);
    for (size_t i = 0; i < sine.channels[0].size(); ++i) sine.channels[0][i] = (float) (0.5 * std::sin (2.0 * pi * 330.0 * (double) i / 48000.0));
    const auto s = Listener::listen (sine);
    check (s.kind == Heard::Kind::note && s.midi == 64, "a sine", s.hz, "Hz heard");
    for (const auto& chord : std::vector<std::vector<Note>> { { { 130.81 }, { 164.81 }, { 196.0 } }, { { 220.0 }, { 261.63 }, { 329.63 }, { 392.0 } }, { { 174.61 }, { 220.0 }, { 261.63 } }, { { 110.0 }, { 220.0 }, { 261.63 }, { 329.63 }, { 493.88 } }, { { 55.0 }, { 164.81 }, { 220.0 }, { 277.18 } }, { { 130.81 }, { 155.56 }, { 196.0 }, { 233.08 } } })
    {
        const auto h = Listener::listen (synth::play (chord, 1.8));
        check (h.kind == Heard::Kind::chord && std::abs (h.hz - chord[0].hz) < 3.0, "a chord, lowest note", h.hz, "Hz");
    }
    // An octave is one row of overtones.
    check (Listener::listen (synth::play ({ { 82.41 }, { 164.81 } }, 1.8)).midi == 40, "an octave is one note");
    // Already a unison: it beats, but it's one long note, not a row of attacks.
    std::vector<Note> super;
    for (const double c : { -20.0, -11.0, -4.0, 0.0, 4.0, 11.0, 19.0 }) { Note n { 220.0, 0.0, 3.5, c, (c + 30.0) * 0.0002 }; n.level = 0.1; super.push_back (n); }
    const auto h = Listener::listen (synth::play (super, 4.0));
    check (h.segments.size() == 1 && h.midi == 57, "a supersaw that beats is one note", h.hz, "Hz heard");
    Audio noise = synth::empty (1.5);
    Random random (9);
    for (auto& x : noise.channels[0]) x = random.between (-0.4f, 0.4f);
    check (Listener::listen (noise).kind == Heard::Kind::noise, "noise");
}

void oddities()
{
    std::printf ("\nOdd files and odd settings\n");
    const auto fine = [] (const Audio& a, const Patch& p, const char* what)
    {
        const auto s = source (a);
        if (s == nullptr) { check (true, what); return; }
        const auto t = record (*s, p, 0);
        bool good = true;
        float top = 0.0f, was = 0.0f;
        for (auto& c : a.channels) for (float x : c) was = std::max (was, std::abs (x));
        for (auto& c : t.audio.channels) for (float x : c) { good = good && std::isfinite (x); top = std::max (top, std::abs (x)); }
        check (good && std::isfinite (t.trim) && top < was * 6.0f && t.audio.length() >= a.length(), what, top / was, "times its peak");
    };
    fine (synth::empty (1.0), {}, "silence");
    fine (synth::empty (0.0), {}, "nothing at all");
    fine (synth::play ({ { 440.0, 0.0, 0.004 } }, 0.01), {}, "ten milliseconds");
    Audio click = synth::empty (0.5);
    click.channels[0][9000] = 1.0f;
    fine (click, {}, "a click");
    Audio dc = synth::empty (0.5);
    for (auto& x : dc.channels[0]) x = 0.5f;
    if (const auto s = source (dc)) { const auto t = record (*s, {}, 0); bool good = true; for (float x : t.audio.channels[0]) good = good && std::isfinite (x); check (good, "a constant"); }
    else check (true, "a constant");
    for (const double r : { 22050.0, 44100.0, 96000.0, 192000.0 })
    {
        auto a = synth::play ({ { 220.0, 0.1, 0.5 } }, 0.8, r);
        a.channels.push_back (a.channels[0]);
        for (size_t i = 0; i < a.channels[1].size(); ++i) a.channels[1][i] *= -0.5f; // stereo, and partly inside out
        char what[60];
        std::snprintf (what, sizeof what, "stereo at %.0f Hz", r);
        fine (a, {}, what);
    }
    fine (synth::example(), {}, "a chord");
    // Every dial at one of its ends, in every combination.
    const auto short_ = synth::play ({ { 98.0, 0.0, 0.1 } }, 0.15);
    const auto s = source (short_);
    bool good = true;
    float top = 0.0f;
    for (int bits = 0; bits < 128; ++bits)
    {
        const auto end = [&] (int bit, float low, float high) { return (bits >> bit) & 1 ? high : low; };
        const Patch p { (int) end (0, 1, 8), end (1, 0.0f, 100.0f), end (2, 0.0f, 1.0f), end (3, 0.0f, 1.0f), end (4, 60.0f, 20000.0f), end (5, 0.0f, 1.0f), end (6, 0.0f, 1.0f) };
        Bench b (p, 1);
        b.key (0, *s);
        b.key (1, oscillators(), 41.2f);
        b.key (2, oscillators(), 3520.0f);
        for (auto& c : b.run (0.15).channels) for (float x : c) { good = good && std::isfinite (x); top = std::max (top, std::abs (x)); }
    }
    check (good && top < 4.0f, "all 128 corners of the dials: peak", top, "x full scale");
    int asked = 0;
    check (! Take::record (*source (synth::play ({ { 220.0 } }, 1.0)), {}, std::make_shared<const Rack::Deck> (0), 2.0f, [&] { return ++asked > 2; }).usable(), "stops when it's told to");
}

void speed()
{
    std::printf ("\nSpeed\n");
    const auto s = loop (made (2.0, [] (double t) { return std::fmod (110.0 * t, 1.0) - 0.5; }), 110.0f);
    for (int kind = 0; kind < 2; ++kind)
    {
        double best = 1.0e9;
        for (int round = 0; round < 3; ++round)
        {
            Bench b ({});
            for (int i = 0; i < 4; ++i) b.key (i, kind == 0 ? oscillators() : *s, kind == 0 ? 110.0f * (float) (i + 1) : 0.0f);
            const auto start = std::chrono::steady_clock::now();
            b.run (0.5);
            best = std::min (best, std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count() / 0.5);
        }
        std::printf ("      %s: %.1f%% of one processor core per key\n", kind == 0 ? "own oscillators" : "a recording", 25.0 * best);
    }
}
} // namespace

int main (int argc, char** argv)
{
    // Any groups can be run by themselves: EngineTest drift supply
    const std::pair<const char*, void (*)()> groups[] { { "parts", parts }, { "drift", drift }, { "running", running }, { "waves", waves }, { "mixer", mixer }, { "filters", filters }, { "supply", supply }, { "recordings", recordings }, { "loops", loops }, { "playing", playing }, { "listening", listening }, { "oddities", oddities }, { "speed", speed } };
    for (auto& [name, run] : groups)
    {
        bool wanted = argc < 2;
        for (int i = 1; i < argc; ++i) wanted = wanted || std::strcmp (argv[i], name) == 0;
        if (wanted) run();
    }
    std::printf (failures == 0 ? "\nAll engine checks passed\n" : "\n%d checks FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
