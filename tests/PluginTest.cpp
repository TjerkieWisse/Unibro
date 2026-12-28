// Drives the whole plugin the way a person and a DAW would, and saves pictures of its window.
#include "Drums.h"
#include "PluginEditor.h"

#include <iostream>

namespace
{
int failures = 0;
void check (bool good, const juce::String& what)
{
    std::cout << (good ? "ok    " : "FAIL  ") << what << std::endl;
    if (! good) ++failures;
}
void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
void settle (UnisonProcessor& p)
{
    for (int i = 0; i < 400; ++i)
    {
        pump (20);
        if (! p.isBusy()) { pump (80); if (! p.isBusy()) return; }
    }
}
void snap (juce::Component& c, const juce::File& file)
{
    const auto image = c.createComponentSnapshot (c.getLocalBounds(), true, 2.0f);
    file.deleteFile();
    juce::FileOutputStream stream (file);
    juce::PNGImageFormat().writeImageToStream (image, stream);
}
float difference (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    float most = 0.0f;
    for (int c = 0; c < a.getNumChannels(); ++c) for (int i = 0; i < std::min (a.getNumSamples(), b.getNumSamples()); ++i) most = std::max (most, std::abs (a.getSample (c, i) - b.getSample (c, i)));
    return most;
}
void set (UnisonProcessor& p, const char* id, float value)
{
    auto* parameter = p.parameters.getParameter (id);
    parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
}
juce::Component* button (juce::Component& parent, const juce::String& text)
{
    for (auto* c : parent.getChildren()) if (auto* b = dynamic_cast<juce::TextButton*> (c); b != nullptr && b->getButtonText() == text) return b;
    return nullptr;
}

constexpr double rate = 48000.0;
constexpr int block = 512;

// Plays a note and gives back what comes out.
juce::AudioBuffer<float> listen (UnisonProcessor& p, int key, double seconds, double held = 100.0)
{
    const int total = (int) (seconds * rate);
    juce::AudioBuffer<float> all (2, total + block), buffer (2, block);
    all.clear();
    for (int at = 0; at < total; at += block)
    {
        juce::MidiBuffer midi;
        if (at == 0) midi.addEvent (juce::MidiMessage::noteOn (1, key, 1.0f), 0);
        if (const int off = (int) (held * rate); off >= at && off < at + block) midi.addEvent (juce::MidiMessage::noteOff (1, key), off - at);
        p.processBlock (buffer, midi);
        for (int c = 0; c < 2; ++c) all.copyFrom (c, at, buffer, c, 0, block);
    }
    return all;
}

void run (const juce::File& out)
{
    out.createDirectory();
    const auto sounds = out.getChildFile ("sounds");
    sounds.createDirectory();
    const auto noteFile = sounds.getChildFile ("Saw A2.wav"), beatFile = sounds.getChildFile ("Arp with drums.wav"), wrongFile = sounds.getChildFile ("not a sound.wav");
    MediaReader::writeWav (noteFile, synth::play ({ { 220.0, 0.0, 1.6 } }, 2.0, rate));
    {
        std::vector<synth::Note> notes;
        for (int i = 0; i < 16; ++i) { synth::Note n { std::array<double, 4> { 220.0, 261.63, 329.63, 523.25 }[(size_t) i % 4], i * 0.25, 0.18 }; n.release = 0.04; notes.push_back (n); }
        auto beat = synth::play (notes, 4.0, 44100.0);
        uni::Random random (3);
        for (int i = 0; i < 8; ++i) { synth::addKick (beat.channels[0], 44100, i * 0.5); if (i % 2 == 1) synth::addSnare (beat.channels[0], 44100, i * 0.5, random); }
        MediaReader::writeWav (beatFile, beat);
    }
    wrongFile.replaceWithText ("hello");

    auto p = std::make_unique<UnisonProcessor>();
    p->setPlayConfigDetails (0, 2, rate, block);
    p->prepareToPlay (rate, block);
    std::unique_ptr<juce::AudioProcessorEditor> window (p->createEditor());
    auto& editor = dynamic_cast<UnisonEditor&> (*window);
    pump (200);
    snap (editor, out.getChildFile ("1-empty.png"));
    check (listen (*p, 60, 0.2).getMagnitude (0, block) == 0.0f, "silent without a sound");

    check (! editor.isInterestedInFileDrag ({ out.getFullPathName() }) && editor.isInterestedInFileDrag ({ noteFile.getFullPathName() }), "takes sounds, not folders");
    editor.fileDragEnter ({ noteFile.getFullPathName() }, 100, 100);
    pump (60);
    snap (editor, out.getChildFile ("2-dropping.png"));
    editor.filesDropped ({ noteFile.getFullPathName() }, 100, 100);
    settle (*p);
    auto v = p->getView();
    check (v.sound != nullptr && v.name == "Saw A2", "a dropped file is loaded");
    check (v.heard.kind == uni::Heard::Kind::note && v.heard.midi == 57, "it hears an A3");
    check (v.sound != nullptr && std::abs (v.heard.detune - p->parameters.getRawParameterValue ("detune")->load()) < 0.01f, "Detune goes to what suits it");
    pump (700);
    snap (editor, out.getChildFile ("3-loaded.png"));

    // Off: what comes out is the file.
    set (*p, "volume", 0.0f);
    const auto off = listen (*p, 57, 1.9);
    const auto original = MediaReader::read (noteFile).audio;
    float worst = 0.0f;
    for (int i = 0; i < 80000; ++i) worst = std::max ({ worst, std::abs (off.getSample (0, i) - original.channels[0][(size_t) i]), std::abs (off.getSample (1, i) - original.channels[0][(size_t) i]) });
    check (worst < 1.0e-6f, "with the button off, its own key plays the file as it is");

    // The button.
    juce::AudioBuffer<float> buffer (2, block);
    juce::MidiBuffer none;
    for (int i = 0; i < 300; ++i) p->processBlock (buffer, none); // (the last note rings out)
    editor.press();
    check (p->parameters.getRawParameterValue ("unison")->load() > 0.5f, "a press switches it on");
    float heard = 0.0f, side = 0.0f;
    for (int i = 0; i < 60; ++i)
    {
        p->processBlock (buffer, none);
        heard = std::max (heard, buffer.getMagnitude (0, block));
        for (int j = 0; j < block; ++j) side = std::max (side, std::abs (buffer.getSample (0, j) - buffer.getSample (1, j)));
        pump (10);
    }
    check (heard > 0.05f && side > 0.05f, "...and plays it, in stereo");
    snap (editor, out.getChildFile ("4-unison.png"));
    for (int i = 0; i < 300; ++i) p->processBlock (buffer, none);
    const auto file = p->writeUnison (out.getChildFile ("sounds").getChildFile (p->unisonFileName()));
    check (file.existsAsFile() && MediaReader::read (file).audio.length() == original.length(), "writes " + file.getFileName() + ", just as long");
    p->prepareToPlay (rate, block); // (from here on the first key gets the first press again)
    const auto on = listen (*p, 57, 1.9);
    const auto written = MediaReader::read (file).audio;
    worst = 0.0f;
    for (int i = 0; i < 80000; ++i) worst = std::max (worst, std::abs (on.getSample (1, i) - written.channels[1][(size_t) i]));
    check (worst < 1.0e-4f, "the file is what you hear");
    check (p->getView().sound->again.size() == 3, "a short sound gets three more presses");
    float alike = 1.0f, louder = 0.0f;
    for (int i = 0; i < 3; ++i)
    {
        const auto next = listen (*p, 57, 1.9);
        alike = std::min (alike, difference (on, next));
        louder = std::max (louder, std::abs (juce::Decibels::gainToDecibels (next.getRMSLevel (0, 0, 80000) / on.getRMSLevel (0, 0, 80000))));
    }
    check (alike > 0.05f && louder < 1.5f, "the same key sounds different every time, and as loud (" + juce::String (louder, 2) + " dB)");
    check (difference (on, listen (*p, 57, 1.9)) < 1.0e-6f, "...and after four times it starts over");

    // In key: an octave higher is half as long.
    const auto high = listen (*p, 69, 1.9);
    check (high.getMagnitude (0, 0, 40000) > 0.05f && high.getMagnitude (0, 60000, 20000) < 0.01f, "an octave up on the keys");

    // Turning knobs while it plays.
    auto before = p->getView().sound;
    float top = 0.0f;
    bool finite = true;
    float last = 0.0f, jump = 0.0f;
    juce::MidiBuffer down;
    down.addEvent (juce::MidiMessage::noteOn (1, 57, 1.0f), 0);
    p->processBlock (buffer, down);
    for (int i = 0; i < 400; ++i)
    {
        juce::MidiBuffer midi;
        if (i % 40 == 0) midi.addEvent (juce::MidiMessage::noteOn (1, 45 + i % 30, 0.6f), i % block);
        if (i % 40 == 30) midi.addEvent (juce::MidiMessage::noteOff (1, 45 + (i - 30) % 30), 3);
        if (i % 10 == 0) set (*p, "detune", (float) (i % 100));
        if (i % 50 == 0) set (*p, "voices", (float) (3 + i % 13));
        if (i % 30 == 0) p->newTake();
        if (i % 25 == 0) set (*p, "unison", (float) (i / 25 % 2));
        p->processBlock (buffer, midi);
        top = std::max (top, buffer.getMagnitude (0, block));
        for (int j = 0; j < block; ++j) { const float s = buffer.getSample (0, j); finite = finite && std::isfinite (s); jump = std::max (jump, std::abs (s - last)); last = s; }
        pump (3);
    }
    settle (*p);
    check (finite && top < 4.0f, "plays on while everything is changed (peak " + juce::String (top, 2) + ")");
    check (p->getView().sound != before, "new voices were made");
    for (int i = 0; i < 400; ++i) p->processBlock (buffer, none);

    // Save and reopen, with the file gone.
    set (*p, "unison", 1.0f);
    set (*p, "detune", 24.0f);
    set (*p, "voices", 9.0f);
    p->newTake();
    settle (*p);
    for (int i = 0; i < 10; ++i) p->processBlock (buffer, none);
    p->prepareToPlay (rate, block);
    const auto then = listen (*p, 57, 1.5);
    juce::MemoryBlock state;
    p->getStateInformation (state);
    noteFile.deleteFile();
    auto q = std::make_unique<UnisonProcessor>();
    q->setPlayConfigDetails (0, 2, rate, block);
    q->prepareToPlay (rate, block);
    q->setStateInformation (state.getData(), (int) state.getSize());
    q->setNonRealtime (true); // a bounce right after opening has to wait for the voices, not skip them
    const auto now = listen (*q, 57, 1.5);
    check (now.getMagnitude (0, block * 8) > 0.05f && difference (then, now) < 1.0e-4f, "a reopened project sounds the same (" + juce::String (difference (then, now), 6) + "), " + juce::String ((int) state.getSize() / 1024) + " KB");
    settle (*q);
    check (q->getView().name == "Saw A2" && q->getView().sound->stems->voices.size() == 8, "...and looks the same");
    check (q->parameters.getRawParameterValue ("analog")->load() == 65.0f, "...with Analog where it was");
    // A project from before there was an Analog dial.
    auto old = juce::ValueTree::readFromData (state.getData(), state.getSize());
    auto dials = old.getChildWithName ("settings");
    dials.removeChild (dials.getChildWithProperty ("id", "analog"), nullptr);
    juce::MemoryOutputStream older;
    old.writeToStream (older);
    q->setStateInformation (older.getData(), (int) older.getDataSize());
    settle (*q);
    check (q->parameters.getRawParameterValue ("analog")->load() == 0.0f && q->getView().sound->stems->drive == 0.0f && q->getView().sound->again.empty(), "an older project stays as clean as it was");
    q->setStateInformation ("rubbish", 7);
    juce::MemoryBlock half (state.getData(), state.getSize() / 2);
    q->setStateInformation (half.getData(), (int) half.getSize());
    settle (*q);
    check (true, "survives a damaged project");
    q.reset();

    // Something else, and something that isn't a sound.
    editor.filesDropped ({ wrongFile.getFullPathName() }, 1, 1);
    settle (*p);
    check (p->getView().error.isNotEmpty() && p->getView().sound != nullptr, "says what's wrong with a bad file, and keeps the old sound");
    pump (400);
    snap (editor, out.getChildFile ("5-error.png"));
    editor.filesDropped ({ beatFile.getFullPathName() }, 1, 1);
    settle (*p);
    check (p->getView().error.isEmpty() && p->getView().heard.segments.size() == 16, "a loop with drums: " + juce::String ((int) p->getView().heard.segments.size()) + " hits");
    p->player.startPreview();
    for (int i = 0; i < 90; ++i) { p->processBlock (buffer, none); pump (12); }
    snap (editor, out.getChildFile ("6-loop.png"));

    p->loadExample();
    settle (*p);
    check (p->getView().heard.kind == uni::Heard::Kind::chord, "the example is a chord on " + juce::MidiMessage::getMidiNoteName (p->getView().heard.midi, true, true, 3));
    set (*p, "voices", 7.0f);
    set (*p, "volume", -6.0f);
    settle (*p);
    p->player.startPreview();
    for (int i = 0; i < 80; ++i) { p->processBlock (buffer, none); pump (12); }
    snap (editor, out.getChildFile ("7-chord.png"));
    set (*p, "voices", 16.0f);
    set (*p, "detune", 60.0f);
    settle (*p);
    p->player.startPreview();
    for (int i = 0; i < 100; ++i) { p->processBlock (buffer, none); pump (12); }
    snap (editor, out.getChildFile ("8-sixteen.png"));
    {
        // It has to move smoothly, so a picture has to be ready well before the screen asks for the next one.
        // (At twice the size, as on most Macs. GitHub's machines are slower than anyone's own.)
        const double start = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < 20; ++i) editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f);
        const double each = (juce::Time::getMillisecondCounterHiRes() - start) / 20.0;
        check (each < 60.0, "the busiest picture takes " + juce::String (each, 1) + " ms to draw");
    }
    check (button (editor, "Export") != nullptr && button (editor, "Export")->isEnabled(), "Export is there");

    // Closing in the middle of things.
    p->loadFile (beatFile);
    pump (5);
    window.reset();
    p.reset();
    check (true, "closes while loading");
}
} // namespace

int main (int argc, char* argv[])
{
    if (argc < 2)
    {
        std::cout << "Usage: UniPluginTest <folder for the pictures>\n";
        return 2;
    }
    const juce::ScopedJuceInitialiser_GUI gui;
    // On a Mac, parts of a closed window live on until this pool is emptied, which has to be before JUCE
    // shuts down. (A DAW empties one after every event.)
    JUCE_AUTORELEASEPOOL
    {
        run (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[1])));
    }
    std::cout << (failures == 0 ? "All plugin checks passed\n" : juce::String (failures) + " checks FAILED\n") << std::flush;
    return failures == 0 ? 0 : 1;
}
