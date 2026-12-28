#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "core/Listener.h"
#include "core/Synth.h"

using namespace uni;

namespace
{
constexpr int outlineColumns = 220;
constexpr int extraPresses = 3; // so a key sounds the same again after four times

std::vector<float> outlineOf (const Audio& a)
{
    std::vector<float> o (outlineColumns, 0.0f);
    const auto n = (size_t) a.length();
    for (size_t i = 0; i < n; ++i)
    {
        float s = 0.0f;
        for (auto& c : a.channels) s += c[i] / (float) a.width();
        if (auto& column = o[i * o.size() / n]; std::abs (s) > std::abs (column)) column = s;
    }
    return o;
}
} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout UnisonProcessor::layout()
{
    using Float = juce::AudioParameterFloat;
    using Attributes = juce::AudioParameterFloatAttributes;
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    const auto whole = [] (juce::String unit) { return Attributes().withLabel (unit).withStringFromValueFunction ([] (float v, int) { return juce::String (juce::roundToInt (v)); }); };
    l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID ("unison", 1), "Unison", false));
    l.add (std::make_unique<juce::AudioParameterInt> (juce::ParameterID ("voices", 1), "Voices", 3, 16, 7));
    juce::NormalisableRange<float> cents (0.0f, 100.0f, 0.5f);
    cents.setSkewForCentre (22.0f);
    l.add (std::make_unique<Float> (juce::ParameterID ("detune", 1), "Detune", cents, 18.0f,
                                    Attributes().withLabel ("cents").withStringFromValueFunction ([] (float v, int) { return juce::String (v, v < 10.0f && v != std::floor (v) ? 1 : 0); })));
    l.add (std::make_unique<Float> (juce::ParameterID ("width", 1), "Width", juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f), 45.0f, whole ("%")));
    l.add (std::make_unique<Float> (juce::ParameterID ("blend", 1), "Blend", juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f), 75.0f, whole ("%")));
    l.add (std::make_unique<Float> (juce::ParameterID ("analog", 1), "Analog", juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f), 65.0f, whole ("%")));
    l.add (std::make_unique<Float> (juce::ParameterID ("volume", 1), "Volume", juce::NormalisableRange<float> (-48.0f, 6.0f, 0.1f, 2.0f), -6.0f,
                                    Attributes().withLabel ("dB").withStringFromValueFunction ([] (float v, int) { return juce::String (v, 1); })));
    return l;
}

UnisonProcessor::UnisonProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, "settings", layout())
{
    self = this;
    on = parameters.getRawParameterValue ("unison");
    blend = parameters.getRawParameterValue ("blend");
    width = parameters.getRawParameterValue ("width");
    volume = parameters.getRawParameterValue ("volume");
    for (auto* id : { "voices", "detune", "analog" }) parameters.addParameterListener (id, this);
    startTimer (30);
}

UnisonProcessor::~UnisonProcessor()
{
    stopTimer();
    for (auto* id : { "voices", "detune", "analog" }) parameters.removeParameterListener (id, this);
    ++wanted;
    {
        const juce::ScopedLock guard (lock);
        ++file;
    }
    pool.removeAllJobs (true, 30000);
}

bool UnisonProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo() || l.getMainOutputChannelSet() == juce::AudioChannelSet::mono();
}

void UnisonProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const juce::ScopedNoDenormals noDenormals;
    // A bounce goes faster than time: then the voices have to be ready before it goes on. (Without counting
    // on the timer: some DAWs bounce on the thread that runs it.)
    if (isNonRealtime())
    {
        if (changed.exchange (false)) remake();
        for (int i = 0; i < 6000 && jobs.load() > 0; ++i) juce::Thread::sleep (5);
    }
    player.setMix (on->load() > 0.5f, blend->load() / 100.0f, width->load() / 100.0f);
    if (player.isSilent()) gain.setCurrentAndTargetValue (volumeGain());
    player.render (buffer, midi);
    gain.setTargetValue (volumeGain());
    gain.applyGain (buffer, buffer.getNumSamples());
}

juce::AudioProcessorEditor* UnisonProcessor::createEditor() { return new UnisonEditor (*this); }

//==============================================================================
UnisonProcessor::View UnisonProcessor::getView() const
{
    const juce::ScopedLock guard (lock);
    return view;
}

Settings UnisonProcessor::settings() const
{
    Settings s;
    s.voices = juce::roundToInt (parameters.getRawParameterValue ("voices")->load());
    s.detune = parameters.getRawParameterValue ("detune")->load();
    s.analog = parameters.getRawParameterValue ("analog")->load() / 100.0f;
    s.take = take;
    return s;
}

void UnisonProcessor::set (const char* id, float value)
{
    if (auto* p = parameters.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (value));
        p->endChangeGesture();
    }
}

void UnisonProcessor::loadFile (const juce::File& f)
{
    load (f.getFileNameWithoutExtension(), [f] { return MediaReader::read (f); }, true);
}

void UnisonProcessor::loadExample()
{
    load ("Saw chord", [] { MediaReader::Result r; r.audio = synth::example(); r.fileSeconds = r.audio.length() / r.audio.rate; return r; }, true);
}

void UnisonProcessor::load (juce::String name, Reader read, bool suggest)
{
    int mine = 0;
    {
        const juce::ScopedLock guard (lock);
        mine = ++file;
        view.loading = true;
        view.error = {};
    }
    ++wanted;
    ++jobs;
    sendChangeMessage();
    pool.addJob ([this, name, read, mine, suggest]
    {
        const juce::ScopeGuard done { [this] { --jobs; sendChangeMessage(); } };
        const auto stale = [this, mine] { const juce::ScopedLock guard (lock); return mine != file; };
        if (stale()) return; // another file was dropped before this one's turn came
        auto result = read();
        const auto audio = std::make_shared<Audio> (std::move (result.audio));
        Heard heard;
        std::shared_ptr<const UnisonMaker::Prepared> ready;
        if (result.error.isEmpty())
        {
            heard = uni::Listener::listen (*audio);
            ready = UnisonMaker::prepare (audio, heard);
            if (ready == nullptr) result.error = "This file is silent";
        }
        if (ready == nullptr)
        {
            const juce::ScopedLock guard (lock);
            if (mine != file) return;
            view.error = result.error; // (the old sound stays)
            view.loading = false;
            return;
        }
        float scale = 1.0f;
        auto flac = MediaReader::pack (*audio, scale);
        {
            const juce::ScopedLock guard (lock);
            if (mine != file) return;
            prepared = ready;
            packed = std::move (flac);
            packedGain = scale;
            view.name = name;
            view.fileSeconds = result.fileSeconds;
            view.shortened = result.fileSeconds > MediaReader::maxSeconds + 0.01;
            view.heard = heard;
            view.outline = outlineOf (*audio);
        }
        if (suggest)
        {
            // The knobs go to what suits this sound. Parameters belong to the message thread, so the voices
            // are made with the same values here, without waiting for that.
            take = 0;
            auto s = settings();
            s.voices = heard.voices;
            s.detune = heard.detune;
            const auto weak = self;
            juce::MessageManager::callAsync ([weak, heard, mine]
            {
                if (weak == nullptr) return;
                {
                    const juce::ScopedLock guard (weak->lock);
                    if (mine != weak->file) return;
                }
                weak->set ("voices", (float) heard.voices);
                weak->set ("detune", heard.detune);
            });
            const juce::ScopedLock guard (lock);
            made = s;
            made.voices = -s.voices; // (marks it as asked for, but not made yet)
        }
        make (mine);
        const juce::ScopedLock guard (lock);
        if (mine == file) view.loading = false;
    });
}

// Runs in the pool.
void UnisonProcessor::make (int mine)
{
    for (;;)
    {
        std::shared_ptr<const UnisonMaker::Prepared> source;
        Player::SoundPtr sound;
        Settings s = settings();
        const int asked = wanted;
        bool longer = false;
        {
            const juce::ScopedLock guard (lock);
            if (mine != file || prepared == nullptr) return;
            source = prepared;
            longer = view.fileSeconds > 8.0;
            if (made.voices < 0) { s = made; s.voices = -made.voices; }
            else if (made == s && view.sound != nullptr && view.sound->file == mine) sound = view.sound;
            view.making = sound == nullptr;
        }
        if (sound == nullptr)
        {
            // Short sounds are done before you've turned the knob further; long ones start again if you do.
            auto stems = std::make_shared<const Stems> (UnisonMaker::make (*source, s, [&] { return longer && wanted != asked; }));
            const juce::ScopedLock guard (lock);
            view.making = false;
            if (mine != file) return;
            if (stems->usable())
            {
                auto fresh = std::make_shared<Player::Sound>();
                fresh->stems = std::move (stems);
                fresh->loops = view.heard.loops;
                fresh->file = mine;
                // A note or chord is in tune with your keys; a whole phrase plays as it is on C3.
                if (view.heard.midi >= 0 && view.heard.segments.size() == 1) fresh->root = view.heard.midi;
                made = s;
                sound = view.sound = fresh;
                player.setSound (fresh);
                sendChangeMessage();
            }
        }
        // What you'd play on keys gets a few more presses, while you can already hear the first.
        if (sound != nullptr && sound->again.empty() && s.analog > 0.0f && ! longer)
        {
            auto more = std::make_shared<Player::Sound> (*sound);
            for (s.press = 1; s.press <= extraPresses && wanted == asked; ++s.press)
            {
                auto press = std::make_shared<const Stems> (UnisonMaker::make (*source, s, [&] { return wanted != asked; }));
                if (press->usable()) more->again.push_back (std::move (press));
            }
            const juce::ScopedLock guard (lock);
            if (mine != file) return;
            if ((int) more->again.size() == extraPresses)
            {
                view.sound = more;
                player.setSound (more);
            }
        }
        if (wanted == asked) return;
    }
}

void UnisonProcessor::remake()
{
    int mine = 0;
    {
        const juce::ScopedLock guard (lock);
        if (prepared == nullptr) return;
        mine = file;
    }
    ++wanted;
    if (jobs.load() > 1) return; // one that hasn't started yet will see the new settings
    ++jobs;
    pool.addJob ([this, mine]
    {
        const juce::ScopeGuard done { [this] { --jobs; sendChangeMessage(); } };
        make (mine);
    });
}

void UnisonProcessor::newTake()
{
    ++take;
    remake();
}

//==============================================================================
juce::String UnisonProcessor::unisonFileName() const { return juce::File::createLegalFileName (getView().name.substring (0, 80) + " Unison") + ".wav"; }

juce::File UnisonProcessor::writeUnison (const juce::File& target) const
{
    const auto v = getView();
    if (v.sound == nullptr || ! target.getParentDirectory().createDirectory()) return {};
    const auto mix = mixDown (*v.sound->stems, balance (*v.sound->stems, blend->load() / 100.0f, width->load() / 100.0f));
    return MediaReader::writeWav (target, mix) ? target : juce::File();
}

juce::File UnisonProcessor::dragFolder()
{
    return juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (juce::String (UNI_PRODUCT_NAME) + " drags");
}

//==============================================================================
// The project keeps the sound itself, so it still works when the file is gone. The voices are made again
// when it opens, which gives the same ones.
void UnisonProcessor::getStateInformation (juce::MemoryBlock& data)
{
    juce::ValueTree state ("Unison");
    state.setProperty ("format", 1, nullptr);
    state.setProperty ("take", take.load(), nullptr);
    state.appendChild (parameters.copyState(), nullptr);
    {
        const juce::ScopedLock guard (lock);
        if (! packed.isEmpty())
            state.appendChild ({ "sound", { { "name", view.name }, { "seconds", view.fileSeconds }, { "gain", packedGain }, { "audio", juce::var (packed) } } }, nullptr);
    }
    juce::MemoryOutputStream stream (data, false);
    state.writeToStream (stream);
}

void UnisonProcessor::setStateInformation (const void* data, int size)
{
    if (data == nullptr || size <= 0) return;
    const auto state = juce::ValueTree::readFromData (data, (size_t) size);
    if (! state.hasType ("Unison") || (int) state["format"] != 1) return;
    if (auto s = state.getChildWithName (parameters.state.getType()).createCopy(); s.isValid())
    {
        // From before there was an Analog dial: that project goes on sounding as clean as it did.
        if (! s.getChildWithProperty ("id", "analog").isValid()) s.appendChild ({ "PARAM", { { "id", "analog" }, { "value", 0.0f } } }, nullptr);
        parameters.replaceState (s);
    }
    take = (int) state["take"];
    const auto sound = state.getChildWithName ("sound");
    if (const auto* audio = sound["audio"].getBinaryData())
    {
        load (sound["name"].toString(), [block = *audio, scale = (float) sound["gain"], seconds = (double) sound["seconds"]]
        {
            MediaReader::Result r;
            r.audio = MediaReader::unpack (block, scale);
            r.fileSeconds = seconds;
            if (r.audio.length() == 0) r.error = "The sound in this project is damaged";
            return r;
        }, false);
        return;
    }
    {
        const juce::ScopedLock guard (lock);
        ++file;
        view = {};
        prepared = nullptr;
        packed.reset();
    }
    player.setSound (nullptr);
    sendChangeMessage();
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new UnisonProcessor(); }
