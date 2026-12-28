# What a unison is, and how to make one from a finished sound

Notes behind Unibro. The first part is what others found; the second what we do with it; the third what we measured.

## 1. What makes a good unison

### The reference: the JP-8000 supersaw

Adam Szabo [measured Roland's original](https://www.adamszabo.com/internet/adam_szabo_how_to_emulate_the_super_saw.pdf) in 2010. Four findings matter here.

- **The spacing is uneven.** Seven saws, one in the middle. The six others sit at −0.110, −0.063, −0.020, +0.020, +0.062 and +0.107 of the pitch at full detune: roughly 18%, 57% and 100% of the way out, and not quite the same up and down. Even spacing makes all voices beat at multiples of one speed, which you hear as a pulse. Uneven spacing never repeats.
- **The detune knob is very curved.** Halfway it's at about a tenth of the maximum. All the useful settings are small ones.
- **The phases are random**, for every note. Szabo calls this essential. Voices that start together give a flanging sound at each note, and random movement *during* a note gives "unwanted irregularities": the movement should come from the detune itself.
- **It has a high-pass filter at the note's own pitch**, so the beating doesn't add mud under it.

The mix isn't linear either. As the side voices come up, the middle one goes down.

### What later synths added

The [Serum 2 manual](https://xferrecords.com/manual/serum-2) describes up to 16 voices and calls 7 "the classic magic number". At a blend of 75% all voices are equally loud. It describes voices that start in phase as a "laser zap", and random phase as the cure. The volume is kept level as voices are added.

### What real groups do

- **Pitch.** Singers in a choir typically spread 20 to 30 cents. In listening tests by Ternström, people preferred almost none and put up with about 14 cents of standard deviation ([overview](https://typeset.io/pdf/choir-acoustics-an-overview-of-scientific-research-published-2em0kyqmrt.pdf), [a 2023 study](https://www.frontiersin.org/articles/10.3389/fpsyg.2023.1220904)). So: moderate by default.
- **Timing.** Players in string ensembles are tens of milliseconds apart ([study](https://pmc.ncbi.nlm.nih.gov/articles/PMC4196478)). That's natural for bowed strings. For a synth stab it's a smeared attack, so we leave attacks together.
- **Speed of beating.** Slow beating is heard as movement, strongest near 4 Hz. From about 15 Hz it turns into roughness, strongest near 70 Hz ([explanation](https://community.sw.siemens.com/articles/en_US/Knowledge/sound-modulation-metrics-fluctuation-strength-and-roughness)). Beating grows with frequency: at 18 cents, two voices around 220 Hz beat 2.3 times a second, and their tenth overtones 23 times. That's why the same detune is too much on high notes and hardly moves on low ones, and why the lows of a unison swell and vanish so slowly. Unibro suggests more cents for low notes and fewer for high ones.

### What an analog stack does differently

The unison of old Moog-style synths is a different thing from a supersaw. A Memorymoog has six voices of three oscillators each, and in unison all eighteen play one line. "The king of the unison synths", [Music Technology](https://www.muzines.co.uk/articles/all-for-one-and-one-for-all/5532) called it in 1993. The same article warns that unison can also take power away: on a Minimoog a great patch with two oscillators sometimes gets worse with the third, because their phases cancel each other out. That's why we pick them. We looked for what sets that sound apart, and found five things.

- **Tuning.** A sound designer who models such synths [describes](https://presetpatch.com/article/voice-component-modeling) voices that each hold their own small error on a given note, with only minor drift once the synth is warm, and argues that random wobbling is the wrong way to imitate it. How large? Sequential, which makes such synths, calls [5 to 10 cents between voices](https://support.sequential.com/hc/en-gb/articles/17013629319698-Analog-Synths-and-Expected-Variations) normal. A Memorymoog's owner [reports](https://www.kvraudio.com/forum/viewtopic.php?p=9253489) 2 to 5 cents on a tuned one. (That's one forum post. We found no proper measurements.)
- **Filters.** Every voice has its own, and the same differences between parts make some voices a little brighter than others (Sequential again). A Moog filter is a ladder of four stages with feedback: 24 dB per octave. On a Minimoog it follows the keyboard by [0, about 33, about 67 or 100%](https://www.soundonsound.com/reviews/moog-minimoog-model-d). In unison all filters open together, but not quite, and that makes the sweep bigger.
- **Saturation.** Each stage of the ladder is a pair of transistors that bends like tanh ([Huovilainen, 2004](https://dafx.de/paper-archive/details/UervgvkeeDC1a4sWDluM4Q)), and it's fed by a mixer that can be overdriven. The curve is symmetrical, so by itself it adds odd overtones.
- **Oscillators share a filter.** On a Minimoog all three go into one mixer and one ladder. A Memorymoog is six of those: [every voice is "an improved version of the Minimoog"](https://www.soundonsound.com/reviews/moog-memorymoog), with three oscillators and a filter of its own. In a circuit that bends, that matters: two tones that go through it together also make sums and differences of each other, and two detuned saws make a whole row of new tones between their overtones. That's the growl.
- **It's mono.** A stack comes out of one output. Its size is movement and weight, not width.

### Width

A sound is wide when the two ears get different things. Unison does that by itself when the voices are panned. Two traps: the ears shouldn't get different *pitches* (all the high voices left, all the low ones right), and it should survive being played in mono. Pitch-shifting wideners in the tradition of the H3000 can lose focus in mono ([MicroShift review](https://www.soundshaper.org/blog/microshift-review)).

## 2. From oscillators to a finished sound

A synth can start more oscillators. We only have a recording. A detuned copy made by playing it faster goes wrong in four ways: the copies start in step, they drift out of time, they smear attacks, and their lows cancel.

The way out: a detuned oscillator is the same overtones, each at a slightly higher or lower frequency, *at the same moments*. [Laroche and Dolson (1999)](https://www.ee.columbia.edu/~dpwe/papers/LaroD99-pvoc.pdf) showed that you can do this directly in a phase vocoder: find each spectral peak, and rotate it and its surroundings by an angle that grows with time. Timing isn't touched, because nothing is stretched. We build on that:

1. **Take hits and notes apart.** A steady overtone is a horizontal line in a spectrogram and a hit a vertical one, so median filters in both directions separate them (Fitzgerald, 2010). Only the notes get voices. Hits, and everything below 100 to 150 Hz (it depends on the lowest note), stay as they are, in the middle.
2. **Start afresh at each attack.** Phases that were built up during one note mean nothing in the next. Resetting them at attacks is [Röbel's (2003)](https://hal.archives-ouvertes.fr/hal-01161124) answer to smeared attacks. For us it's also when every voice gets its own starting phase, as each new note on a synth does.
3. **Cast the phases.** We know the overtones and the detune, so we can calculate how loud each overtone will be at every moment. For the main note we try 90 random line-ups and 110 improvements of the best one (for the others 20 to 120 in all), and keep the one that stays fullest. Slow beats weigh most, because fast ones pass before you notice.
4. **Keep it honest.** The loudness is matched to the original. High and low voices are shared out over both sides so that neither is out of tune. A loop still closes: its last 60 ms fade into how it began.

### And then make it analog

**Analog** goes from 0 (clean) to 100. At the usual 65:

1. **Oscillators.** The voices sit in three groups at −0.9, 0 and +0.9 times the detune, each off by a random amount that grows with Analog. On top of that every voice has an error of up to 2.6 cents per key, the same whenever that key returns, and wanders by a few tenths of a cent. Every overtone of every voice is a bit louder or softer than in the recording, by 1.4 dB on average. The suggested detune is a quarter smaller than for a supersaw.
2. **Voice cards.** Three oscillators to a card: one from each group, and the recording itself is the first card's middle one. A card is worked out sample by sample from the ladder's own equations (Huovilainen, 2004): four stages in which dy/dt = ω · (tanh(in) − tanh(y)), with feedback from the last to the first. We solve them with trapezoids at about 192 kHz, twice per step, so that the bend at the end of the step counts and not the one at the start. The amplifier behind it bends as well. No two halves of a circuit match exactly, so each is a little off centre, which adds even overtones to the odd ones.
3. **The filter's settings.** It closes to 3.4 kHz for an A2 and follows the keys by a third. A key opens it by about an octave, in a millisecond, and it closes again in 0.14 to 0.36 seconds. A new key takes it from where it is. Every card has its own cutoff (up to 11% off), depth, pace and resonance.
4. **How hard it's driven.** Three oscillators that are loud get to 0.45 on average, where 1 is where tanh starts to give up. At 100 it's twice that. It follows the loudness of the sound, not that of the file, and it's 40% less for chords, as whole chords share a card here and their notes would growl at each other. On a real one they can't.
5. **The last circuit.** The sum of all cards and the lows goes through x / √(1 + x²), once per key and side, while it plays. Bending makes overtones above what a file can hold, which fold back as false notes. Averaging the curve between two samples keeps most of them out ([Parker, Zavalishin and Le Bivic, 2016](https://dafx.de/paper-archive/details/vem_XXF5qBbfiWOH2RVVAA)), and for this particular curve the average is simply (x₁ + x₀) / (√(1 + x₁²) + √(1 + x₀²)): no special cases, nothing to look up.
6. **Key presses.** Sounds up to 8 seconds are made four times, with other phases and slightly other filter movements but the same oscillators. MIDI keys take turns with them.
7. **Loudness.** Measured the way ears hear it (the K curve of ITU-R BS.1770), then matched to the original.

Blend and Width can be turned while it plays, but a circuit that bends can't be taken apart afterwards. So the cards run with both at their usual setting, left and right separately, and what comes out is split again into what the recording does alone, a middle and sides. At the usual Blend and Width that adds up to very nearly what came out of the cards. At other settings it's an approximation.

### What a real one told us

[A recording of a Minimoog](https://freesound.org/s/213656/) by Garzul (public domain) turned out to be clean enough to measure: a steady C with two oscillators 6 cents apart, and some noise mixed in. We separated the two over 4.6 seconds.

- **They hardly drift.** Both stay within about 0.3 cents. Our voices wandered by more than a cent, so that went down to a quarter.
- **They're not the same.** The same overtone differs by 2 dB between the two (overtones 1 to 15, apart from the eighth). We had none of that, and now have as much.
- **How hard its filter is driven** we couldn't tell: the noise hides the tones in between.

That's one note of one synth, from a compressed preview. Everything else about the filter comes from equations and articles, and how hard it's driven, how far it opens and how fast it closes are our choices. To really compare, you'd need the same note of the same patch twice, with one oscillator and in unison.

What we left different on purpose: the lows don't get voices, because a bass that swells and vanishes is no use in a track; phases are still picked instead of left to chance; and there's some width (45%).

## 3. What we measured

By computer, on synthesised sounds where the right answer is known (`tests/EngineTest.cpp` runs all of this again on every push). "Alike" is how far under the sound the difference with the right answer is: 20 dB is 10%, 40 dB is 1%.

| | |
|---|---|
| One voice against an oscillator that really is detuned, 55 to 880 Hz, −25 to +60 cents | 34 to 62 dB alike |
| The same, during the attack | 14 to 47 dB alike (lowest on the lowest notes) |
| A chord of four notes | 19 dB alike |
| After 7 seconds of notes | 15 dB alike; a copy played faster: −2.5 dB, so nothing like it |
| Level of the attack | −0.2 dB; plain copies: +9.1 dB |
| Loudness, button on against off | 0.1 dB; 1.4 dB at the worst Blend and Width |
| Lost when played in mono | 0.3 dB |
| Left against right | 0.0 dB, and 0.3 cents |
| 55 Hz of a bass | moves 0.7 dB at most; its sides are at −32 dB |
| Snares in a loop | 0.5 dB lower |
| Weakest start of 48 notes against the original (calculated) | −1.9 dB; with random phases −8.5 dB |
| Low overtones nearly gone (calculated) | 9.4% of the time; with random phases 14.2% |
| Button off | the original, bit for bit |

The voice card by itself:

| | |
|---|---|
| Next to the same equations solved by brute force (Runge-Kutta, 24 steps per sample), driven gently to very hard | 67 to 80 dB alike |
| Two oscillators 20 cents apart: new tones between their eighth overtones | −17 dB on one card; −59 dB, so none, on a card each |
| A key opens it | within 1.5 ms |
| False notes, on a high B, driven twice as hard as usual | −77 dB |

The analog side as a whole, next to a simulated stack: nine sawtooth oscillators with their own tuning errors, three voice cards, one circuit (`tests/AnalogStack.h`). It shares no code with the engine, which only gets a recording of a single oscillator. The simulation has the same settings, so this shows that the engine does what such a synth would do. It doesn't show that those settings are any particular synth's.

| | 110 Hz | 220 Hz | 440 Hz |
|---|---|---|---|
| Difference in colour, per third of an octave, as far as it's above −44 dB | 1.9 dB | 1.7 dB | 0.4 dB |
| The same without Analog | 7.9 dB | 8.4 dB | 9.0 dB |
| Difference in how much overtones come and go | 0.5 dB | 0.4 dB | 0.2 dB |

| | |
|---|---|
| Overtones move at Detune 0 | 3.9 dB; without Analog 1.1 dB |
| The same overtone, between two oscillators | differs by 1.8 dB |
| False notes from the last circuit, on a high B | −62 dB (without the averaging −52 dB) |
| New overtones on a pure tone | 3% at 65, 23% at 100 |
| The attack | rounded by 0.3 to 1.7 dB on average, 3 dB at most |
| The same key four times | as loud to within 0.2 dB |

Not everything gets better. Casting makes thin starts rare and holes fewer, but the deepest short dips are as deep as with random phases: that's what beating is. Dense chords are harder than single notes, because overtones that share a place in the spectrum have to move together.

Numbers don't say whether it's beautiful. These tests show that it does what a detuned synth does. The rest is for ears.
