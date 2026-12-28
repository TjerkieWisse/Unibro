#include "AnalogStack.h"
#include "Drums.h"
#include "core/Caster.h"
#include "core/Listener.h"
#include "core/UnisonMaker.h"
#include "core/VoiceCard.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>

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

double power (const Channel& x, double from, double to, double rate)
{
    double sum = 0.0;
    const int a = std::max (0, (int) (from * rate)), b = std::min ((int) x.size(), (int) (to * rate));
    for (int i = a; i < b; ++i) sum += (double) x[(size_t) i] * x[(size_t) i];
    return sum / std::max (1, b - a);
}
// How far `x` is from `truth`, in dB: 20 is a tenth, 40 a hundredth of it.
double match (const Channel& truth, const Channel& x, double from, double to, double rate)
{
    double wanted = 1e-20, wrong = 1e-20;
    for (int i = (int) (from * rate); i < std::min ((int) truth.size(), (int) (to * rate)); ++i)
    {
        const double t = truth[(size_t) i], d = t - x[(size_t) i];
        wanted += t * t;
        wrong += d * d;
    }
    return 10.0 * std::log10 (wanted / wrong);
}
Channel sum (const Audio& a)
{
    Channel m = a.channels[0];
    if (a.width() > 1) for (size_t i = 0; i < m.size(); ++i) m[i] = 0.5f * (m[i] + a.channels[1][i]);
    return m;
}
Channel side (const Audio& a)
{
    Channel m = a.channels[0];
    for (size_t i = 0; i < m.size(); ++i) m[i] = 0.5f * (m[i] - a.channels[1][i]);
    return m;
}
// Only what's under `hz`.
Channel lows (Channel x, double hz, double rate)
{
    const double k = 1.0 - std::exp (-2.0 * pi * hz / rate);
    for (int pass = 0; pass < 6; ++pass)
    {
        double y = 0.0;
        for (auto& s : x) { y += k * (s - y); s = (float) y; }
    }
    return x;
}
// One overtone's level over time, in blocks of 25 ms.
std::vector<double> track (const Channel& x, double hz, double from, double to, double rate)
{
    std::vector<double> levels;
    const int n = (int) (0.05 * rate), hop = n / 2;
    for (int at = (int) (from * rate); at + n < std::min ((int) x.size(), (int) (to * rate)); at += hop)
    {
        double re = 0.0, im = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double w = 0.5 - 0.5 * std::cos (2.0 * pi * i / n), angle = 2.0 * pi * hz * i / rate;
            re += w * x[(size_t) (at + i)] * std::cos (angle);
            im += w * x[(size_t) (at + i)] * std::sin (angle);
        }
        levels.push_back (10.0 * std::log10 (re * re + im * im + 1e-20));
    }
    return levels;
}
Channel speeded (const Channel& x, double cents)
{
    static const Interpolator interpolator;
    Channel padded (x.size() + 6000, 0.0f), out (x.size());
    std::copy (x.begin(), x.end(), padded.begin() + 100);
    const double r = ratio (cents);
    interpolator.read (padded.data(), 100.0, r, out.data(), std::min ((int) out.size(), (int) ((double) (padded.size() - 200) / r)));
    return out;
}

//==============================================================================
void voices()
{
    std::printf ("\nOne voice, next to a real detuned oscillator\n");
    for (const double hz : { 55.0, 130.81, 220.0, 440.0, 880.0 })
        for (const float cents : { 7.0f, -25.0f, 60.0f })
        {
            const double shift = 0.0031;
            const auto one = synth::play ({ { hz } }, 2.0), truth = synth::play ({ { hz, 0.0, 1.6, cents, shift } }, 2.0);
            Voice v;
            v.cents = cents;
            const auto heard = Listener::listen (one);
            v.shift.assign (heard.segments.size(), (float) shift);
            v.tune.assign (heard.segments.size(), 0.0f);
            const auto made = UnisonMaker::voiceOf (one, heard, v, 0.0f);
            char what[100];
            std::snprintf (what, sizeof what, "%4.0f Hz %+3.0f cents, attack %.0f dB, after it", hz, cents, match (truth.channels[0], made.channels[0], 0.0, 0.08, 48000));
            const double m = match (truth.channels[0], made.channels[0], 0.08, 1.6, 48000);
            check (m > (hz < 100 ? 14.0 : 20.0), what, m, "dB alike");
        }
    const std::vector<Note> chord { { 130.81 }, { 164.81 }, { 196.0 }, { 261.63 } };
    auto detuned = chord;
    for (auto& n : detuned) { n.cents = 14.0; n.shift = 0.004; }
    const auto one = synth::play (chord, 2.0), truth = synth::play (detuned, 2.0);
    Voice v;
    v.cents = 14.0f;
    const auto heard = Listener::listen (one);
    v.shift.assign (heard.segments.size(), 0.004f);
    v.tune.assign (heard.segments.size(), 0.0f);
    const double m = match (truth.channels[0], UnisonMaker::voiceOf (one, heard, v, 0.0f).channels[0], 0.0, 1.6, 48000);
    check (m > 14.0, "a chord of four, +14 cents", m, "dB alike");
}

std::vector<Note> arpeggio (double seconds, double step, bool octaves = true)
{
    std::vector<Note> notes;
    const double pitches[] = { 220.0, 261.63, 329.63, 440.0, 523.25, 440.0, 329.63, 261.63 };
    for (int i = 0; i * step < seconds - 0.01; ++i)
    {
        Note n;
        n.hz = pitches[i % 8] * (octaves && i % 16 > 7 ? 2.0 : 1.0);
        n.start = i * step;
        n.length = step * 0.7;
        n.release = step * 0.15;
        notes.push_back (n);
    }
    return notes;
}

void timing()
{
    std::printf ("\nTiming\n");
    const auto notes = arpeggio (8.0, 0.25);
    const auto one = synth::play (notes, 8.0);
    const auto heard = Listener::listen (one);
    check (heard.segments.size() == 32, "finds the attacks of 32 notes", (double) heard.segments.size(), "found");
    double late = 0.0;
    for (size_t i = 0; i < std::min (notes.size(), heard.segments.size()); ++i) late = std::max (late, std::abs (heard.segments[i].start / 48000.0 - notes[i].start));
    check (late < 0.004, "each where it starts, at most", late * 1000.0, "ms off");
    auto detuned = notes;
    for (auto& n : detuned) n.cents = 30.0;
    const auto truth = synth::play (detuned, 8.0);
    Voice v;
    v.cents = 30.0f;
    v.shift.assign (heard.segments.size(), 0.0f);
    v.tune.assign (heard.segments.size(), 0.0f);
    const auto made = UnisonMaker::voiceOf (one, heard, v, 0.0f);
    const double ours = match (truth.channels[0], made.channels[0], 7.0, 8.0, 48000), copy = match (truth.channels[0], speeded (one.channels[0], 30.0), 7.0, 8.0, 48000);
    check (ours > 15.0, "after 7 seconds a voice still plays in time", ours, "dB alike");
    check (copy < 3.0, "(a plain copy at another speed doesn't)", copy, "dB alike");
}

struct Unison { Heard heard; Settings settings; Stems stems; Audio out; };
Unison unison (const Audio& a, int take = 0, int voices = 0, float detune = 0.0f, float blend = 0.75f, float width = 0.45f, float analog = 0.65f)
{
    Unison u;
    u.heard = Listener::listen (a);
    u.settings.voices = voices > 0 ? voices : u.heard.voices;
    u.settings.detune = detune > 0.0f ? detune : u.heard.detune;
    u.settings.take = take;
    u.settings.analog = analog;
    if (const auto prepared = UnisonMaker::prepare (std::make_shared<Audio> (a), u.heard)) u.stems = UnisonMaker::make (*prepared, u.settings);
    u.out = mixDown (u.stems, balance (u.stems, blend, width));
    return u;
}

void whole()
{
    std::printf ("\nThe whole thing\n");
    const auto one = synth::play ({ { 220.0 } }, 2.0);
    const auto start = std::chrono::steady_clock::now();
    const auto u = unison (one);
    check (true, "a 2 second note, 7 voices", std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count(), "ms to make");
    const double was = power (one.channels[0], 0, 2, 48000), is = 0.5 * (power (u.out.channels[0], 0, 2, 48000) + power (u.out.channels[1], 0, 2, 48000));
    check (std::abs (10.0 * std::log10 (is / was)) < 1.0, "as loud as the original, but for", 10.0 * std::log10 (is / was), "dB");
    const double mono = power (sum (u.out), 0, 2, 48000);
    check (10.0 * std::log10 (mono / is) > -3.2, "in mono you lose no more than", 10.0 * std::log10 (mono / is), "dB");
    const double lr = 10.0 * std::log10 (power (u.out.channels[0], 0, 2, 48000) / power (u.out.channels[1], 0, 2, 48000));
    check (std::abs (lr) < 1.5, "left and right are balanced", lr, "dB");
    float cents[2] = {};
    for (auto& v : u.stems.voices) cents[v.pan > 0.0f] += v.cents;
    check (std::abs (cents[0]) < u.settings.detune * 0.6f && std::abs (cents[1]) < u.settings.detune * 0.6f, "neither ear is out of tune", std::max (std::abs (cents[0]), std::abs (cents[1])) / 3.0, "cents");

    // The laser zap: at the first moment copies are all in step, so the attack jumps out and then sweeps.
    Channel copies (one.channels[0].size(), 0.0f);
    for (const double c : { -18.0, -10.0, -3.0, 0.0, 4.0, 11.0, 18.0 }) { const auto x = speeded (one.channels[0], c); for (size_t i = 0; i < x.size(); ++i) copies[i] += x[i]; }
    const auto jump = [&] (const Channel& x) { return 10.0 * std::log10 (power (x, 0, 0.03, 48000) / power (x, 0.3, 1.5, 48000)) - 10.0 * std::log10 (power (one.channels[0], 0, 0.03, 48000) / power (one.channels[0], 0.3, 1.5, 48000)); };
    const auto clean = unison (one, 0, 0, 0.0f, 0.75f, 0.45f, 0.0f);
    check (std::abs (jump (clean.out.channels[0])) < 2.0 && std::abs (jump (clean.out.channels[1])) < 2.0, "no zap at the start: the attack is off by", jump (clean.out.channels[0]), "dB");
    check (jump (u.out.channels[0]) < 1.0 && jump (u.out.channels[0]) > -3.2, "with Analog up the circuit rounds it by", jump (u.out.channels[0]), "dB");
    check (jump (copies) > 3.0, "(with plain copies it's off by)", jump (copies), "dB");

    const auto off = mixDown (u.stems, {});
    check (std::memcmp (off.channels[0].data(), one.channels[0].data(), one.channels[0].size() * sizeof (float)) == 0, "with the button off it's the original, bit for bit");
    check (u.out.length() == one.length(), "exactly as long as the original");
    const auto again = unison (one);
    check (again.out.channels[0] == u.out.channels[0], "the same every time");
    check (unison (one, 1).out.channels[0] != u.out.channels[0], "another take is another take");
}

void lowEnd()
{
    std::printf ("\nLows\n");
    const auto bass = synth::play ({ { 55.0, 0.0, 3.0 } }, 3.4);
    const auto u = unison (bass);
    const auto alike = [&] (float analog) { return match (lows (bass.channels[0], 60.0, 48000), lows (sum (unison (bass, 0, 0, 0.0f, 0.75f, 0.45f, analog).out), 60.0, 48000), 0.0, 3.0, 48000); };
    const double kept = alike (0.0f), warm = alike (0.65f);
    check (kept > 18.0, "the bottom of a bass is still the original", kept, "dB alike");
    check (warm > 14.0, "with Analog up it goes through the circuit too", warm, "dB alike");
    const double wide = 10.0 * std::log10 (power (lows (side (u.out), 60.0, 48000), 0, 3, 48000) / power (lows (sum (u.out), 60.0, 48000), 0, 3, 48000));
    check (wide < -18.0, "and in the middle: its sides are at", wide, "dB");
    const double swing = [&]
    {
        const auto was = track (bass.channels[0], 55.0, 0.2, 3.0, 48000), is = track (sum (u.out), 55.0, 0.2, 3.0, 48000);
        double worst = 0.0;
        for (size_t i = 0; i < std::min (was.size(), is.size()); ++i) worst = std::max (worst, std::abs (is[i] - was[i]));
        return worst;
    }();
    check (swing < 1.5, "the 55 Hz never moves more than", swing, "dB");
}

void casting()
{
    std::printf ("\nCasting\n");
    // Line-ups as they come (as on a synth), next to the ones it picks: how weak does a note start at worst, and
    // how long are its lowest overtones nearly gone? Worked out from the voices themselves, over many takes.
    double weakest[2] = {}, gone[2] = {};
    Random random (5);
    constexpr int takes = 16;
    int spots = 0;
    for (const double hz : { 110.0, 220.0, 440.0 })
    {
        const auto heard = Listener::listen (synth::play ({ { hz, 0.0, 2.0 } }, 2.2));
        for (int take = 0; take < takes; ++take)
        {
            auto voices = Caster::cast (heard, { 7, 12.0f, take % 2 == 0 ? 0.0f : 0.65f, take }, 48000);
            for (int way = 0; way < 2; ++way)
            {
                if (way == 1) for (auto& v : voices) v.shift[0] = random.between (0.0f, 0.016f);
                const double centre = std::cos (0.75 * pi / 2.0), side = std::sin (0.75 * pi / 2.0) / std::sqrt ((double) voices.size());
                for (int j = 0; j < 200; ++j)
                {
                    double all = 0.0, original = 0.0;
                    for (int h = 1; h <= 10; ++h)
                    {
                        if (h * hz < 120.0) continue;
                        double re = centre, im = 0.0;
                        for (auto& v : voices)
                        {
                            const double angle = 2.0 * pi * h * hz * ((ratio (v.cents + v.tune[0]) - 1.0) * j * 0.01 - v.shift[0]);
                            re += side * std::cos (angle);
                            im += side * std::sin (angle);
                        }
                        all += (re * re + im * im) / (h * h);
                        original += 1.0 / (h * h);
                        if (h <= 3) { spots += way == 0 ? 1 : 0; gone[way] += re * re + im * im < 0.16 ? 1.0 : 0.0; }
                    }
                    if (j < 10) weakest[way] = std::min (weakest[way], 10.0 * std::log10 (all / original));
                }
            }
        }
    }
    check (weakest[0] > -4.5, "the weakest start of 48 notes, picked", weakest[0], "dB");
    check (weakest[1] < weakest[0] - 2.0, "(with random phases, as on a synth)", weakest[1], "dB");
    check (gone[0] < 0.85 * gone[1], "low overtones are nearly gone", 100.0 * gone[0] / spots, "% of the time");
    check (gone[1] > gone[0], "(with random phases)", 100.0 * gone[1] / spots, "% of the time");
}

// The energy per third of an octave, as a share of the whole, from 0.2 to 1.6 s.
std::vector<double> colour (const Channel& x)
{
    constexpr int n = 65536;
    Fft fft (n);
    std::vector<float> in (n), re (n / 2 + 1), im (n / 2 + 1);
    const auto window = hann (n);
    for (int i = 0; i < n; ++i) in[(size_t) i] = x[(size_t) (9600 + i)] * window[(size_t) i];
    fft.forward (in.data(), re.data(), im.data());
    std::vector<double> bands (28, 0.0);
    double all = 1.0e-20;
    for (size_t k = 1; k < re.size(); ++k)
    {
        const double e = (double) re[k] * re[k] + (double) im[k] * im[k];
        if (const int b = (int) std::floor (3.0 * std::log2 ((double) k * 48000.0 / n / 40.0)); b >= 0 && b < 28) bands[(size_t) b] += e;
        all += e;
    }
    for (auto& b : bands) b /= all;
    return bands;
}
// How different two of those are, as far as you'd hear it: in dB, over all bands within 45 dB of the whole.
double apart (const std::vector<double>& a, const std::vector<double>& b)
{
    double sum = 0.0;
    int count = 0;
    for (size_t i = 0; i < a.size(); ++i)
    {
        const double x = 10.0 * std::log10 (a[i] + 3.2e-5), y = 10.0 * std::log10 (b[i] + 3.2e-5);
        if (std::max (x, y) > -44.0) { sum += (x - y) * (x - y); ++count; }
    }
    return std::sqrt (sum / std::max (1, count));
}
// How much the overtones come and go, on average (dB). A single oscillator's don't.
double movement (const Channel& x, double hz)
{
    double all = 0.0;
    int count = 0;
    for (int h = 2; h <= 8; ++h, ++count)
    {
        auto levels = track (x, h * hz, 0.2, 1.6, 48000);
        double mean = 0.0, sum = 0.0;
        for (auto& l : levels) { l = std::max (l, -30.0); mean += l / (double) levels.size(); }
        for (double l : levels) sum += (l - mean) * (l - mean) / (double) levels.size();
        all += std::sqrt (sum);
    }
    return all / count;
}

void analog()
{
    std::printf ("\nAn old synth\n");
    // Next to a simulated one, that has nine oscillators where the engine has a recording of one.
    for (const double hz : { 110.0, 220.0, 440.0 })
    {
        const auto one = stack::single (hz);
        const auto detune = Listener::listen (one).detune;
        std::vector<double> real (28, 0.0), ours = real, before = real;
        double moves[2] = {};
        constexpr int takes = 4;
        for (int take = 0; take < takes; ++take)
        {
            const auto a = stack::play (hz, detune, (std::uint32_t) take + 40u), b = sum (unison (one, take, 9).out), c = sum (unison (one, take, 9, 1.3f * detune, 0.75f, 0.8f, 0.0f).out);
            const auto x = colour (a), y = colour (b), z = colour (c);
            for (size_t i = 0; i < real.size(); ++i) { real[i] += x[i] / takes; ours[i] += y[i] / takes; before[i] += z[i] / takes; }
            moves[0] += movement (a, hz) / takes;
            moves[1] += movement (b, hz) / takes;
        }
        char what[100];
        std::snprintf (what, sizeof what, "%3.0f Hz: next to a simulated stack its colour is off by", hz);
        check (apart (real, ours) < 3.0, what, apart (real, ours), "dB");
        check (apart (real, before) > 2.0 * apart (real, ours), "        (without Analog)", apart (real, before), "dB");
        check (std::abs (moves[0] - moves[1]) < 1.5, "        its overtones move as much, but for", moves[1] - moves[0], "dB");
    }

    // Nothing is detuned here, but no two oscillators are ever quite in tune.
    const auto one = synth::play ({ { 220.0 } }, 2.0);
    const double alive = movement (sum (unison (one, 0, 7, 0.001f).out), 220.0), still = movement (sum (unison (one, 0, 7, 0.001f, 0.75f, 0.45f, 0.0f).out), 220.0);
    check (alive > 1.0, "at Detune 0 its overtones still move", alive, "dB");
    check (still < 0.4 * alive, "(without Analog)", still, "dB");

    const auto notes = arpeggio (4.0, 0.25);
    const auto heard = Listener::listen (synth::play (notes, 4.0));
    const auto voices = Caster::cast (heard, { 7, 14.0f, 0.65f, 0 }, 48000);
    bool same = heard.segments.size() == 16, different = true;
    float most = 0.0f;
    for (auto& v : voices)
    {
        if (v.tune.size() != 16) { same = false; break; }
        same = same && v.tune[3] == v.tune[5] && v.tune[2] == v.tune[6]; // the arpeggio comes by these keys twice
        different = different && v.tune[2] != v.tune[3];
        for (float t : v.tune) most = std::max (most, std::abs (t));
    }
    check (same && different, "a voice is out by the same bit whenever a key comes back, at most", most, "cents");
    int groups[3] = {};
    for (auto& v : voices) ++groups[v.cents < -7.0f ? 0 : v.cents > 7.0f ? 2 : 1];
    check (groups[0] == 2 && groups[1] == 2 && groups[2] == 2, "in three groups: below, in tune and above");

    // The circuit they all end up in: overtones where there were none, and none that don't belong there.
    const auto through = [] (double hz, float drive, double& wrong)
    {
        constexpr int n = 65536;
        const int step = (int) std::lround (hz * n / 48000.0);
        Channel x (n), y (n);
        double level = 0.0;
        for (int i = 0; i < n; ++i)
            for (int h = 1; h * step < n * 0.4; ++h)
                x[(size_t) i] += (float) (std::sin (2.0 * pi * ((std::int64_t) h * step * i % n) / n) / h / std::pow (1.0 + std::pow (h * hz / 9000.0, 2.0), 2.0));
        for (float s : x) level += (double) s * s / n;
        const Warmth warmth { (float) (drive / std::sqrt (level)) };
        for (int i = 0; i < n; ++i) y[(size_t) i] = warmth (x[(size_t) i], x[(size_t) ((i + n - 1) % n)]);
        Fft fft (n);
        std::vector<float> re (n / 2 + 1), im (n / 2 + 1);
        fft.forward (y.data(), re.data(), im.data());
        double good = 0.0, bad = 0.0;
        for (int k = 1; k <= n / 2; ++k) (k % step == 0 ? good : bad) += (double) re[(size_t) k] * re[(size_t) k] + (double) im[(size_t) k] * im[(size_t) k];
        wrong = 10.0 * std::log10 (bad / good);
    };
    double wrong = 0.0;
    through (1975.5, 0.5f, wrong);
    check (wrong < -58.0, "false notes from the circuit, on a high B", wrong, "dB");
    for (const float amount : { 0.65f, 1.0f })
    {
        double worst = 0.0;
        const auto u = unison (one, 0, 0, 0.0f, 0.75f, 0.45f, amount);
        for (const float blend : { 0.25f, 0.5f, 0.75f, 1.0f })
            for (const float width : { 0.0f, 0.45f, 1.0f })
            {
                const auto out = mixDown (u.stems, balance (u.stems, blend, width));
                const double off = 10.0 * std::log10 (0.5 * (power (out.channels[0], 0, 2, 48000) + power (out.channels[1], 0, 2, 48000)) / power (one.channels[0], 0, 2, 48000));
                if (std::abs (off) > std::abs (worst)) worst = off;
            }
        check (std::abs (worst) < 2.0, amount == 1.0f ? "as loud at any Blend and Width, Analog at 100, but for" : "as loud at any Blend and Width, but for", worst, "dB");
    }
    const auto u = unison (one);
    const auto none = mixDown (u.stems, balance (u.stems, 0.0f, 0.45f));
    check (match (one.channels[0], none.channels[0], 0, 2, 48000) > 100.0, "at Blend 0 it's the original");
}

// Overtones 1 to `count` of `hz`, some of a second long.
Channel saw (double hz, int count, double seconds, double level)
{
    Channel x ((size_t) (seconds * 48000.0));
    for (size_t i = 0; i < x.size(); ++i)
        for (int h = 1; h <= count; ++h) x[i] += (float) (level / h * std::sin (2.0 * pi * h * hz * (double) i / 48000.0 + 0.7 * h));
    return x;
}

void circuit()
{
    std::printf ("\nA voice card\n");
    const auto through = [] (const VoiceCard& c, const Channel& x, bool round = false)
    {
        Channel y (x.size());
        VoiceCard::run ({ { &c, &x, &y } }, 48000.0, round);
        return y;
    };
    // Next to the same equations, solved by brute force: 24 small steps for every sample.
    for (const float drive : { 0.05f, 0.5f, 1.5f })
        for (const float cutoff : { 900.0f, 3400.0f })
        {
            VoiceCard c;
            c.presses = { { 0, cutoff } };
            c.drive = drive;
            c.lean = 0.06f;
            c.ampLean = -0.05f;
            const auto x = saw (110.0, 12, 0.5, 0.8);
            std::vector<double> slow (x.begin(), x.end());
            stack::card (slow, [&] (double) { return (double) cutoff; }, { 1.0, drive, 0.06, -0.05 }, 24);
            // That one still has the filter's delay, and direct current.
            const double late = std::round (4.0 / (2.0 * 2.0 * pi * cutoff) * 4.0 * 48000.0) / 4.0, hold = std::exp (-2.0 * pi * 7.0 / 48000.0);
            double held = 0.0, before = slow[0];
            Channel padded (slow.size() + 100, 0.0f), truth (slow.size() - 100);
            for (size_t i = 0; i < slow.size(); ++i) { held = hold * (held + slow[i] - before); before = slow[i]; padded[i + 40] = (float) held; }
            static const Interpolator interpolator;
            interpolator.read (padded.data(), 40.0 + late, 1.0, truth.data(), (int) truth.size());
            const double m = match (truth, through (c, x), 0.05, 0.45, 48000);
            char what[100];
            std::snprintf (what, sizeof what, "driven by %.2f, at %4.0f Hz, next to the equations", drive, cutoff);
            check (m > 38.0, what, m, "dB alike");
        }

    // 24 dB per octave, once it's well past the cutoff.
    VoiceCard soft;
    soft.presses = { { 0, 1000.0f } };
    soft.drive = 0.01f;
    const auto tone = [&] (double hz) { return 10.0 * std::log10 (2.0 * power (through (soft, saw (hz, 1, 0.3, 1.0)), 0.1, 0.25, 48000)); };
    check (std::abs (tone (4000.0) - tone (8000.0) - 24.0) < 1.5, "from 4 to 8 kHz it takes", tone (4000.0) - tone (8000.0), "dB");
    check (std::abs (tone (150.0)) < 0.5, "and nothing in the lows, but for", tone (150.0), "dB");

    // Two oscillators 20 cents apart, on one card and each on a card of its own. What comes out between their
    // eighth overtones wasn't in either of them.
    VoiceCard c;
    c.presses = { { 0, 3400.0f } };
    c.drive = 0.6f;
    const auto a = saw (220.0, 30, 1.6, 0.6), b = saw (220.0 * ratio (20.0), 30, 1.6, 0.6);
    Channel both = a, apart = through (c, a);
    const auto other = through (c, b);
    for (size_t i = 0; i < both.size(); ++i) { both[i] += b[i]; apart[i] += other[i]; }
    const auto growl = [] (const Channel& x)
    {
        const auto line = [&] (double hz)
        {
            double re = 0.0, im = 0.0;
            constexpr int n = 48000;
            for (int i = 0; i < n; ++i)
            {
                const double w = 0.5 - 0.5 * std::cos (2.0 * pi * i / n), angle = 2.0 * pi * hz * i / 48000.0;
                re += w * x[(size_t) (i + 14400)] * std::cos (angle);
                im += w * x[(size_t) (i + 14400)] * std::sin (angle);
            }
            return re * re + im * im;
        };
        const double f = 220.0, g = f * ratio (20.0);
        double middle = 0.0;
        for (int k = 2; k < 7; ++k) middle += line ((8 - k) * f + k * g);
        return 10.0 * std::log10 (middle / (line (8.0 * f) + line (8.0 * g)));
    };
    const double shared = growl (through (c, both)), alone = growl (apart);
    check (shared > -22.0, "two oscillators on one card make new tones between them", shared, "dB");
    check (alone < shared - 25.0, "(each on a card of its own)", alone, "dB");

    // A key goes down: how fast does it open, and does it close again?
    VoiceCard key;
    key.drive = 0.02f;
    key.presses = { { 0, 800.0f, 0.0f, 0.2f }, { 24000, 800.0f, 2.0f, 0.2f } };
    const auto high = through (key, saw (3000.0, 1, 1.6, 1.0));
    const auto level = [&] (double at) { return 10.0 * std::log10 (power (high, at, at + 0.001, 48000)); };
    const double closed = level (0.4), peak = level (0.5022);
    check (level (0.5012) > peak - 3.0 && peak > closed + 20.0, "a key opens it within 1.5 ms, by", peak - closed, "dB at 3 kHz");
    check (level (0.4985) < closed + 1.0, "and not before");
    check (level (1.55) < closed + 1.5, "and it closes again to within", level (1.55) - closed, "dB");

    // A loop goes round: the filter stands where it stood.
    VoiceCard round;
    round.drive = 0.6f;
    round.presses = { { 0, 900.0f, 1.5f, 0.2f }, { 12000, 1200.0f, 1.5f, 0.2f } };
    const auto once = saw (100.0, 40, 0.5, 0.5);
    Channel thrice;
    for (int i = 0; i < 3; ++i) thrice.insert (thrice.end(), once.begin(), once.end());
    VoiceCard straight = round;
    straight.presses.clear();
    for (int i = 0; i < 3; ++i) for (auto p : round.presses) { p.at += i * 24000; straight.presses.push_back (p); }
    const auto looped = through (round, once, true), full = through (straight, thrice);
    const Channel last (full.begin() + 24000, full.begin() + 48000);
    const double same = match (last, looped, 0.0, 0.5, 48000);
    check (same > 40.0, "a loop sounds the same as when it's played on and on", same, "dB alike");

    bool fine = true;
    for (const double rate : { 22050.0, 44100.0, 88200.0, 192000.0 })
    {
        VoiceCard loud;
        loud.presses = { { 0, 20000.0f, 3.0f, 0.1f } };
        loud.drive = 60.0f; // far beyond anything it will get
        Random random (4);
        Channel x (9000), y (9000);
        for (auto& v : x) v = random.between (-1.0f, 1.0f);
        VoiceCard::run ({ { &loud, &x, &y } }, rate, false);
        for (float v : y) fine = fine && std::abs (v) < 4.0f; // (NaN isn't)
    }
    check (fine, "stays in one piece with far too much noise, at any rate");
}

void oscillators()
{
    std::printf ("\nOscillators and keys\n");
    // How much does the same overtone differ between two voices? On a real Minimoog: 2 dB (docs/RESEARCH.md).
    const auto one = stack::single (110.0);
    const auto heard = Listener::listen (one);
    double all = 0.0;
    int count = 0;
    for (std::uint32_t seed = 1; seed < 7; ++seed)
    {
        std::vector<double> levels[2];
        for (std::uint32_t which = 0; which < 2; ++which)
        {
            Voice v;
            v.shift = v.tune = { 0.0f };
            v.seed = seed * 100 + which;
            const auto x = UnisonMaker::voiceOf (one, heard, v, 0.65f);
            for (int h = 2; h < 24; ++h) levels[which].push_back (track (x.channels[0], 110.0 * h, 1.0, 1.06, 48000)[0]);
        }
        for (size_t i = 0; i < levels[0].size(); ++i, ++count) all += std::pow (levels[0][i] - levels[1][i], 2.0);
    }
    const double differ = std::sqrt (all / count);
    check (differ > 1.4 && differ < 2.6, "the same overtone differs between two oscillators by", differ, "dB");

    // The same key once more: the same synth, but not the same sound.
    const auto prepared = UnisonMaker::prepare (std::make_shared<Audio> (one), heard);
    Settings settings;
    const auto first = UnisonMaker::make (*prepared, settings);
    settings.press = 1;
    const auto second = UnisonMaker::make (*prepared, settings), again = UnisonMaker::make (*prepared, settings);
    bool alike = first.voices.size() == second.voices.size(), moved = false;
    for (size_t i = 0; alike && i < first.voices.size(); ++i)
    {
        const auto &a = first.voices[i], &b = second.voices[i];
        alike = a.cents == b.cents && a.tune == b.tune && a.pan == b.pan && a.gain == b.gain && a.card == b.card;
        moved = moved || a.shift != b.shift;
    }
    check (alike && moved, "another press: the same oscillators, that are somewhere else in their waves");
    check (second.middle.channels == again.middle.channels, "and that press is the same every time you open the project");
    const auto a = sum (mixDown (first, balance (first, 0.75f, 0.45f))), b = sum (mixDown (second, balance (second, 0.75f, 0.45f)));
    check (match (a, b, 0.0, 1.8, 48000) < 6.0, "you get another sound", match (a, b, 0.0, 1.8, 48000), "dB alike");
    const double louder = 10.0 * std::log10 (power (b, 0, 2, 48000) / power (a, 0, 2, 48000));
    check (std::abs (louder) < 1.0, "that's as loud, but for", louder, "dB");

    // Never more than three on a card, and a sharp and a flat one on every card that's full.
    bool good = true;
    for (int voices = 3; voices <= 16; ++voices)
    {
        const auto line = Caster::cast (heard, { voices, 18.0f, 0.65f, 0 }, 48000);
        std::vector<int> on ((size_t) Caster::cards (voices), 0);
        on[0] = 1; // the original
        for (auto& v : line) { good = good && v.card >= 0 && v.card < (int) on.size(); if (good) ++on[(size_t) v.card]; }
        for (int n : on) good = good && n >= 1 && n <= 3;
    }
    check (good, "with 3 to 16 voices there are never more than three on a card");
}

void loops()
{
    std::printf ("\nLoops\n");
    // A pad that goes round: its overtones fit exactly in the loop.
    Audio pad = synth::empty (2.0);
    for (const double hz : { 110.0, 165.0, 220.0, 277.5 })
        for (int h = 1; h < 20; ++h)
            for (size_t i = 0; i < pad.channels[0].size(); ++i) pad.channels[0][i] += (float) (0.1 / h * std::sin (2.0 * pi * hz * h * (double) i / 48000.0 + h * hz));
    const auto u = unison (pad);
    check (u.heard.loops, "hears that a pad goes round");
    const auto& x = u.out.channels[0];
    double usual = 0.0;
    for (size_t i = 20000; i < 60000; ++i) usual = std::max (usual, (double) std::abs (x[i] - x[i - 1]));
    check (std::abs (x.front() - x.back()) < usual, "goes round without a click", std::abs (x.front() - x.back()) / usual * 100.0, "% of the biggest normal step");

    // Drums under an arpeggio: hits stay hits.
    const auto notes = arpeggio (4.0, 0.25);
    auto beat = synth::play (notes, 4.0);
    Audio drums = synth::empty (4.0);
    Random random (3);
    for (int i = 0; i < 8; ++i) { synth::addKick (drums.channels[0], 48000, i * 0.5); if (i % 2 == 1) synth::addSnare (drums.channels[0], 48000, i * 0.5, random); }
    for (size_t i = 0; i < beat.channels[0].size(); ++i) beat.channels[0][i] += drums.channels[0][i];
    const auto b = unison (beat);
    const auto rest = UnisonMaker::playedIn (beat, b.heard.splitHz).notes;
    Channel hits = beat.channels[0];
    for (size_t i = 0; i < hits.size(); ++i) hits[i] -= rest.channels[0][i];
    double kept = 0.0;
    for (int i = 1; i < 8; i += 2)
        kept += 10.0 * std::log10 (power (hits, i * 0.5, i * 0.5 + 0.03, 48000) / power (drums.channels[0], i * 0.5, i * 0.5 + 0.03, 48000)) / 4.0;
    check (kept > -3.0, "snares keep their place in the middle", kept, "dB of them");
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
    std::printf ("\nOdd files\n");
    const auto fine = [] (const Audio& a, const char* what)
    {
        const auto u = unison (a);
        bool good = true;
        float top = 0.0f, was = 0.0f;
        for (auto& c : a.channels) for (float s : c) was = std::max (was, std::abs (s));
        for (auto& c : u.out.channels) for (float s : c) { good = good && std::isfinite (s); top = std::max (top, std::abs (s)); }
        check (good && top <= was * 3.0f && (u.out.length() == a.length() || ! u.stems.usable()), what);
    };
    fine (synth::empty (1.0), "silence");
    fine (synth::empty (0.0), "nothing at all");
    fine (synth::play ({ { 440.0, 0.0, 0.004 } }, 0.01), "ten milliseconds");
    Audio click = synth::empty (0.5);
    click.channels[0][9000] = 1.0f;
    fine (click, "a click");
    Audio dc = synth::empty (0.5);
    for (auto& x : dc.channels[0]) x = 0.5f;
    fine (dc, "a constant");
    for (const double rate : { 22050.0, 44100.0, 96000.0, 192000.0 })
    {
        auto a = synth::play ({ { 220.0, 0.1, 0.5 } }, 0.8, rate);
        a.channels.push_back (a.channels[0]);
        for (size_t i = 0; i < a.channels[1].size(); ++i) a.channels[1][i] *= -0.5f; // stereo, and partly inside out
        char what[60];
        std::snprintf (what, sizeof what, "stereo at %.0f Hz", rate);
        fine (a, what);
    }
    std::atomic<int> asked { 0 };
    const auto a = std::make_shared<Audio> (synth::play ({ { 220.0 } }, 1.0));
    check (! UnisonMaker::make (*UnisonMaker::prepare (a, Listener::listen (*a)), {}, [&] { return ++asked > 2; }).usable(), "stops when it's told to");
    fine (synth::example(), "the example sound");
    for (int voices = 3; voices <= 16; voices += 13)
        check (unison (*a, 0, voices).stems.voices.size() == (size_t) voices - 1, "voices", voices, "in total");
}
} // namespace

int main (int argc, char** argv)
{
    // Every group can be run by itself: EngineTest timing
    const std::pair<const char*, void (*)()> groups[] { { "voices", voices }, { "timing", timing }, { "whole", whole }, { "lows", lowEnd }, { "casting", casting }, { "analog", analog }, { "circuit", circuit }, { "oscillators", oscillators }, { "loops", loops }, { "listening", listening }, { "oddities", oddities } };
    for (auto& [name, run] : groups)
        if (argc < 2 || std::strcmp (argv[1], name) == 0) run();
    std::printf (failures == 0 ? "\nAll engine checks passed\n" : "\n%d checks FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
