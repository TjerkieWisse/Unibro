#include "VoiceCard.h"
#include "Dsp.h"
#include "Parallel.h"

#include <array>

#if ! defined (__GNUC__) && (defined (_M_X64) || defined (_M_AMD64))
 #include <emmintrin.h>
#endif

namespace uni
{
namespace
{
// Four numbers that are worked on at once, so that four lanes take as long as one.
struct Four
{
   #if defined (__GNUC__)
    typedef float Raw __attribute__ ((vector_size (16)));
    Raw v;
    static Four all (float x) { return { Raw { x, x, x, x } }; }
    static Four load (const float* x) { return { Raw { x[0], x[1], x[2], x[3] } }; }
    void store (float* x) const { for (int i = 0; i < 4; ++i) x[i] = v[i]; }
    friend Four operator+ (Four a, Four b) { return { a.v + b.v }; }
    friend Four operator- (Four a, Four b) { return { a.v - b.v }; }
    friend Four operator* (Four a, Four b) { return { a.v * b.v }; }
    friend Four operator/ (Four a, Four b) { return { a.v / b.v }; }
   #elif defined (_M_X64) || defined (_M_AMD64)
    __m128 v;
    static Four all (float x) { return { _mm_set1_ps (x) }; }
    static Four load (const float* x) { return { _mm_loadu_ps (x) }; }
    void store (float* x) const { _mm_storeu_ps (x, v); }
    friend Four operator+ (Four a, Four b) { return { _mm_add_ps (a.v, b.v) }; }
    friend Four operator- (Four a, Four b) { return { _mm_sub_ps (a.v, b.v) }; }
    friend Four operator* (Four a, Four b) { return { _mm_mul_ps (a.v, b.v) }; }
    friend Four operator/ (Four a, Four b) { return { _mm_div_ps (a.v, b.v) }; }
   #else
    float v[4];
    static Four all (float x) { return { { x, x, x, x } }; }
    static Four load (const float* x) { return { { x[0], x[1], x[2], x[3] } }; }
    void store (float* x) const { for (int i = 0; i < 4; ++i) x[i] = v[i]; }
    template <typename Do> static Four each (Do d) { return { { d (0), d (1), d (2), d (3) } }; }
    friend Four operator+ (Four a, Four b) { return each ([&] (int i) { return a.v[i] + b.v[i]; }); }
    friend Four operator- (Four a, Four b) { return each ([&] (int i) { return a.v[i] - b.v[i]; }); }
    friend Four operator* (Four a, Four b) { return each ([&] (int i) { return a.v[i] * b.v[i]; }); }
    friend Four operator/ (Four a, Four b) { return each ([&] (int i) { return a.v[i] / b.v[i]; }); }
   #endif
};

// tanh (y) is y * top / bottom, to within a thousandth for anything this circuit sees.
struct Slope
{
    explicit Slope (Four y)
    {
        const Four u = y * y;
        top = Four::all (10395.0f) + u * (Four::all (1260.0f) + u * Four::all (21.0f));
        bottom = Four::all (10395.0f) + u * (Four::all (4725.0f) + u * (Four::all (210.0f) + u));
    }
    Four top, bottom;
};
Four bent (Four y) { const Slope s (y); return y * s.top / s.bottom; }

// Between the sound's own rate and four times that: a windowed sinc, half as long on each side as `reach`.
struct Resampler
{
    static constexpr int reach = 16;
    explicit Resampler (int factor) : times (factor), weights ((size_t) (2 * reach * factor + 1))
    {
        const auto bessel = [] (double x) { double sum = 1.0, term = 1.0; for (int k = 1; k < 30; ++k) { term *= (x / (2.0 * k)) * (x / (2.0 * k)); sum += term; } return sum; };
        const int middle = reach * times;
        for (int i = 0; i <= 2 * middle; ++i)
        {
            const double d = (double) (i - middle) / times, u = d / reach;
            weights[(size_t) i] = (float) ((i == middle ? 1.0 : std::sin (pi * d) / (pi * d)) * bessel (8.0 * std::sqrt (std::max (0.0, 1.0 - u * u))) / bessel (8.0));
        }
    }
    // The value `part` steps after x[0].
    Four up (const Four* x, int part) const
    {
        if (times == 1) return x[0];
        Four sum = Four::all (0.0f);
        for (int t = -reach + 1; t <= reach; ++t) sum = sum + x[t] * Four::all (weights[(size_t) (t * times - part + reach * times)]);
        return sum;
    }
    // x[0] without anything the lower rate can't hold.
    Four down (const Four* x) const
    {
        if (times == 1) return x[0];
        Four sum = Four::all (0.0f);
        const int middle = reach * times;
        for (int t = -middle; t <= middle; ++t) sum = sum + x[t] * Four::all (weights[(size_t) (t + middle)]);
        return sum * Four::all (1.0f / (float) times);
    }
    int times;
    std::vector<float> weights;
};

// Where a card's filter stands from moment to moment. Like the real thing, it doesn't start over when a new
// key comes before it has closed: it goes on from where it is.
struct Contour
{
    Contour (const VoiceCard& c, double soundRate, double steps) : card (c), samples (soundRate), rate (steps), rise (1.0f - (float) std::exp (-1.0 / (0.0006 * steps))),
                                                 cutoff (std::log2 (c.presses.front().cutoff)) {}
    // In octaves (Hz). `at` is in samples of the sound.
    float next (double at)
    {
        while (upcoming < card.presses.size() && at >= card.presses[upcoming].at)
        {
            now = &card.presses[upcoming++];
            opening = now->opening > 0.0f;
            fall = (float) std::exp (-1.0 / (now->pace * rate));
        }
        if (now == nullptr) return cutoff;
        cutoff += (std::log2 (now->cutoff) - cutoff) * rise;
        if (opening) { level += (1.25f - level) * rise; opening = level < 1.0f; }
        else level *= fall;
        return cutoff + now->opening * level;
    }
    void rewind() { upcoming = 0; }
    // As it stands at that moment, without going there step by step.
    void skipTo (int at)
    {
        for (; upcoming < card.presses.size() && card.presses[upcoming].at < at; ++upcoming) now = &card.presses[upcoming];
        if (now == nullptr) return;
        cutoff = std::log2 (now->cutoff);
        fall = (float) std::exp (-1.0 / (now->pace * rate));
        level = now->opening > 0.0f ? (float) std::exp (-(double) (at - now->at) / (now->pace * samples)) : 0.0f;
    }

    const VoiceCard& card;
    const double samples, rate;
    const float rise;
    float cutoff, level = 0.0f, fall = 1.0f;
    bool opening = false;
    size_t upcoming = 0;
    const VoiceCard::Press* now = nullptr;
};

bool runFour (const VoiceCard::Lane* lanes, int count, double rate, bool loops, const std::function<bool()>& cancelled)
{
    const int length = (int) lanes[0].in->size();
    const int times = rate > 130000.0 ? 1 : rate > 64000.0 ? 2 : 4;
    const double fast = rate * times;
    const Resampler resampler (times);
    constexpr int reach = Resampler::reach, block = 64, stretch = 16; // the contour moves every `stretch` fast samples
    const auto lane = [&] (int l) -> const VoiceCard::Lane& { return lanes[std::min (l, count - 1)]; };
    const auto gather = [&] (auto value) { float x[4]; for (int l = 0; l < 4; ++l) x[l] = value (*lane (l).card); return Four::load (x); };

    const Four one = Four::all (1.0f), two = Four::all (2.0f);
    const Four feedback = gather ([] (auto& c) { return c.feedback; }), in = gather ([] (auto& c) { return c.drive * (1.0f + c.feedback); });
    const Four lean = gather ([] (auto& c) { return c.lean; });
    constexpr float push = 0.7f; // the amplifier isn't driven as hard as the filter
    const Four ampLean = gather ([] (auto& c) { return c.ampLean; }), amp = Four::all (push), ampRest = bent (ampLean);
    const Four out = gather ([] (auto& c) { const float t = std::tanh (c.ampLean); return 1.0f / (c.drive * push * (1.0f - t * t)); });

    std::vector<Contour> contours;
    // A filter is always a little late. That's taken off again, or it would no longer add up with the original.
    double late = 0.0;
    for (int l = 0; l < 4; ++l)
    {
        const auto& card = *lane (l).card;
        contours.emplace_back (card, rate, fast / stretch);
        const VoiceCard::Press* longest = &card.presses[0];
        for (size_t i = 0; i < card.presses.size(); ++i)
        {
            const auto lasts = [&] (const VoiceCard::Press* p) { return (p == &card.presses.back() ? length : (p + 1)->at) - p->at; };
            if (lasts (&card.presses[i]) > lasts (longest)) longest = &card.presses[i];
        }
        late += 0.25 * 4.0 / ((1.0 + card.feedback) * 2.0 * pi * longest->cutoff);
    }
    const int early = (int) std::lround (late * fast), whole = early / times, part = early % times;

    // A loop's filter has to stand where it stood when it comes round, so it first runs the last bit of it.
    const int before = loops ? std::min (length, (int) (rate * 0.6)) : 0;
    if (loops) for (auto& c : contours) c.skipTo (length - before);
    const auto read = [&] (int at)
    {
        if (loops) at = (at % length + length) % length;
        else if (at < 0 || at >= length) return Four::all (0.0f);
        float x[4];
        for (int l = 0; l < 4; ++l) x[l] = (*lane (l).in)[(size_t) at];
        return Four::load (x);
    };

    // At rest, with nothing going in. (The tiny extra keeps silence from getting slow.)
    const Four rest = lean / (one + feedback) + Four::all (1.0e-15f), restOut = (bent (amp * rest + ampLean) - ampRest) * out;
    Four s1 = rest, s2 = rest, s3 = rest, s4 = rest, y1 = rest, y2 = rest, y3 = rest, y4 = rest, u = Four::all (0.0f) - feedback * rest;
    Four g = Four::all (0.0f), step = g, x1 = restOut, held = g;
    const Four hold = Four::all ((float) std::exp (-2.0 * pi * 7.0 / rate)); // no direct current gets out
    std::vector<Four> slow ((size_t) (block + 2 * reach), Four::all (0.0f)), quick ((size_t) ((block + 2 * reach) * times), restOut);
    int untilNext = 0, lap = -1;
    bool started = false;
    const int first = -before - reach, last = length + whole + reach + 1;
    for (int base = first, blocks = 0; base < last; base += block, ++blocks)
    {
        if (cancelled && blocks % 256 == 255 && cancelled()) return false;
        for (int i = 0; i < block + 2 * reach; ++i) slow[(size_t) i] = read (base - reach + i);
        // `quick` keeps the end of what came before, because reading it out needs both sides.
        std::copy (quick.end() - 2 * reach * times, quick.end(), quick.begin());
        Four* to = &quick[(size_t) (2 * reach * times)];
        for (int i = 0; i < block * times; ++i)
        {
            if (--untilNext <= 0)
            {
                int at = base + i / times;
                if (loops)
                {
                    const int round = at < 0 ? -1 : at / length;
                    if (round > lap) for (auto& c : contours) c.rewind();
                    lap = std::max (lap, round);
                    at -= round * length;
                }
                float next[4], now[4], change[4];
                g.store (now);
                for (int l = 0; l < 4; ++l)
                {
                    next[l] = (float) std::tan (pi * std::min (0.2, std::exp2 ((double) contours[(size_t) l].next (at)) / fast));
                    change[l] = started ? (next[l] - now[l]) / (float) stretch : 0.0f;
                }
                if (! started) g = Four::load (next);
                started = true;
                step = Four::load (change);
                untilNext = stretch;
            }
            g = g + step;
            const Four x = resampler.up (&slow[(size_t) (reach + i / times)], i % times) * in;
            // Trapezoids, solved for the end of the step: first as if every pair bends as much as it just did,
            // then once more with how much it turned out to bend.
            for (int pass = 0; pass < 2; ++pass)
            {
                const Slope t0 (u + lean), t1 (y1), t2 (y2), t3 (y3), t4 (y4);
                const Four q1 = one / (t1.bottom + g * t1.top), q2 = one / (t2.bottom + g * t2.top), q3 = one / (t3.bottom + g * t3.top), q4 = one / (t4.bottom + g * t4.top);
                // Every stage is a * u + b (and still has to be multiplied by its `bottom`).
                const Four a0 = g * t0.top / t0.bottom;
                const Four a1 = a0 * q1, b1 = (s1 + a0 * lean) * q1;
                const Four a2 = g * t1.top * a1 * q2, b2 = (s2 + g * t1.top * b1) * q2;
                const Four a3 = g * t2.top * a2 * q3, b3 = (s3 + g * t2.top * b2) * q3;
                const Four a4 = g * t3.top * a3 * q4 * t4.bottom, b4 = (s4 + g * t3.top * b3) * q4 * t4.bottom;
                u = (x - feedback * b4) / (one + feedback * a4);
                y1 = (a1 * u + b1) * t1.bottom;
                y2 = (a2 * u + b2) * t2.bottom;
                y3 = (a3 * u + b3) * t3.bottom;
                y4 = a4 * u + b4;
            }
            s1 = two * y1 - s1;
            s2 = two * y2 - s2;
            s3 = two * y3 - s3;
            s4 = two * y4 - s4;
            to[i] = (bent (amp * y4 + ampLean) - ampRest) * out;
        }
        for (int i = 0; i < block; ++i)
        {
            const int at = base - reach + i - whole;
            const Four x = resampler.down (&quick[(size_t) ((reach + i) * times + part)]);
            held = hold * (held + x - x1);
            x1 = x;
            if (at < 0 || at >= length) continue;
            float y[4];
            held.store (y);
            for (int l = 0; l < count; ++l) (*lanes[l].out)[(size_t) at] = y[l];
        }
    }
    return true;
}
} // namespace

VoiceCard VoiceCard::fromTheBox (std::uint32_t seed, float analog, const Heard& heard, int press)
{
    VoiceCard card;
    Random random (seed ^ 0x5bd1e995u);
    const float offset = analog * random.between (-0.24f, 0.24f), opening = analog * random.between (1.3f, 1.9f), pace = random.between (0.14f, 0.36f);
    card.feedback = 1.0f + 0.15f * analog * random.between (-1.0f, 1.0f);
    card.lean = 0.12f * analog * random.between (-1.0f, 1.0f);
    card.ampLean = 0.12f * analog * random.between (-1.0f, 1.0f);
    // A sound that just goes round has no beginning, so nothing opens there.
    const bool opens = ! heard.loops || heard.segments.size() > 1;
    for (size_t i = 0; i < heard.segments.size(); ++i)
    {
        const auto& s = heard.segments[i];
        // Closed it's at 3.4 kHz for an A2 at the usual setting, and at 1.4 kHz at the full one. It follows the
        // keys by a third, one of a Minimoog's settings. No two presses are exactly the same.
        Random here (seed + 7919u * (std::uint32_t) (i + 1) + 104729u * (std::uint32_t) press);
        const double octaves = 14.7 - (5.2 - analog) * analog + std::log2 (s.pitch() / 110.0) / 3.0 + offset;
        card.presses.push_back ({ i == 0 ? 0 : s.start, (float) std::exp2 (octaves + 0.03 * analog * here.between (-1.0f, 1.0f)),
                                  opens && s.attack ? opening * here.between (0.94f, 1.06f) : 0.0f, pace * here.between (0.92f, 1.08f) });
    }
    return card;
}

bool VoiceCard::run (const std::vector<Lane>& lanes, double rate, bool loops, const std::function<bool()>& cancelled)
{
    std::array<bool, 64> done {};
    const int fours = std::min ((int) done.size(), ((int) lanes.size() + 3) / 4);
    forEach (fours, [&] (int i)
    {
        done[(size_t) i] = runFour (&lanes[(size_t) i * 4], std::min (4, (int) lanes.size() - i * 4), rate, loops, cancelled);
    });
    for (int i = 0; i < fours; ++i) if (! done[(size_t) i]) return false;
    return true;
}
} // namespace uni
