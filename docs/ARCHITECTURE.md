# The rack: how the unison is built

Eight voice cards on one power supply, worked out sample by sample while you play. This page goes through it part by part: what a real one does, the equations, the values, where it is in the code, and what we measured. The values are the ones with **age** at 50. At 0 every card is perfect. At 100 everything is twice as far off, except the gates and the crosstalk, which stay within the ranges below.

```
        key ──► processor's round: each card's gate opens 0.1–1.5 ms later
                                   │
  ┌──────────────── voice card (× 8 per key) ────────────────┐
  │                                                          │
  │  oscillator ─┐                                           │        left  ┌───────┐
  │   or your    ├─► slew ─► + DC ─► + ─► tanh ─► 4 × OTA ─► tanh ─► VCA ─►│ mixer │──► out
  │  recording ──┘   leak     offset │    lean      ▲   │     lean   pan   │ tanh  │
  │      ▲                           │              └tanh◄┘ resonance right└───▲───┘
  │      │ pitch                     │ crosstalk, −65…−80 dB                   │
  │  parts + drift              card next door                                 │ headroom
  └──────┴───────────────────────────────────────────────────┘                │
         ▲ pitch, cutoff, gain                                                 │
         └────────────── power supply, sags with what all cards draw ──────────┘
```

| | |
|---|---|
| Sound | 4 × the sample rate (176 to 192 kHz), so nothing that bends folds back. 2 × from 60 kHz up, 1 × from 120 kHz |
| Everything slow (envelopes, pitch, supply, cutoff) | once per 16 of those samples: every 0.08 ms |
| Drift | 100 times a second |
| Keys | 9 from MIDI and one for the Play button, each with 8 cards of its own: 80 cards |
| Precision | 32-bit floats, eight cards at once in two SIMD registers (`Source/core/Lanes.h`) |

Everything is in [`Source/core/Rack.cpp`](../Source/core/Rack.cpp) and [`Parts.h`](../Source/core/Parts.h). It's plain C++17 without JUCE, so the plugin, the tests and the web demo run the same code.

## 1. Tolerances: every card has parts of its own

`Parts::draw()` puts the parts on a card once. They stay as they are until you press **New take**, which is another rack. A part is never spot on: it's drawn between a smallest and a largest error, either way.

| What | How far off | Where it comes from |
|---|---|---|
| Pitch | ±1 to 6 cents, plus ±0.2 to 1.2 cents per octave | what's left after tuning, and the volt-per-octave trimmer |
| Cutoff | ±1.5 to 4%: 15 to 40 Hz at 1 kHz | f = 1 / 2πRC: a 1% resistor, and what a trimmer leaves of a 5% capacitor |
| Resonance | ±2 to 6% | the feedback resistor |
| Attack, decay, release | ±2 to 8% | t = RC. One capacitor for all three (3 to 7%), each with a resistor of its own (up to 0.85%). So a slow card is slow in everything |
| Gain | ±0.2 to 0.8 dB | the VCA |
| Pan | ±2 to 8% | the pan trimmer, on top of **width** |

The cards are tuned evenly from −detune to +detune, in a random order. The errors then make the spacing uneven, which is why this doesn't pulse the way an evenly spaced supersaw does.

*Measured in the sound: a card is as far out of tune as its parts say, to within 0.02 cents. A cutoff 4% higher makes the highs 1.2 dB louder. A release 7% longer takes 1.07 times as long to die away.*

## 2. Drift: temperature and supply

Noise with only what's between 0.05 and 0.3 Hz left (`Drift`: a 4-pole low-pass at 0.26 Hz and a 2-pole high-pass at 0.055 Hz). It never repeats and always comes back. Every card has two, one for the oscillator and one for the filter, and the rack has one for its supply that all cards follow a little.

- pitch: 1.2 cents on average, plus 0.4 from the supply
- cutoff: 0.8%, plus 0.4% from the supply
- the oscillator's DC offset moves along

It's worked out 100 times a second and moves in straight lines in between. In steps, it would add a faint buzz around every overtone.

*Measured over 2½ minutes: 93% of the movement is between 0.05 and 0.3 Hz. 1.3 cents on average, 4.6 at most. Two cards are 11% alike, and that's the supply.*

## 3. Oscillators that run on, gates that open late

**Phase.** A key press never resets an oscillator. If a card still sounds, its wave simply runs on. If it has been silent, nobody knows where it is by now, so it starts anywhere. One exception: when the lowest tones of the eight would nearly cancel each other, the note would be hollow for as long as it lasts. Then we say the oscillators have been running a moment longer, and look again.

**Gates.** An old synth's processor looks after the voices one by one, and a key can go down anywhere in its round. So the round starts at a random point (1.4 ms long, eight cards), and every card's gate opens 0.1 to 1.5 ms after the key. The transient is eight small ones instead of one.

*Measured: 48 notes start in 48 places (5% alike; 100% would be a hard reset). Pressed again, the wave runs on to within a hundredth of a degree. Gates open 0.15 to 1.4 ms late. The lows of the loudest and the softest start are 7 dB apart.*

## 4. Waves that aren't perfect

Each card has two oscillators: a sawtooth, and a square an octave lower. The square is a sawtooth minus the same one half a wave later, as the real chips make it, so both have the same faults.

- **A bent ramp.** The capacitor loses some charge while it fills: 1 − exp(−t / τ), with τ from 35 to 80 ms per card. We use the first two terms, x = p + ½c·p(1−p) + (c²/12)·p(1−p)(1−2p) with c = 1 / (f·τ), centred so there's no DC. Low notes bend more than high ones, as they should.
- **A slow way back.** The reset is drawn as a smooth curve, four samples wide (the integral of a cubic B-spline), and then goes through a slew limit of 15 to 24 kHz per card.
- **Pulse width** 50% ± 0.4 to 3%.
- **DC offset** of 0.8 to 3%, drifting. You don't hear it, but it pushes every circuit behind it off centre.

*Measured: at 60 Hz the ramp bulges by 4% of its height, the same as a real capacitor's curve. 15 kHz is 2.8 dB softer, 2 kHz 0.1 dB. What folds back stays under −91 dB for the notes we tried, up to the highest C.*

## 5. A mixer that bends

All cards of all keys end up in two amplifiers, one for each side:

y = V · (tanh(g·x / V + b) − tanh b) / (g · (1 − tanh² b))

g is 0.6 to 1.8 (**drive**), b = 0.2 is how uneven the amplifier is, and V is the supply (see 7). That one curve does everything that was asked for: peaks bend softly, sooner on one side of zero than on the other; keys that sound together make sums and differences of each other; and the more waves pile up, the more it gives way. DC is taken out at 6 Hz.

Cards are divided by √N first, so two cards are as loud as eight. And below about 70 Hz the difference between left and right is taken out: spread out, the lowest lows lose their weight. A real rack doesn't do that. We do.

*Measured: 1000 and 1300 Hz on two keys make 300 Hz (−23 dB), 700 and 1600 Hz (−30 dB). Four equal keys are 10.7 dB louder than one instead of 12, and with drive at 100 only 6.4 dB.*

## 6. Filters that bend, before and after the feedback

Four stages of 24 dB per octave together. Each stage is an OTA that charges a capacitor, and an OTA gives [tanh of the difference](https://urs.silvrback.com/one-pole-unlimited) between its two inputs. (A transistor ladder gives the difference of two tanhs, which sounds a little different. The Prophet's, Oberheim's and Jupiter's filter chips are the first kind.)

- in = tanh(push · x + lean) − tanh(lean): **before** the loop
- u = in · (1 + 0.45k) − k · tanh(y₄): resonance, bent **inside** the loop
- dyᵢ/dt = 2πf · tanh(yᵢ₋₁ − yᵢ), for four stages
- out = tanh(1.2 · y₄ + lean): the amplifier **after** it, bent once more, and uneven

So resonance blooms when a sound is soft and is held back when it's loud. k goes to 4.1: just over the 4 where such a filter starts to sing, and tanh in the loop keeps that in check.

Solving it: trapezoids, with the feedback in the same step (no delay in the loop). How far each stage bends comes from the sample before. At 192 kHz that's exact enough, as the numbers show, and it's one row of straight equations instead of a search.

The cutoff follows the keys by 40%. Each key opens the filters by 1.4 octaves for a recording and 2.2 for the oscillators, in under a millisecond, and they close again in about 0.3 seconds, every card at its own pace.

*Measured against the same equations solved in very small steps with Runge-Kutta, for nine settings from clean to pushed: overtones up to the seventh are right to within 0.07 dB. A tone at the cutoff sticks out by 9 dB when it's soft, and not at all when it's pushed.*

## 7. One supply, and cards that hear each other

**Sag.** What all cards draw together pulls the supply down in 3 ms, and it takes 100 ms to fill up again. When it's down by s, everything is: the mixer's headroom and every VCA by s, every cutoff by s, and the pitch by 45 cents · s.

**Crosstalk.** Every card picks up the ones on both sides of it, −65 to −80 dB below them, before its own filter. It leaks before the neighbour's amplifier, so a card's oscillator is still faintly there when its envelope has closed.

*Measured: one key pulls the supply down by 1.2%, six by 6%, and 0.4 s later it's back. Next to six loud keys (one card each) a soft note goes 0.8 cents flat and gets 1.4 dB softer, most of that in the mixer. Crosstalk between two cards panned hard left and right: −68 to −81 dB, within 2 dB of what their parts say.*

## Your sound as an oscillator

This is where it differs from a synth. When you drop in a sound, the cards don't have to make a wave: each one plays the recording, at its own speed, and everything after the oscillator stays the same (`Source.cpp`, `Rack::read`).

- **Speed is pitch.** No time stretching and nothing taken apart, so attacks stay as sharp as they were. The recording is kept at 4 times its rate (2 times over 25 seconds), and read in between with a cubic.
- **Phase.** At each attack in the recording the gates open again, late as always, and every card starts up to one wave further on. That's what running oscillators would do.
- **Staying in time.** A card that plays 10 cents too fast is 25 ms ahead after 4 seconds. Then it goes back, to the place where the wave is most alike, in a crossfade of 15 ms that takes into account how alike it is.
- **Its own circuits.** The leak and the slew limit of point 4 now work on the recording. A card's decay error makes the recording's own decay longer or shorter by as much.
- **Loops** go round without a new attack, unless there's one.

*Measured: notes stay within 10 ms of their place and get to half their strength in 2 ms. Going back leaves hardly a trace in a steady note: what doesn't belong there is at −53 dB.*

**Loudness.** Every setting is also played once in the background. That gives the file you drag out, the lines on the screen, and how loud it is to an ear (the K curve of ITU-R BS.1770). The button makes it 2 dB louder than your original, whatever the dials say. Play gives exactly that file. Keys never sound the same twice.

## What it costs

About 4 to 5% of one processor core per key, on the cloud machine we test on. Nine keys at once: about 40%.

## What we don't know

- **It isn't a copy of a Prophet-5, OB-Xa or Jupiter-8.** The kinds of circuits are theirs (OTA filters, sawtooth cores, a processor that serves the voices in turn). The values are the ones we chose within the ranges above. We haven't had a real one to measure.
- **Numbers aren't ears.** The tests show that every imperfection is there, as large as it should be, and that nothing else is. Whether it's beautiful is for you to hear.
- How far a filter stage bends is known one sample late (at 192 kHz). The comparison in point 6 is what we know about how much that matters.
- Each card has its own capacitors and resistors, but not its own transistor pairs in every stage: only the input and the amplifier are uneven.
