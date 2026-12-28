#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "core/Listener.h"

using namespace uni;

namespace
{
constexpr int outlineColumns = 220;
constexpr const char* dialNames[] { "voices", "detune", "width", "age", "cutoff", "resonance", "drive" }; // in the order of uni::Patch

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
    const auto percent = [&] (const char* id, const char* name, float start) { l.add (std::make_unique<Float> (juce::ParameterID (id, 1), name, juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f), start, whole ("%"))); };
    const Patch start;
    l.add (std::make_unique<juce::AudioParameterInt> (juce::ParameterID ("voices", 1), "Voices", 2, Rack::cards, start.voices));
    juce::NormalisableRange<float> cents (0.0f, 100.0f, 0.5f);
    cents.setSkewForCentre (22.0f);
    l.add (std::make_unique<Float> (juce::ParameterID ("detune", 1), "Detune", cents, start.detune,
                                    Attributes().withLabel ("cents").withStringFromValueFunction ([] (float v, int) { return juce::String (v, v < 10.0f && v != std::floor (v) ? 1 : 0); })));
    percent ("width", "Width", 100.0f * start.width);
    percent ("age", "Age", 100.0f * start.age);
    juce::NormalisableRange<float> hz (60.0f, 20000.0f, 1.0f);
    hz.setSkewForCentre (1100.0f);
    l.add (std::make_unique<Float> (juce::ParameterID ("cutoff", 1), "Filter", hz, start.cutoff,
                                    Attributes().withLabel ("Hz").withStringFromValueFunction ([] (float v, int) { return v < 1000.0f ? juce::String (juce::roundToInt (v)) : juce::String (v / 1000.0f, 1) + "k"; })
                                        .withValueFromStringFunction ([] (const juce::String& t) { return t.getFloatValue() * (t.containsIgnoreCase ("k") ? 1000.0f : 1.0f); })));
    percent ("resonance", "Resonance", 100.0f * start.resonance);
    percent ("drive", "Drive", 100.0f * start.drive);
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
    volume = parameters.getRawParameterValue ("volume");
    for (size_t i = 0; i < dials.size(); ++i)
    {
        dials[i] = parameters.getRawParameterValue (dialNames[i]);
        parameters.addParameterListener (dialNames[i], this);
    }
    startTimer (30);
}

UnisonProcessor::~UnisonProcessor()
{
    stopTimer();
    for (auto* id : dialNames) parameters.removeParameterListener (id, this);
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
    // A bounce goes faster than time: then a sound that's still being read has to be ready before it goes on.
    // (Without counting on the timer: some DAWs bounce on the thread that runs it.)
    if (isNonRealtime())
    {
        if (changed.exchange (false)) remake();
        for (int i = 0; i < 6000 && jobs.load() > 0; ++i) juce::Thread::sleep (5);
    }
    player.setUp (on->load() > 0.5f, patch());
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

// (Also called on the audio thread.)
Patch UnisonProcessor::patch() const
{
    const auto part = [this] (size_t i) { return dials[i]->load() / 100.0f; };
    return { juce::roundToInt (dials[0]->load()), dials[1]->load(), part (2), part (3), dials[4]->load(), part (5), part (6) };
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

void UnisonProcessor::useOscillators()
{
    load ("Built-in oscillators", [] { return MediaReader::Result(); }, true);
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
        const juce::ScopedNoDenormals noDenormals;
        auto result = read();
        const auto audio = std::make_shared<Audio> (std::move (result.audio));
        Heard heard;
        std::shared_ptr<const Source> ready;
        juce::MemoryBlock flac;
        float scale = 1.0f;
        if (result.error.isEmpty() && audio->length() == 0)
        {
            ready = Source::oscillators(); // nothing was read, and nothing went wrong: its own
            heard.kind = Heard::Kind::note;
            heard.hz = ready->hz();
            heard.brightHz = 5000.0f;
            result.fileSeconds = ready->length / ready->rate;
        }
        else if (result.error.isEmpty())
        {
            heard = uni::Listener::listen (*audio);
            ready = Source::recording (audio, heard);
            if (ready == nullptr) result.error = "This file is silent";
            else flac = MediaReader::pack (*audio, scale);
        }
        if (ready == nullptr)
        {
            const juce::ScopedLock guard (lock);
            if (mine != file) return;
            view.error = result.error; // (the old sound stays)
            view.loading = false;
            return;
        }
        const auto cards = std::make_shared<const Rack::Deck> (suggest ? 0u : (std::uint32_t) take.load());
        const auto was = ready->own() ? Take::single (*ready, patch(), cards) : *audio;
        {
            const juce::ScopedLock guard (lock);
            if (mine != file) return;
            source = ready;
            deck = cards;
            packed = std::move (flac);
            packedGain = scale;
            view.name = name;
            view.fileSeconds = result.fileSeconds;
            view.shortened = ! ready->own() && result.fileSeconds > MediaReader::maxSeconds + 0.01;
            view.heard = heard;
            view.outline = outlineOf (was);
            suggested.reset();
            if (suggest) suggested = std::make_unique<Patch> (patch().suitedTo (heard));
        }
        if (suggest)
        {
            // The knobs go to what suits this sound. Parameters belong to the message thread, so the take is
            // made with the same values here, without waiting for that.
            take = 0;
            const auto weak = self;
            juce::MessageManager::callAsync ([weak, mine]
            {
                if (weak == nullptr) return;
                Patch p;
                {
                    const juce::ScopedLock guard (weak->lock);
                    if (mine != weak->file || weak->suggested == nullptr) return;
                    p = *weak->suggested;
                }
                weak->set ("detune", p.detune);
                weak->set ("cutoff", p.cutoff);
                const juce::ScopedLock guard (weak->lock);
                if (mine == weak->file) weak->suggested.reset();
            });
        }
        make (mine);
        const juce::ScopedLock guard (lock);
        if (mine == file) view.loading = false;
    });
}

// Plays it once, for the file you drag out, the picture, and to know how loud it is. Runs in the pool.
void UnisonProcessor::make (int mine)
{
    const juce::ScopedNoDenormals noDenormals;
    for (;;)
    {
        auto fresh = std::make_shared<Player::Sound>();
        const int asked = wanted;
        bool longer = false;
        {
            const juce::ScopedLock guard (lock);
            if (mine != file || source == nullptr) return;
            fresh->patch = suggested != nullptr ? *suggested : patch();
            fresh->source = source;
            fresh->file = mine;
            // A note or chord is in tune with your keys; a whole phrase plays as it is on C3.
            if (view.heard.midi >= 0 && view.heard.segments.size() == 1) fresh->root = view.heard.midi;
            longer = view.fileSeconds > 8.0;
        }
        const auto number = (std::uint32_t) take.load();
        fresh->deck = deck->take == number ? deck : std::make_shared<const Rack::Deck> (number);
        const auto now = getView().sound;
        if (now == nullptr || now->source != fresh->source || now->deck != fresh->deck || now->patch != fresh->patch)
        {
            {
                const juce::ScopedLock guard (lock);
                view.making = true;
            }
            // Short sounds are done before you've turned the knob further; long ones start again if you do.
            auto made = std::make_shared<const Take> (Take::record (*fresh->source, fresh->patch, fresh->deck, 2.0f, [&] { return longer && wanted != asked; }));
            const juce::ScopedLock guard (lock);
            view.making = false;
            if (mine != file) return;
            if (made->usable())
            {
                fresh->take = std::move (made);
                deck = fresh->deck;
                view.sound = fresh;
                player.setSound (fresh);
                sendChangeMessage();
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
        if (source == nullptr) return;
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

juce::File UnisonProcessor::writeUnison (const juce::File& target)
{
    const auto sound = getView().sound;
    if (sound == nullptr || ! target.getParentDirectory().createDirectory()) return {};
    // Just turned a knob? Then the take of that isn't there yet, and you get it as it is now all the same.
    const auto now = patch();
    if (sound->patch == now) return MediaReader::writeWav (target, sound->take->audio) ? target : juce::File();
    const juce::ScopedNoDenormals noDenormals;
    return MediaReader::writeWav (target, Take::record (*sound->source, now, sound->deck).audio) ? target : juce::File();
}

juce::File UnisonProcessor::dragFolder()
{
    return juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (juce::String (UNI_PRODUCT_NAME) + " drags");
}

//==============================================================================
// The project keeps the sound itself, so it still works when the file is gone. The take is made again when it
// opens, which gives the same one.
void UnisonProcessor::getStateInformation (juce::MemoryBlock& data)
{
    juce::ValueTree state ("Unison");
    state.setProperty ("format", 2, nullptr);
    state.setProperty ("take", take.load(), nullptr);
    state.appendChild (parameters.copyState(), nullptr);
    {
        const juce::ScopedLock guard (lock);
        if (source != nullptr && source->own()) state.appendChild ({ "oscillators", {} }, nullptr);
        else if (! packed.isEmpty())
            state.appendChild ({ "sound", { { "name", view.name }, { "seconds", view.fileSeconds }, { "gain", packedGain }, { "audio", juce::var (packed) } } }, nullptr);
    }
    juce::MemoryOutputStream stream (data, false);
    state.writeToStream (stream);
}

void UnisonProcessor::setStateInformation (const void* data, int size)
{
    if (data == nullptr || size <= 0) return;
    const auto state = juce::ValueTree::readFromData (data, (size_t) size);
    const int format = state["format"];
    if (! state.hasType ("Unison") || format < 1 || format > 2) return;
    if (auto s = state.getChildWithName (parameters.state.getType()).createCopy(); s.isValid()) parameters.replaceState (s);
    // (Before format 2 there was another engine, with other dials: those get what suits the sound.)
    const bool older = format < 2;
    take = (int) state["take"];
    if (state.getChildWithName ("oscillators").isValid())
    {
        load ("Built-in oscillators", [] { return MediaReader::Result(); }, false);
        return;
    }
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
        }, older);
        return;
    }
    {
        const juce::ScopedLock guard (lock);
        ++file;
        view = {};
        source = nullptr;
        packed.reset();
    }
    player.setSound (nullptr);
    sendChangeMessage();
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new UnisonProcessor(); }
