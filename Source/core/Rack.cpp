#include "Rack.h"

#include <cstring>

namespace uni
{
namespace
{
constexpr float nominal = 0.32f; // how loud a loud oscillator is, inside

float bend (float y)
{
    const float u = y * y;
    return y * (10395.0f + u * (1260.0f + u * 21.0f)) / (10395.0f + u * (4725.0f + u * (210.0f + u)));
}

// tan (x) up to 1, to within a millionth
inline float tangent (float x)
{
    const float u = x * x;
    return x * (945.0f - u * (105.0f - u)) / (945.0f - u * (420.0f - 15.0f * u));
}

inline float corner (float x) // what's left of a step x samples from it, when it's drawn with a smooth curve four samples wide
{
    const float a = std::abs (x);
    const float inner = 0.5f - a * (2.0f / 3.0f) + a * a * a * (1.0f / 3.0f) - a * a * a * a * 0.125f, u = a < 2.0f ? 2.0f - a : 0.0f;
    const float left = a < 1.0f ? inner : u * u * u * u * (1.0f / 24.0f);
    return x >= 0.0f ? left : -left;
}

// The oscillator's capacitor fills up in a straight line, but loses some of its charge on the way, and more
// when a wave takes longer: 1 - exp (-c p), as good as exactly for what c can be. And it can't jump back in no
// time: that corner is rounded off, so next to nothing folds back.
inline float ramp (float p, float perStep, float c)
{
    const float up = p * perStep, down = perStep - up;
    return 2.0f * (p + p * (1.0f - p) * (0.5f * c + c * c * (1.0f / 12.0f) * (1.0f - 2.0f * p))) - 1.0f + 2.0f * (corner (up) - corner (down));
}
} // namespace

void Rack::Envelope::next (float attack, float decay, float sustain, float releaseShare)
{
    // Capacitors: they never go in a straight line. An attack aims higher than it gets.
    if (stage == Stage::attack)
    {
        value += (1.3f - value) * attack;
        if (value >= 1.0f) { value = 1.0f; stage = Stage::decay; }
    }
    else if (stage == Stage::decay) value += (sustain - value) * decay;
    else if (stage == Stage::release)
    {
        value -= value * releaseShare;
        if (value < 2.0e-5f) { value = 0.0f; stage = Stage::rest; }
    }
}

Rack::Deck::Deck (std::uint32_t number) : take (number)
{
    for (size_t s = 0; s < slots; ++s)
        for (size_t i = 0; i < cards; ++i)
        {
            const auto seed = take * 7919u + (std::uint32_t) (s * cards + i) * 104729u + 17u;
            parts[s][i] = Parts::draw (seed);
            pitch[s][i].restart (seed ^ 0x51ed27u);
            warmth[s][i].restart (seed ^ 0x2f3a91u);
        }
    Random r (take * 31u + 5u);
    for (auto& o : order) o = r.unit();
    supply.restart (take + 99u);
}

void Rack::setDeck (std::shared_ptr<const Deck> d)
{
    deck = std::move (d);
    for (size_t s = 0; s < slots; ++s)
    {
        slot_[s].parts = deck->parts[s];
        slot_[s].pitch = deck->pitch[s];
        slot_[s].warmth = deck->warmth[s];
    }
    supply = deck->supply;
    for (int i = 0; i < cards; ++i) places[(size_t) i] = i < patch.voices ? placeOf (i, patch.voices) : 0;
}

int Rack::placeOf (int card, int voices) const
{
    const auto& order = deck->order;
    int place = 0;
    for (int i = 0; i < voices; ++i) if (i != card && (order[(size_t) i] < order[(size_t) card] || (order[(size_t) i] == order[(size_t) card] && i < card))) ++place;
    return place;
}

void Rack::prepare (double newRate)
{
    rate = newRate;
    times = rate < 60000.0 ? 4 : rate < 120000.0 ? 2 : 1;
    fast = rate * times;
    // A windowed sinc that leaves out what doesn't fit our rate.
    const int middle = times > 1 ? 16 * times : 0;
    weights.assign ((size_t) (2 * middle + 1), 1.0f);
    if (times > 1)
    {
        const auto bessel = [] (double x) { double sum = 1.0, term = 1.0; for (int k = 1; k < 30; ++k) { term *= (x / (2.0 * k)) * (x / (2.0 * k)); sum += term; } return sum; };
        double sum = 0.0;
        for (int i = 0; i <= 2 * middle; ++i)
        {
            const double d = (i - middle) * 0.94 / times, u = (double) (i - middle) / middle;
            const double w = (i == middle ? 1.0 : std::sin (pi * d) / (pi * d)) * bessel (7.5 * std::sqrt (std::max (0.0, 1.0 - u * u)));
            weights[(size_t) i] = (float) w;
            sum += w;
        }
        for (auto& w : weights) w /= (float) sum;
    }
    for (auto& p : past) p.assign (2 * weights.size(), 0.0f);
    for (auto& s : slot_) { s.busy = false; for (auto& c : s.card) c = {}; }
    presses = 0;
    silence = 1 << 28;
    setDeck (deck); // (so it's the same every time)
    settle();
}

// As if it was just switched on.
void Rack::settle()
{
    for (auto& p : past) std::fill (p.begin(), p.end(), 0.0f);
    pastAt = readyAt = readyCount = 0;
    sag = load = 0.0f;
    dc[0] = dc[1] = low[0] = low[1] = 0.0;
    driftClock = 0.0;
    fresh = true;
}

void Rack::setPatch (const Patch& p, bool atOnce)
{
    patch = p;
    patch.voices = std::clamp (p.voices, 1, cards);
    for (int i = 0; i < cards; ++i) places[(size_t) i] = i < patch.voices ? placeOf (i, patch.voices) : 0;
    goal = { p.detune, p.width, p.age, std::log2 (std::clamp (p.cutoff, 20.0f, 22000.0f)), p.resonance, p.drive };
    if (atOnce) fresh = true;
}

void Rack::setStack (bool on, bool atOnce)
{
    stacked = on;
    if (atOnce) fresh = true;
}

void Rack::begin (int number, const Press& press)
{
    auto& s = slot_[(size_t) number];
    const bool idle = ! s.busy || s.source != press.source;
    s.fixed = press.seed != 0;
    if (s.fixed)
    {
        bool alone = true;
        for (auto& other : slot_) alone = alone && (&other == &s || ! other.busy);
        if (alone) { settle(); supply = deck->supply; }
        s.pitch = deck->pitch[(size_t) number];
        s.warmth = deck->warmth[(size_t) number];
        s.random = Random (press.seed);
    }
    else s.random = Random ((++presses + deck->take * 977u) * 2654435761u + (std::uint32_t) number);
    s.source = press.source;
    s.speed = press.speed;
    s.velocity = press.velocity;
    s.riff = press.source->own() && press.hz <= 0.0f;
    s.busy = s.held = true;
    s.releaseTime = press.source->own() ? 0.16f : 0.12f;
    s.sincePress = 0;
    silence = 0;
    if (idle || s.fixed)
    {
        for (auto& f : s.filter) std::memset ((void*) &f, 0, sizeof (f));
        for (auto& l : s.lastLoud) l.fill (0.0f);
        for (auto& c : s.card) { const Card old = c; c = {}; c.presence = old.presence; c.place = old.place; c.pan = old.pan; }
    }
    s.at = press.from;
    for (auto& c : s.card) { c.wait = -1; if (idle || s.fixed) c.head = s.at * s.source->times; }
    s.gate = -1;
    if (press.hz > 0.0f) { s.hz = press.hz; strike (s, -1); return; }
    const auto& gates = s.source->gates;
    for (int g = 0; g < (int) gates.size(); ++g) if (gates[(size_t) g].start <= s.at) s.gate = g;
    if (s.gate >= 0) strike (s, s.gate);
}

void Rack::release (int number, double seconds)
{
    auto& s = slot_[(size_t) number];
    s.held = false;
    if (seconds > 0.0) s.releaseTime = (float) seconds;
    for (auto& c : s.card)
    {
        c.wait = -1;
        if (c.amp.stage != Stage::rest) c.amp.stage = Stage::release;
        if (c.open.stage != Stage::rest) c.open.stage = Stage::release;
    }
}

// A key goes down (or the recording has one going down): the cards' gates open.
void Rack::strike (Slot& s, int gate)
{
    s.gate = gate;
    if (gate >= 0) s.hz = (float) (s.source->gates[(size_t) gate].hz * s.speed);
    bool silent = true;
    for (auto& c : s.card) silent = silent && c.amp.value < 1.0e-3f;

    // The oscillators have been running all along, so nobody knows where in their wave they are now. (When they
    // still sound they really do just run on.) Only when their lowest tones would all but cancel out do we
    // say they've been running a bit longer than that: that note would be hollow for as long as it lasts.
    const int voices = stacked || ! s.source->own() ? patch.voices : 1;
    std::array<double, cards> phase {};
    for (int look = 0; look < 8; ++look)
    {
        double x = 0.0, y = 0.0;
        for (int i = 0; i < cards; ++i)
        {
            phase[(size_t) i] = s.random.unit();
            if (i < voices) { x += std::cos (2.0 * pi * phase[(size_t) i]); y += std::sin (2.0 * pi * phase[(size_t) i]); }
        }
        if (x * x + y * y >= 0.9 * voices) break;
    }
    const double wave = s.source->own() ? 0.0 : s.source->tuned ? std::min (0.018, 1.0 / s.source->gates[(size_t) std::max (0, gate)].hz) : 0.0015;
    // The processor looks after the cards one by one, and a key can go down anywhere in its round: every
    // card's gate opens a bit later than the key, 0.1 to 1.5 ms.
    const double round = 1.4, start = round * s.random.unit(), exact = std::min (1.0, 2.0 * goal.age);
    for (int i = 0; i < cards; ++i)
    {
        auto& c = s.card[(size_t) i];
        c.shift = phase[(size_t) i] * wave * s.source->rate;
        if (s.source->own() && silent) { c.phase = phase[(size_t) i]; c.under = 0.5 * (phase[(size_t) i] + (double) (s.random.next() & 1u)); }
        const double ms = 0.1 + std::fmod (start + i * round / cards, round);
        const double ticks = ms * 0.001 * fast / tick, least = std::ceil (0.0001 * fast / tick);
        c.wait = (int) (exact * std::max (least, std::floor (ticks)));
    }
}

// What the cards' own oscillators do in the next `tick` samples. `step`: waves per sample.
void Rack::oscillate (Slot& s, const double* step, float* out) const
{
    // A sawtooth, and an octave below it a square: a ramp minus the same ramp half a wave later.
    float saw[cards], under[cards], later[cards], d[cards], perStep[cards], bow[cards];
    for (int i = 0; i < cards; ++i)
    {
        const auto& c = s.card[(size_t) i];
        const auto& p = s.parts[(size_t) i];
        const double width = 0.5 + 2.0 * now.age * (p.pulse - 0.5), up = c.under + width;
        saw[i] = (float) c.phase;
        under[i] = (float) c.under;
        later[i] = (float) (up >= 1.0 ? up - 1.0 : up);
        d[i] = (float) std::max (1.0e-9, step[i]);
        perStep[i] = 1.0f / d[i];
        bow[i] = std::min (1.2f, 2.0f * now.age * p.leak / std::max (10.0f, s.hz));
    }
    for (int n = 0; n < tick; ++n)
    {
        const float gone = (float) n;
        for (int i = 0; i < cards; ++i)
        {
            float a = saw[i] + gone * d[i], b = under[i] + 0.5f * gone * d[i], c = later[i] + 0.5f * gone * d[i];
            a = a >= 1.0f ? a - 1.0f : a;
            b = b >= 1.0f ? b - 1.0f : b;
            c = c >= 1.0f ? c - 1.0f : c;
            out[n * cards + i] = nominal * (1.45f * ramp (a, perStep[i], bow[i]) + 0.5f * (ramp (b, 2.0f * perStep[i], 2.0f * bow[i]) - ramp (c, 2.0f * perStep[i], 2.0f * bow[i])));
        }
    }
    for (int i = 0; i < cards; ++i)
    {
        auto& c = s.card[(size_t) i];
        c.phase += tick * step[i];
        c.phase -= std::floor (c.phase);
        c.under += 0.5 * tick * step[i];
        c.under -= std::floor (c.under);
    }
}

// What one card reads from the recording in the next `tick` samples. `step`: how fast it reads.
void Rack::read (const Slot& s, const Card& c, int lane, int side, float* out, double step) const
{
    const auto& source = *s.source;
    const auto& fine = source.fine[(size_t) side];
    const double end = (double) source.length * source.times;
    const float scale = nominal / source.level;
    const auto value = [&] (double at) -> float
    {
        if (at >= end) { if (! source.loops) return 0.0f; at -= end; }
        if (at < 0.0) { if (! source.loops) return 0.0f; at += end; }
        const auto whole = (size_t) at;
        const float t = (float) (at - (double) whole);
        const float* x = &fine[whole + Source::spare - 1];
        const float a = 0.5f * (x[2] - x[0]), b = x[0] - 2.5f * x[1] + 2.0f * x[2] - 0.5f * x[3], d = 0.5f * (x[3] - x[0]) + 1.5f * (x[1] - x[2]);
        return x[1] + t * (a + t * (b + t * d));
    };
    if (c.cross >= 1.0f)
        for (int n = 0; n < tick; ++n) out[n * cards + lane] = scale * value (c.head + n * step);
    else
        for (int n = 0; n < tick; ++n)
        {
            const float b = std::min (1.0f, c.cross + (float) n * c.crossStep), a = 1.0f - b;
            out[n * cards + lane] = scale * (a * value (c.tail + n * step) + b * value (c.head + n * step)) / std::sqrt (a * a + b * b + 2.0f * a * b * c.alike);
        }
}

// What hardly changes is worked out less often: every card's times, gain and pan.
void Rack::tune (Slot& s)
{
    const double seconds = tick / fast;
    const float far = 2.0f * now.age, wide = now.width, own = s.source->own() ? 1.0f : 0.0f;
    const auto share = [&] (double time) { return (float) (1.0 - std::exp (-seconds / time)); };
    for (int i = 0; i < cards; ++i)
    {
        auto& c = s.card[(size_t) i];
        const auto& p = s.parts[(size_t) i];
        const float a = 1.0f + far * p.attack, d = 1.0f + far * p.decay, r = 1.0f + far * p.release;
        c.attack = share (0.0011 * a);
        c.decay = share (0.55 * d);
        c.fall = share (s.releaseTime * 0.22 * r);
        c.openAttack = share (0.0007 * a);
        c.openDecay = share (0.28 * d);
        c.openFall = share (s.releaseTime * 0.6 * r);
        // (Its own decay is a bit faster or slower as well: that's what fadeAt() is for.)
        c.trim = std::exp2 (far * p.gain / 6.02f - (own > 0.0f ? 0.0f : s.source->fadeAt (s.at) * far * p.decay));
        const float turn = (float) (0.25 * pi) * (1.0f + std::clamp (wide * c.pan + far * p.pan * std::min (1.0f, 3.0f * wide), -1.0f, 1.0f));
        c.toLeft = 1.41421356f * std::cos (turn);
        c.toRight = 1.41421356f * std::sin (turn);
    }
}

// The next `tick` samples of one key, on all its cards at once.
void Rack::play (Slot& s, float* left, float* right)
{
    const auto& source = *s.source;
    const bool own = source.own();
    const double seconds = tick / fast;
    const float far = 2.0f * now.age;
    // Where are we in the recording, or in the riff?
    if (! own || s.riff)
    {
        const auto& gates = source.gates;
        if (s.gate + 1 < (int) gates.size() && s.at >= gates[(size_t) s.gate + 1].start) strike (s, s.gate + 1);
        if (own && s.gate >= 0 && s.at >= gates[(size_t) s.gate].end)
            for (auto& c : s.card) { if (c.amp.stage == Stage::attack || c.amp.stage == Stage::decay) c.amp.stage = Stage::release; if (c.open.stage != Stage::rest) c.open.stage = Stage::release; }
    }
    const int voices = own && ! stacked ? 1 : patch.voices;
    const float high = std::log2 (s.hz / 130.8f), track = 0.4f * std::log2 (s.hz / 110.0f);
    const float push = 0.35f * std::exp2 (2.6f * now.drive), reach = own ? 2.2f : 1.4f;
    // Where each card stands. When there are more or fewer, they glide to their new places.
    const float glide = (float) (seconds / 0.025);
    const auto& stands = own && ! stacked ? onlyOne : places;
    for (int i = 0; i < cards; ++i)
    {
        auto& c = s.card[(size_t) i];
        const bool there = i < voices;
        const float place = there ? detuneOf (stands[(size_t) i], voices) : 0.0f, pan = there ? panOf (stands[(size_t) i], voices) : 0.0f;
        if (fresh || (c.amp.value <= 0.0f && c.wait < 0)) { c.presence = there ? 1.0f : 0.0f; c.place = place; c.pan = pan; }
        c.presence += ((there ? 1.0f : 0.0f) - c.presence) * glide;
        c.place += (place - c.place) * glide;
        c.pan += (pan - c.pan) * glide;
        if (c.presence < 1.0e-3f && ! there) c.presence = 0.0f;
    }
    if (s.sincePress % 8 == 0 || fresh) tune (s);

    float src[2][tick * cards];
    float g0[cards], g1[cards], a1[cards], toLeft[cards], toRight[cards], k[cards], lean[cards], ampLean[cards], slew[cards], leak[cards], offset[cards], talk[cards];
    float together = 0.0f;
    for (int i = 0; i < cards; ++i) together += s.card[(size_t) i].presence * s.card[(size_t) i].presence;
    const float each = s.velocity / std::sqrt (std::max (1.0f, together));
    const int sides = own ? 1 : (int) source.fine.size();
    double steps[cards] = {};
    const float between = (float) driftClock, common = supply.at (between);
    for (int i = 0; i < cards; ++i)
    {
        auto& c = s.card[(size_t) i];
        const auto& p = s.parts[(size_t) i];
        if (c.wait >= 0 && c.wait-- == 0)
        {
            c.amp.stage = c.open.stage = Stage::attack;
            if (! own)
            {
                if (c.amp.value > 1.0e-3f) { c.tail = c.head; c.cross = 0.0f; c.crossStep = (float) (1.0 / (0.002 * fast)); c.alike = 0.0f; }
                c.head = (s.at + c.shift) * source.times;
            }
        }
        c.amp.next (c.attack, c.decay, own ? 0.72f : 1.0f, c.fall);
        c.open.next (c.openAttack, c.openDecay, own ? 0.25f : 0.3f, c.openFall);

        // When the supply sags, everything goes down a little.
        c.cents = now.detune * c.place + far * (p.pitch + p.scale * high + 1.2f * s.pitch[(size_t) i].at (between) + 0.4f * common) - 45.0f * sag;
        const double tune = std::exp2 (c.cents / 1200.0);
        c.loud = each * c.presence * c.amp.value * c.trim * (1.0f - sag);
        const float warm = s.warmth[(size_t) i].at (between);
        const float hz = std::exp2 (now.cutoff + track + reach * (0.5f + 0.5f * s.velocity) * c.open.value) * (1.0f + far * (p.cutoff + 0.008f * warm + 0.004f * common)) * (1.0f - sag);
        const float g = tangent ((float) pi * std::min (0.3f, std::max (20.0f, hz) / (float) fast));
        if (s.sincePress == 0) c.g = g;
        g0[i] = c.g;
        g1[i] = c.g = g;
        a1[i] = c.loud;
        toLeft[i] = c.toLeft;
        toRight[i] = c.toRight;
        k[i] = 4.1f * now.resonance * (1.0f + far * p.resonance);
        lean[i] = far * p.lean;
        ampLean[i] = far * p.ampLean;
        const float w = (float) (2.0 * pi * p.slew / fast);
        slew[i] = w / (1.0f + 0.5f * w); // (close enough to 1 - exp (-w))
        leak[i] = own ? 0.0f : (float) (far * p.leak / fast);
        offset[i] = far * p.offset * nominal * (1.0f + 0.4f * warm);
        talk[i] = std::min (1.0f, far) * p.leakage;

        if (c.presence <= 0.0f || (c.amp.stage == Stage::rest && c.wait < 0))
        {
            if (! own) for (int side = 0; side < sides; ++side) for (int n = 0; n < tick; ++n) src[side][n * cards + i] = 0.0f;
            if (! own) c.head = (s.at + c.shift) * source.times;
            continue;
        }
        const double step = steps[i] = own ? s.hz * tune / fast : s.speed * tune * source.rate * source.times / fast;
        if (own) continue;
        for (int side = 0; side < sides; ++side) read (s, c, i, side, src[side], step);
        c.head += tick * step;
        if (c.cross < 1.0f) { c.tail += tick * step; c.cross += tick * c.crossStep; }
        if (source.loops)
        {
            const double end = (double) source.length * source.times;
            for (auto* at : { &c.head, &c.tail }) { if (*at >= end) *at -= end; if (*at < 0.0) *at += end; }
        }
    }
    if (own) oscillate (s, steps, src[0]);
    // One card at a time looks whether it isn't too far ahead or behind, and if so finds a way back.
    if (! own)
    {
        auto& c = s.card[(size_t) (s.sincePress / 8 % cards)];
        if (s.sincePress % 8 == 0 && c.cross >= 1.0f && c.presence > 0.0f && c.amp.value > 0.0f)
        {
            const double head = c.head / source.times;
            double ahead = head - s.at;
            if (source.loops) ahead -= source.length * std::round (ahead / source.length);
            if (std::abs (ahead - c.shift) > 0.025 * source.rate * std::max (1.0, s.speed))
            {
                const double reachBack = std::max (0.006, std::min (0.02, 0.6 / source.gates[(size_t) std::max (0, s.gate)].hz)) * source.rate;
                float alike = 0.0f;
                double to = source.splice (head, s.at + c.shift, reachBack, alike);
                if (source.loops) to -= source.length * std::floor (to / source.length);
                if (to >= 0.0)
                {
                    c.tail = c.head;
                    c.head = to * source.times;
                    c.cross = 0.0f;
                    c.crossStep = (float) (1.0 / (0.015 * fast));
                    c.alike = alike;
                }
            }
        }
    }

    const float part = 1.0f / tick;
    const Eight ga = Eight::load (g0), gs = (Eight::load (g1) - ga) * Eight::all (part), one = Eight::all (1.0f), two = Eight::all (2.0f);
    const Eight K = Eight::load (k), L = Eight::load (lean), A = Eight::load (ampLean), rest = bent (L), ampRest = bent (A);
    const Eight Sl = Eight::load (slew), Lk = Eight::load (leak), Of = Eight::load (offset), Tk = Eight::load (talk);
    const Eight Pu = Eight::all (push), lift = one + Eight::all (0.45f) * K, back = Eight::all (1.0f / (1.2f * std::pow (push, 0.8f)));
    const Eight pl = Eight::load (toLeft), pr = Eight::load (toRight);
    Eight drawn = Eight::all (0.0f);
    for (int side = 0; side < sides; ++side)
    {
        auto& f = s.filter[side];
        Eight loud = Eight::load (s.lastLoud[(size_t) side].data());
        const Eight loudStep = (Eight::load (a1) - loud) * Eight::all (part);
        Eight G = ga;
        for (int n = 0; n < tick; ++n)
        {
            G = G + gs;
            loud = loud + loudStep;
            // The oscillator, with what leaks in from the cards on both sides.
            Eight x = Eight::load (src[side] + n * cards);
            f.leak = f.leak + Lk * (x - f.leak);
            x = x - f.leak;
            f.slew = f.slew + Sl * (x - f.slew);
            x = f.slew + Of + Tk * f.before.neighbours();

            // Into the filter: a pair of transistors that bends.
            const Eight in = (bent (Pu * x + L) - rest) * lift;
            // Four stages, each an OTA that charges a capacitor: dy/dt = w tanh (in - y). How far each one bends is
            // taken from the sample before; then what's left is a row of straight equations, with the feedback
            // (which bends too) in it.
            const Slope t1 (f.u - f.y1), t2 (f.y1 - f.y2), t3 (f.y2 - f.y3), t4 (f.y3 - f.y4), tf (f.y4);
            const Eight g1n = G * t1.top, g2n = G * t2.top, g3n = G * t3.top, g4n = G * t4.top;
            const Eight G1 = g1n / (t1.bottom + g1n), G2 = g2n / (t2.bottom + g2n), G3 = g3n / (t3.bottom + g3n), G4 = g4n / (t4.bottom + g4n);
            const Eight S1 = f.s1 - f.s1 * G1, S2 = f.s2 - f.s2 * G2, S3 = f.s3 - f.s3 * G3, S4 = f.s4 - f.s4 * G4;
            const Eight S = S4 + G4 * (S3 + G3 * (S2 + G2 * S1)), kf = K * tf.top / tf.bottom;
            f.u = (in - kf * S) / (one + kf * G1 * G2 * G3 * G4);
            f.y1 = G1 * f.u + S1;
            f.y2 = G2 * f.y1 + S2;
            f.y3 = G3 * f.y2 + S3;
            f.y4 = G4 * f.y3 + S4;
            f.s1 = two * f.y1 - f.s1;
            f.s2 = two * f.y2 - f.s2;
            f.s3 = two * f.y3 - f.s3;
            f.s4 = two * f.y4 - f.s4;

            // The amplifier, which bends once more.
            const Eight whole = (bent (Eight::all (1.2f) * f.y4 + A) - ampRest) * back, v = whole * loud;
            f.before = whole; // (it leaks before the amplifier, so also from a card that's hardly open)
            drawn = drawn + v * v;
            if (sides == 1) { left[n] += (v * pl).sum(); right[n] += (v * pr).sum(); }
            else (side == 0 ? left : right)[n] += (v * (side == 0 ? pl : pr)).sum();
        }
        Eight::load (a1).store (s.lastLoud[(size_t) side].data());
        if (trace != nullptr)
        {
            float v[cards];
            (f.before * Eight::load (a1)).store (v);
            const auto column = (size_t) (s.at / trace->samples);
            for (size_t i = 0; i < cards; ++i)
                if (auto& peaks = trace->peaks[i]; column < peaks.size() && std::abs (v[i]) > std::abs (peaks[column])) peaks[column] = v[i];
        }
    }
    {
        float d[cards];
        drawn.store (d);
        for (float e : d) load += std::sqrt (e * part / (float) sides) * std::sqrt (std::max (1.0f, together)) / cards;
    }

    s.at += tick * s.speed * source.rate / fast;
    ++s.sincePress;
    bool alive = false;
    for (auto& c : s.card) alive = alive || c.wait >= 0 || (c.amp.stage != Stage::rest && c.presence > 0.0f);
    if (! own || s.riff)
    {
        if (s.at >= source.length)
        {
            // (A pad that goes round doesn't start again every time: only a note that starts there does.)
            if (source.loops && s.held) { s.at -= source.length; s.gate = source.gates.front().attack ? -1 : 0; }
            else if (s.at > source.length + 0.05 * source.rate && ! own) alive = false;
        }
        else if (s.held && s.gate + 1 < (int) source.gates.size()) alive = true; // between two notes
    }
    if (! alive) { s.busy = false; for (auto& c : s.card) { c.amp = {}; c.open = {}; } }
}

void Rack::block()
{
    const double seconds = tick / fast;
    if (fresh) now = goal;
    else
    {
        const float glide = (float) (1.0 - std::exp (-seconds / 0.025));
        for (auto [value, to] : { std::pair<float*, float> { &now.detune, goal.detune }, { &now.width, goal.width }, { &now.age, goal.age }, { &now.cutoff, goal.cutoff }, { &now.resonance, goal.resonance }, { &now.drive, goal.drive } })
            *value += (to - *value) * glide;
    }
    for (driftClock += seconds * Drift::rate; driftClock >= 1.0; driftClock -= 1.0)
    {
        supply.next();
        for (auto& s : slot_) if (s.busy) for (size_t i = 0; i < cards; ++i) { s.pitch[i].next(); s.warmth[i].next(); }
    }

    // The supply: a big capacitor behind a transformer. What the cards draw pulls it down in a few
    // milliseconds, and it takes a tenth of a second to fill up again.
    const float wanted = std::min (0.12f, 0.055f * 2.0f * now.age * load);
    sag += (wanted - sag) * (float) (1.0 - std::exp (-seconds / (wanted > sag ? 0.003 : 0.1)));
    load = 0.0f;

    float sum[2][tick] = {};
    bool any = false;
    for (auto& s : slot_) if (s.busy) { play (s, sum[0], sum[1]); any = true; }
    silence = any ? 0 : std::min (1 << 28, silence + tick / times);
    fresh = false;

    // The mixer: one amplifier for each side that gives way when many waves pile up, sooner on one side of
    // zero than on the other, and sooner still when the supply is low.
    const float push = 0.6f * std::exp2 (1.6f * now.drive), lean = 0.18f * std::min (1.0f, 2.0f * now.age) + 0.02f, rest = bend (lean), room = 1.0f - sag;
    const float scale = room / (push * (1.0f - rest * rest));
    const double block6 = 2.0 * pi * 6.0 / fast;
    const int n = (int) weights.size();
    int made = 0;
    for (int i = 0; i < tick; ++i)
    {
        for (int side = 0; side < 2; ++side)
        {
            const float y = scale * (bend (std::clamp (sum[side][i] * push / room, -5.0f, 5.0f) + lean) - rest);
            dc[side] += block6 * (y - dc[side]);
            auto& p = past[side];
            p[(size_t) pastAt] = p[(size_t) (pastAt + n)] = (float) (y - dc[side]);
        }
        if (++pastAt == n) pastAt = 0;
        if ((i + 1) % times != 0) continue;
        for (int side = 0; side < 2; ++side)
        {
            const float* p = past[side].data() + pastAt;
            float parts[8] = {};
            int t = 0;
            for (; t + 8 <= n; t += 8) for (int j = 0; j < 8; ++j) parts[j] += p[t + j] * weights[(size_t) (t + j)];
            float y = 0.0f;
            for (; t < n; ++t) y += p[t] * weights[(size_t) t];
            for (float q : parts) y += q;
            ready[side][(size_t) made] = y;
        }
        // The lowest lows are for the middle: spread out they lose their weight.
        const double sideways = 0.5 * (ready[0][(size_t) made] - ready[1][(size_t) made]), a = 1.0 - std::exp (-2.0 * pi * 70.0 / rate);
        low[0] += a * (sideways - low[0]);
        low[1] += a * (low[0] - low[1]);
        const auto deep = (float) (2.0 * low[0] - low[1]);
        ready[0][(size_t) made] -= deep;
        ready[1][(size_t) made] += deep;
        ++made;
    }
    readyAt = 0;
    readyCount = made;
}

void Rack::render (float* left, float* right, int samples)
{
    for (int i = 0; i < samples; ++i)
    {
        if (readyAt == readyCount) block();
        left[i] = ready[0][(size_t) readyAt];
        right[i] = ready[1][(size_t) readyAt++];
    }
}
} // namespace uni
