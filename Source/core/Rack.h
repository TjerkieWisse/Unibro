#pragma once

#include "Lanes.h"
#include "Parts.h"
#include "Source.h"

#include <array>

namespace uni
{
// The synth: eight voice cards that all play every key, one mixer and one power supply. It's worked out sample
// by sample at about 192 kHz, everything at once, because on a real one everything hangs together: the cards
// hear a bit of each other, and when they're loud together the supply sags under all of them.
//
//   card:  oscillator (or the recording) -> filter (four OTAs) -> amplifier -> pan
//   rack:  8 cards per key -> mixer that bends -> out;  the supply feeds, and is pulled down by, all of it
class Rack
{
public:
    static constexpr int cards = 8, slots = 10; // slots: how many keys can sound at once

    // One key press.
    struct Press
    {
        const Source* source = nullptr; // has to stay until the slot is silent
        double speed = 1.0;             // of the recording: 2 is an octave up
        float hz = 0.0f;                // for own oscillators: the key. 0 plays the riff
        float velocity = 1.0f;
        double from = 0.0;              // where in the recording, in its samples
        std::uint32_t seed = 0;         // not 0: exactly the same every time
    };

    // A set of cards, each with its own parts on it. Dealing one takes a while; putting it in doesn't.
    struct Deck
    {
        explicit Deck (std::uint32_t take);
        std::uint32_t take;
        std::array<std::array<Parts, cards>, slots> parts;
        std::array<std::array<Drift, cards>, slots> pitch, warmth;
        std::array<float, cards> order; // which card is tuned lowest, and so on
        Drift supply;
    };

    explicit Rack (std::shared_ptr<const Deck> d) { setDeck (std::move (d)); }
    explicit Rack (std::uint32_t take = 0) : Rack (std::make_shared<const Deck> (take)) {}
    void setDeck (std::shared_ptr<const Deck>); // (lets go of the old one)
    void prepare (double rate);
    void setPatch (const Patch&, bool atOnce = false);
    void setStack (bool on, bool atOnce = false); // off: just one card per key

    void begin (int slot, const Press&);
    void release (int slot, double seconds = 0.0); // 0: as it's set
    bool sounding (int slot) const { return slot_[(size_t) slot].busy; }
    bool quiet() const { return silence > (int) (0.25 * rate); } // nothing left to hear: no need to render
    double position (int slot) const { return slot_[(size_t) slot].at; }
    void render (float* left, float* right, int samples); // overwrites

    // For the tests and the picture.
    static float detuneOf (int place, int voices) { return voices < 2 ? 0.0f : 2.0f * (float) place / (float) (voices - 1) - 1.0f; }
    static float panOf (int place, int voices) { return (place % 2 == 0 ? -1.0f : 1.0f) * std::abs (detuneOf (place, voices)); }
    int placeOf (int card, int voices) const; // from flat (0) to sharp
    const Parts& partsOf (int slot, int card) const { return slot_[(size_t) slot].parts[(size_t) card]; }
    void solder (int slot, int card, const Parts& p) { slot_[(size_t) slot].parts[(size_t) card] = p; } // other parts on a card
    float centsOf (int slot, int card) const { return slot_[(size_t) slot].card[(size_t) card].cents; }
    float droop() const { return sag; }

    // Follows how high every card's wave is, column by column.
    struct Trace { double samples = 1.0; std::array<std::vector<float>, cards> peaks; };
    Trace* trace = nullptr;

private:
    static constexpr int tick = 16; // everything slow is worked out once in this many samples
    enum class Stage { rest, attack, decay, release };
    struct Envelope
    {
        Stage stage = Stage::rest;
        float value = 0.0f;
        void next (float attack, float decay, float sustain, float releaseShare);
    };
    struct Card
    {
        double head = 0.0, tail = 0.0;          // where it reads the recording; tail: what it's fading from
        float cross = 1.0f, crossStep = 0.0f, alike = 0.0f;
        double shift = 0.0;                     // how far ahead it started
        int wait = -1;                          // ticks until its gate opens
        double phase = 0.0, under = 0.0;        // of its own oscillators
        Envelope amp, open;
        float presence = 1.0f, place = 0.0f, pan = 0.0f, cents = 0.0f;
        float g = 0.0f, loud = 0.0f;            // the filter's and the amplifier's setting
        float toLeft = 1.0f, toRight = 1.0f, trim = 1.0f;
        float attack = 0.0f, decay = 0.0f, fall = 0.0f, openAttack = 0.0f, openDecay = 0.0f, openFall = 0.0f; // shares per tick
    };
    struct Filter { Eight s1, s2, s3, s4, y1, y2, y3, y4, u, slew, leak, before; }; // one per channel of the recording
    struct Slot
    {
        bool busy = false, held = false, fixed = false; // fixed: the same every time
        const Source* source = nullptr;
        double speed = 1.0, at = 0.0;
        float hz = 220.0f, velocity = 1.0f, releaseTime = 0.0f;
        bool riff = false;
        int gate = -1, sincePress = 0;
        std::array<Card, cards> card;
        std::array<Parts, cards> parts;
        std::array<Drift, cards> pitch, warmth;
        Filter filter[2];
        std::array<std::array<float, cards>, 2> lastLoud {}; // where the amplifiers were at the end of the last tick
        Random random { 1 };
    };
    struct Settings { float detune, width, age, cutoff, resonance, drive; }; // cutoff in octaves

    void settle();
    void block();
    void play (Slot&, float* left, float* right);
    void strike (Slot&, int gate);
    void tune (Slot&);
    void oscillate (Slot&, const double* step, float* out) const;
    void read (const Slot&, const Card&, int lane, int side, float* out, double step) const;

    double rate = 48000.0, fast = 192000.0; // ours, and the one everything is worked out at
    int times = 4;
    std::array<Slot, slots> slot_;
    std::array<int, cards> places {}, onlyOne {};
    std::shared_ptr<const Deck> deck;
    Drift supply;
    double driftClock = 0.0;
    Patch patch;
    Settings now {}, goal {};
    bool stacked = true, fresh = true;
    float sag = 0.0f, load = 0.0f;
    double dc[2] = {}, low[2] = {};
    std::uint32_t presses = 0;
    int silence = 0; // samples since the last key was done

    std::vector<float> weights, past[2]; // back to our rate
    int pastAt = 0;
    std::array<float, tick> ready[2];
    int readyAt = 0, readyCount = 0;
};
} // namespace uni
