# What makes a good unison

What others found, and what we measured on a real synth. How Unibro is built is in [ARCHITECTURE.md](ARCHITECTURE.md).

## The reference: the JP-8000 supersaw

Adam Szabo [measured Roland's original](https://www.adamszabo.com/internet/adam_szabo_how_to_emulate_the_super_saw.pdf) in 2010. Four findings matter here.

- **The spacing is uneven.** Seven saws, one in the middle. The six others sit at −0.110, −0.063, −0.020, +0.020, +0.062 and +0.107 of the pitch at full detune: roughly 18%, 57% and 100% of the way out, and not quite the same up and down. Even spacing makes all voices beat at multiples of one speed, which you hear as a pulse. Uneven spacing never repeats.
- **The detune knob is very curved.** Halfway it's at about a tenth of the maximum. All the useful settings are small ones.
- **The phases are random**, for every note. Szabo calls this essential. Voices that start together give a flanging sound at each note, and random movement *during* a note gives "unwanted irregularities": the movement should come from the detune itself.
- **It has a high-pass filter at the note's own pitch**, so the beating doesn't add mud under it.

The mix isn't linear either. As the side voices come up, the middle one goes down.

## What later synths added

The [Serum 2 manual](https://xferrecords.com/manual/serum-2) describes up to 16 voices and calls 7 "the classic magic number". At a blend of 75% all voices are equally loud. It describes voices that start in phase as a "laser zap", and random phase as the cure. The volume is kept level as voices are added.

## What real groups do

- **Pitch.** Singers in a choir typically spread 20 to 30 cents. In listening tests by Ternström, people preferred almost none and put up with about 14 cents of standard deviation ([overview](https://typeset.io/pdf/choir-acoustics-an-overview-of-scientific-research-published-2em0kyqmrt.pdf), [a 2023 study](https://www.frontiersin.org/articles/10.3389/fpsyg.2023.1220904)). So: moderate by default.
- **Timing.** Players in string ensembles are tens of milliseconds apart ([study](https://pmc.ncbi.nlm.nih.gov/articles/PMC4196478)). That's natural for bowed strings. For a synth stab it's a smeared attack. The voices of an old synth are at most a millisecond or two apart.
- **Speed of beating.** Slow beating is heard as movement, strongest near 4 Hz. From about 15 Hz it turns into roughness, strongest near 70 Hz ([explanation](https://community.sw.siemens.com/articles/en_US/Knowledge/sound-modulation-metrics-fluctuation-strength-and-roughness)). Beating grows with frequency: at 18 cents, two voices around 220 Hz beat 2.3 times a second, and their tenth overtones 23 times. That's why the same detune is too much on high notes and hardly moves on low ones, and why the lows of a unison swell and vanish so slowly. Unibro suggests more cents for low notes and fewer for high ones.

## What an analog stack does differently

The unison of old Moog-style synths is a different thing from a supersaw. A Memorymoog has six voices of three oscillators each, and in unison all eighteen play one line. "The king of the unison synths", [Music Technology](https://www.muzines.co.uk/articles/all-for-one-and-one-for-all/5532) called it in 1993. The same article warns that unison can also take power away: on a Minimoog a great patch with two oscillators sometimes gets worse with the third, because their phases cancel each other out. That's why Unibro doesn't let a note start with its lowest tones cancelled. We looked for what sets that sound apart, and found five things.

- **Tuning.** A sound designer who models such synths [describes](https://presetpatch.com/article/voice-component-modeling) voices that each hold their own small error on a given note, with only minor drift once the synth is warm, and argues that random wobbling is the wrong way to imitate it. How large? Sequential, which makes such synths, calls [5 to 10 cents between voices](https://support.sequential.com/hc/en-gb/articles/17013629319698-Analog-Synths-and-Expected-Variations) normal. A Memorymoog's owner [reports](https://www.kvraudio.com/forum/viewtopic.php?p=9253489) 2 to 5 cents on a tuned one. (That's one forum post. We found no proper measurements.)
- **Filters.** Every voice has its own, and the same differences between parts make some voices a little brighter than others (Sequential again). A Moog filter is a ladder of four stages with feedback: 24 dB per octave. On a Minimoog it follows the keyboard by [0, about 33, about 67 or 100%](https://www.soundonsound.com/reviews/moog-minimoog-model-d). In unison all filters open together, but not quite, and that makes the sweep bigger.
- **Saturation.** Each stage of the ladder is a pair of transistors that bends like tanh ([Huovilainen, 2004](https://dafx.de/paper-archive/details/UervgvkeeDC1a4sWDluM4Q)), and it's fed by a mixer that can be overdriven. The curve is symmetrical, so by itself it adds odd overtones.
- **Oscillators share a filter.** On a Minimoog all three go into one mixer and one ladder. A Memorymoog is six of those: [every voice is "an improved version of the Minimoog"](https://www.soundonsound.com/reviews/moog-memorymoog), with three oscillators and a filter of its own. In a circuit that bends, that matters: two tones that go through it together also make sums and differences of each other, and two detuned saws make a whole row of new tones between their overtones. That's the growl. In Unibro oscillators each have a filter, as on a polyphonic synth in unison, and meet in the mixer.
- **It's mono.** A stack comes out of one output. Its size is movement and weight, not width.

## Width

A sound is wide when the two ears get different things. Unison does that by itself when the voices are panned. Two traps: the ears shouldn't get different *pitches* (all the high voices left, all the low ones right), and it should survive being played in mono. Pitch-shifting wideners in the tradition of the H3000 can lose focus in mono ([MicroShift review](https://www.soundshaper.org/blog/microshift-review)).

## The five-voice synths

- A [Prophet-5](https://sdiy.info/wiki/Sequential_Circuits_Prophet-5) has two oscillators and one filter on every voice. A Z80 processor keeps the oscillators in tune, makes most of the control voltages and hands out the voices. So everything a voice does waits for its turn.
- Its filter chip, the CEM3320, is a row of OTAs. Those [bend the difference between their inputs](https://urs.silvrback.com/one-pole-unlimited), where a transistor ladder bends both inputs and then takes the difference.
- For voices to sound the same in unison, their tuning isn't enough: [pulse widths and starting phases](https://greatsynthesizers.com/en/general/ob-x8-best-oberheim-ever-part-1/) have to match as well. They don't, on a real one.

We found no proper measurements of how far such a synth drifts, or of its crosstalk and supply. Those values in Unibro were chosen, not measured.

## What a real one told us

[A recording of a Minimoog](https://freesound.org/s/213656/) by Garzul (public domain) turned out to be clean enough to measure: a steady C with two oscillators 6 cents apart, and some noise mixed in. We separated the two over 4.6 seconds.

- **They hardly drift.** Both stay within about 0.3 cents. Unibro's cards move about 1.3 cents with **age** at 50, so 50 is a livelier synth than this one was. For one like it, set age around 10 to 20.
- **They're not the same.** The same overtone differs by 2 dB between the two (overtones 1 to 15, apart from the eighth).

That's one note of one synth, from a compressed preview.
