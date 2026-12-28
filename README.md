# Unibro

**One button that turns any sound into a unison.**

![Unibro](docs/screenshot.png)

Drop in a synth, a sample or a loop. Press the button. Your sound becomes the oscillator of an old analog synth with eight voice cards on one key: each card a bit off in its own way, all of them drifting, meeting in a mixer that bends. Press it again and you have exactly the file you dropped.

By FortyVolts. Runs as VST3, Audio Unit (Logic, GarageBand) and as an app, on macOS and Windows.

(Unibro is the working name. It's one line at the top of `CMakeLists.txt`.)

## Using it

1. Put it on an instrument track and drop a sound anywhere on the window: WAV, AIFF, FLAC, MP3 or OGG. From files over a minute it uses the first minute. No sound at hand? Press **Built-in oscillators** and play it as a synth.
2. Press **UNISON**. It has already listened to your sound, so detune and filter fit it.
3. Play it with MIDI, up to nine keys at once. A note or chord plays from its own key; anything else plays at its own pitch on C3 (60). No two key presses are the same.
4. Drag the coloured lines into your DAW, or press **Export**, for a stereo 24-bit WAV. If its peaks don't fit in a file, it's turned down until they do.

| | |
|---|---|
| **voices** | 2 to 8 cards on every note |
| **detune** | How far the outermost cards are from the middle, in cents |
| **width** | 0: everything in the middle. 100: the cards all the way at the sides |
| **age** | How far the parts on every card are off, and how much they drift. 0: a perfect machine. 50: a well kept old one. 100: it needs a technician |
| **filter** | How far every card's own filter opens |
| **resonance** | How much the filters ring. At 100 they sing by themselves |
| **drive** | How hard the filters and the mixer are pushed: warm, then growling |
| **volume** | The button makes a sound 2 dB louder, whatever the dials say. This one is for you |

Everything works while it plays, and can be automated.

**New take** puts in another set of cards, with other parts on them. **Double-click** a setting to put it back. Click the white line to hear the sound from there.

Everything is saved inside the project, your sound included, so it still works when the file is gone.

## What makes it analog

A digital unison is eight perfect copies, a bit apart. An old synth is eight machines that were meant to be the same. Unibro simulates what keeps them from it, card by card:

1. **Tolerances.** No two resistors or capacitors are equal. Every card has its own fixed errors in pitch (1 to 6 cents), cutoff, resonance, envelope times, gain and pan.
2. **Drift.** Warming up and cooling down: a slow random wander of pitch and cutoff, on every card by itself.
3. **Oscillators that run on.** A key never resets them, so every note starts differently. And the gates open 0.1 to 1.5 ms late, one card after the other, as a processor that does its round would.
4. **Imperfect waves.** Ramps that bend like the capacitor that makes them, and take a moment to fall back.
5. **A mixer that bends.** The more cards pile up, the more it gives way, and keys that sound together colour each other.
6. **Filters that bend**, before and after the resonance. It blooms when a sound is soft and growls when it's pushed.
7. **One power supply.** Loud chords pull it down a little, under everything at once. And neighbouring cards hear each other, very softly.

How each of these works, with equations, values and measurements: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md). What we based it on: [docs/RESEARCH.md](docs/RESEARCH.md).

It's a model of that kind of synth, not a copy of one: we had no Prophet, Oberheim or Jupiter here to measure.

## How it works

No AI and nothing to download.

1. **Listen** (`Source/core/Listener`). Where are the attacks? Is it a note, a chord or noise, and which one? Does it loop? How bright is it?
2. **Get it ready** (`Source/core/Source`), so eight cards can each read it at their own speed.
3. **Play it on the rack** (`Source/core/Rack`): eight cards per key, one mixer, one supply, at about 192 kHz, sample by sample while you play.
4. **Once in the background** (`Source/core/Take`): for the file you drag out, the picture, and to know how loud it is.

The lines on the right aren't decoration. Each is one card: its height is its tuning, its shape its own waveform.

What it can't do: separate instruments. In a full mix everything gets the unison, drums too. It works best on what you'd put unison on anyway: synths, plucks, pads, strings, vocals.

## Building

CMake 3.22+ and Xcode or Visual Studio 2022. JUCE is downloaded automatically.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
```

The plugins end up in `build/Unibro_artefacts/Release`. Every push also builds and tests them on GitHub Actions; the Mac and Windows installers are under *Artifacts* of each run. They aren't signed yet, so opening one gives a warning: on Windows click *More info → Run anyway*; on a Mac go to *System Settings → Privacy & Security → Open Anyway*.

### Tests

- `UniEngineTest`: measures each of the seven points above in the sound, next to synths, circuits and recordings where the right answer is known. `UniEngineTest filters supply` runs two groups.
- `UniPluginTest <folder>` (configure with `-DUNI_BUILD_SCREENSHOT=ON`): drives the whole plugin (dropping files, pressing the button, MIDI, exporting, saving and reopening, changing everything while it plays) and saves pictures of the window.
- CI also runs [pluginval](https://github.com/Tracktion/pluginval) and Apple's `auval`.
- `UniTool` is the button without the plugin: `UniTool in.wav out.wav voices=8 age=70`.

### The web demo

`web/build.sh demo.html` compiles the same engine to WebAssembly and makes one page of it that works by itself.

## Credits

Built with [JUCE](https://juce.com) (AGPLv3 or a commercial JUCE licence: check its terms before selling this or releasing it closed-source). Fonts: Michroma, Geist and Geist Mono, SIL Open Font License (`Resources/fonts`).
