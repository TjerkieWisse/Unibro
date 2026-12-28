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

### Width

A sound is wide when the two ears get different things. Unison does that by itself when the voices are panned. Two traps: the ears shouldn't get different *pitches* (all the high voices left, all the low ones right), and it should survive being played in mono. Pitch-shifting wideners in the tradition of the H3000 can lose focus in mono ([MicroShift review](https://www.soundshaper.org/blog/microshift-review)).

## 2. From oscillators to a finished sound

A synth can start more oscillators. We only have a recording. A detuned copy made by playing it faster goes wrong in four ways: the copies start in step, they drift out of time, they smear attacks, and their lows cancel.

The way out: a detuned oscillator is the same overtones, each at a slightly higher or lower frequency, *at the same moments*. [Laroche and Dolson (1999)](https://www.ee.columbia.edu/~dpwe/papers/LaroD99-pvoc.pdf) showed that you can do this directly in a phase vocoder: find each spectral peak, and rotate it and its surroundings by an angle that grows with time. Timing isn't touched, because nothing is stretched. We build on that:

1. **Take hits and notes apart.** A steady overtone is a horizontal line in a spectrogram and a hit a vertical one, so median filters in both directions separate them (Fitzgerald, 2010). Only the notes get voices. Hits, and everything below 100 to 150 Hz (it depends on the lowest note), stay as they are, in the middle.
2. **Start afresh at each attack.** Phases that were built up during one note mean nothing in the next. Resetting them at attacks is [Röbel's (2003)](https://hal.archives-ouvertes.fr/hal-01161124) answer to smeared attacks. For us it's also when every voice gets its own starting phase, as each new note on a synth does.
3. **Cast the phases.** We know the overtones and the detune, so we can calculate how loud each overtone will be at every moment. For the main note we try 90 random line-ups and 110 improvements of the best one (for the others 20 to 120 in all), and keep the one that stays fullest. Slow beats weigh most, because fast ones pass before you notice.
4. **Let voices wander.** Drift moves each voice's pitch slowly and smoothly, and never by a jump in phase (see Szabo's irregularities).
5. **Keep it honest.** The loudness is matched to the original. High and low voices are shared out over both sides so that neither is out of tune. A loop still closes: its last 60 ms fade into how it began.

## 3. What we measured

By computer, on synthesised sounds where the right answer is known (`tests/EngineTest.cpp` runs all of this again on every push). "Alike" is how far under the sound the difference with the right answer is: 20 dB is 10%, 40 dB is 1%.

| | |
|---|---|
| One voice against an oscillator that really is detuned, 55 to 880 Hz, −25 to +60 cents | 34 to 62 dB alike |
| The same, during the attack | 14 to 47 dB alike (lowest on the lowest notes) |
| A chord of four notes | 19 dB alike |
| After 7 seconds of notes | 15 dB alike; a copy played faster: −2.5 dB, so nothing like it |
| Level of the attack | −0.8 dB; plain copies: +9.1 dB |
| Loudness, button on against off | 0.4 dB |
| Lost when played in mono | 1.3 dB |
| Left against right | 0.2 dB, and 1.2 cents |
| 55 Hz of a bass | moves 0.08 dB at most; its sides are at −38 dB |
| Snares in a loop | 0.5 dB lower |
| Weakest start of 48 notes against the original (calculated) | −2.7 dB; with random phases −8.3 dB |
| Low overtones nearly gone (calculated) | 10.7% of the time; with random phases 14.3% |
| Button off | the original, bit for bit |

Not everything gets better. Casting makes thin starts rare and holes fewer, but the deepest short dips are as deep as with random phases: that's what beating is. Dense chords are harder than single notes, because overtones that share a place in the spectrum have to move together.

Numbers don't say whether it's beautiful. These tests show that it does what a detuned synth does. The rest is for ears.
