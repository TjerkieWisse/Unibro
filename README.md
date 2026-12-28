# Unibro

**One button that turns any sound into a unison.**

![Unibro](docs/screenshot.png)

Drop in a synth, a sample or a loop. Press the button. One voice becomes seven, thick and warm like an old analog synth with all its oscillators on one key, and still in time. Press it again and you have exactly the file you dropped.

By FortyVolts. Runs as VST3, Audio Unit (Logic, GarageBand) and as an app, on macOS and Windows.

(Unibro is the working name. It's one line at the top of `CMakeLists.txt`.)

## Using it

1. Put it on an instrument track and drop a sound anywhere on the window: WAV, AIFF, FLAC, MP3 or OGG. From files over a minute it uses the first minute. No sound at hand? Press **Try a saw chord**.
2. Press **UNISON**. It has already listened to your sound, so the number of voices and the detune fit it: more cents for low notes and short sounds, fewer for high notes and chords.
3. Play it with MIDI. A note or chord plays from its own key; anything else plays at its own pitch on C3 (60).
4. Drag the coloured lines into your DAW, or press **Export**, for a stereo 24-bit WAV. If its peaks don't fit in a file, it's turned down until they do.

| | |
|---|---|
| **voices** | 3 to 16. The original is one of them |
| **detune** | How far the outermost voices are from the middle, in cents |
| **width** | 0: everything in the middle. 100: the voices all the way at the sides |
| **blend** | The original against the added voices. At 75 all are about equally loud |
| **analog** | From clean copies (0) to an old synth: oscillators that are never quite in tune, a filter for every voice, and one warm circuit for them all |
| **volume** | The loudness doesn't change when you press the button or turn the others. This one is for you |

**New take** makes the same unison again with other phases and another spacing. **Double-click** a setting to put it back. Click the white line to hear the sound from there.

The lines on the right aren't decoration. Each is one voice: its height is its detune, its shape its own waveform.

Everything is saved inside the project, your sound included, so it still works when the file is gone.

## What makes it analog

Old Moog-style synths are famous for their unison, and not because they're precise. **analog** brings in the four things that make the difference:

- **Three groups.** Each voice of such a synth has three oscillators: one in tune, one a bit above, one a bit below. So the voices come in three bundles, where a supersaw spreads them evenly. You can see it in the lines.
- **Never quite in tune.** Every voice is a few cents out, by its own amount, and out by the same amount again when a key comes back. It hardly drifts. Even at detune 0 the sound keeps moving.
- **A ladder filter each.** 24 dB per octave with a little resonance. No two are set the same, and each opens at the attack and closes at its own pace.
- **One circuit for all.** The whole stack is pushed into it together. Where the voices add up it gives way, so what would be a jump in loudness becomes a change of colour.

At 0 you get the clean unison: brighter, and better for wide, glassy supersaws. For those, turn width and detune up as well.

## Why it isn't a chorus

On a synth, unison is easy: start seven oscillators instead of one. A finished sound has no oscillators any more, only a recording of them. The usual ways around that are a chorus, or copies pitched up and down a little, and those go wrong in four ways:

| Pitched copies | Unibro |
|---|---|
| Start in step, so every note begins with a "laser zap": in our test 9.1 dB louder than it should | Every voice starts somewhere else in its wave: 0.2 dB off. (With analog at 65 the circuit then rounds the attack by 1 to 2.5 dB) |
| Run faster or slower, so loops fall apart | Each voice is turned overtone by overtone inside the original's timing. After 7 seconds it's still in place |
| Smear attacks and drums | Hits and clicks aren't copied at all. They stay in the middle, once |
| Make lows swell and vanish | The lows get no extra voices. They stay in the middle, and the 55 Hz of a bass moves less than 1 dB |

And one thing synths don't do. They pick phases at random, so now and then a note comes out thin. Unibro looks before it plays: it tries up to two hundred line-ups per note and predicts how each will beat. Calculated for 48 notes, the weakest start is 1.9 dB under the original, against 8.5 dB with random phases.

What it can't do: separate instruments. In a full mix every pitched thing gets the unison, and reverb in the recording gets it too. It works best on what you'd put unison on anyway: synths, plucks, pads, strings, vocals.

The research behind it, with sources and measurements, is in [docs/RESEARCH.md](docs/RESEARCH.md).

## How it works

No AI and nothing to download. A two-second note takes about a tenth of a second.

1. **Listen** (`Source/core/Listener`). Where are the attacks? Is it a note, a chord or noise, and which one? Which overtones does it have? Does it loop? What unison suits it?
2. **Cast** (`Source/core/Caster`). Tune the voices in three groups, or spread them the uneven way the Roland JP-8000 does. Share them out over left and right so neither side sounds out of tune, and pick the phases.
3. **Make the voices** (`Source/core/UnisonMaker`). Take apart what's played and what hits. Then turn every overtone of what's played at the speed that a detuned oscillator would, and start afresh at every attack. Every voice goes through its own filter.
4. **Mix** (`Source/engine/Player`). The layers stay separate, so the button, blend and width work instantly, while it plays. The circuit is here too, one for every key.

## Building

CMake 3.22+ and Xcode or Visual Studio 2022. JUCE is downloaded automatically.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
```

The plugins end up in `build/Unibro_artefacts/Release`. Every push also builds and tests them on GitHub Actions; the Mac and Windows installers are under *Artifacts* of each run. They aren't signed yet, so opening one gives a warning: on Windows click *More info → Run anyway*; on a Mac go to *System Settings → Privacy & Security → Open Anyway*.

### Tests

- `UniEngineTest`: compares the engine with synths made in the test, where the right answer is known, a simulated analog stack among them (`tests/AnalogStack.h`). `UniEngineTest timing` runs one group.
- `UniPluginTest <folder>` (configure with `-DUNI_BUILD_SCREENSHOT=ON`): drives the whole plugin (dropping files, pressing the button, MIDI, exporting, saving and reopening, changing everything while it plays) and saves pictures of the window.
- CI also runs [pluginval](https://github.com/Tracktion/pluginval) and Apple's `auval`.
- `UniTool` is the button without the plugin: `UniTool in.wav out.wav voices=9 detune=25`.

### The web demo

`web/build.sh demo.html` compiles the same engine to WebAssembly and makes one page of it that works by itself.

## Credits

Built with [JUCE](https://juce.com) (AGPLv3 or a commercial JUCE licence: check its terms before selling this or releasing it closed-source). Fonts: Michroma, Geist and Geist Mono, SIL Open Font License (`Resources/fonts`).
