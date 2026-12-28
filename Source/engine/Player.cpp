#include "Player.h"

namespace
{
constexpr int chunk = 64;
constexpr double maxStep = 16.0; // four octaves up at the same sample rate
constexpr int margin = uni::Interpolator::taps;
} // namespace

void Player::prepare (double sampleRate)
{
    rate = sampleRate;
    for (auto& n : notes) n = {};
    scratch.assign ((size_t) (chunk * maxStep) + 2 * margin + 8, 0.0f);
    rack->prepare (rate);
    bloom = mixOn ? 1.0f : 0.0f;
    playhead = -1.0f;
    previewing = false;
    silent = true;
    waitingPreview = -1.0;
    turn = 0; // (so a bounce is the same every time)
}

void Player::setSound (SoundPtr sound)
{
    {
        const juce::ScopedLock guard (keptLock);
        if (sound != nullptr) kept.push_back (sound);
    }
    const juce::SpinLock::ScopedLockType guard (lock);
    waiting.swap (sound); // (the old one is let go of here, not in the audio thread)
}

void Player::collect()
{
    const juce::ScopedLock guard (keptLock);
    kept.erase (std::remove_if (kept.begin(), kept.end(), [] (auto& s) { return s.use_count() == 1; }), kept.end());
}

// Keys take turns with the cards, so the same key pressed twice is played by others. Except when it still
// sounds: then its own cards, which are still running, take it up again.
int Player::freeSlot (int key)
{
    constexpr int keys = uni::Rack::slots - 1;
    for (int i = 1; i <= keys; ++i)
        if (notes[(size_t) i].active() && notes[(size_t) i].key == key && notes[(size_t) i].sound->source == current->source) return i;
    for (int i = 0; i < keys; ++i)
        if (const int slot = 1 + (turn + i) % keys; ! notes[(size_t) slot].active()) { turn = slot % keys; return slot; }
    // All taken: the one that was let go the longest ago, or else the oldest.
    int best = 1;
    for (int i = 2; i <= keys; ++i)
    {
        const auto &a = notes[(size_t) i], &b = notes[(size_t) best];
        if (a.held != b.held ? ! a.held : a.age < b.age) best = i;
    }
    return best;
}

void Player::begin (int slot, int key, float velocity, double from)
{
    auto& n = notes[(size_t) slot];
    n = {};
    n.sound = current;
    const auto& source = *current->source;
    n.key = key;
    n.velocity = velocity;
    n.held = true;
    n.age = ++clock;
    n.step = juce::jlimit (0.01, maxStep, source.rate / rate * (key < 0 ? 1.0 : std::exp2 ((key - current->root) / 12.0)));
    n.at = juce::jlimit (0.0, 1.0, from) * source.length;
    n.fade = from > 0.0 ? 0.0f : 1.0f; // from the start it begins as it was recorded
    n.fadeStep = (float) (1.0 / (0.004 * rate));
    if (n.own() || mixOn || bloom > 0.0f) rackUp (slot);
}

void Player::rackUp (int slot)
{
    auto& n = notes[(size_t) slot];
    n.racked = true;
    uni::Rack::Press press;
    press.source = n.sound->source.get();
    press.velocity = n.velocity;
    press.from = n.at;
    if (n.key < 0) press.seed = uni::Take::seed; // the Play button gives you exactly what you'd drag out
    else if (n.own()) press.hz = (float) (440.0 * std::exp2 ((n.key - 69) / 12.0));
    press.speed = n.step * rate / n.sound->source->rate;
    rack->begin (slot, press);
}

void Player::release (int slot, double seconds)
{
    auto& n = notes[(size_t) slot];
    n.held = false;
    n.fadeStep = -(float) (1.0 / (seconds * rate));
    if (n.racked) rack->release (slot, n.own() ? std::max (seconds, 0.02) : seconds);
}

void Player::handle (const juce::MidiMessage& m)
{
    constexpr double letGo = 0.12;
    const auto each = [this] (auto&& what) { for (int i = 1; i < uni::Rack::slots; ++i) if (notes[(size_t) i].active() && notes[(size_t) i].key >= 0) what (i, notes[(size_t) i]); };
    if (m.isNoteOn())
    {
        if (current != nullptr) begin (freeSlot (m.getNoteNumber()), m.getNoteNumber(), 0.25f + 0.75f * m.getFloatVelocity(), 0.0);
    }
    else if (m.isNoteOff()) each ([&] (int slot, Note& n) { if (n.held && n.key == m.getNoteNumber()) { if (pedal) n.held = false; else release (slot, letGo); } });
    else if (m.isSustainPedalOn()) pedal = true;
    else if (m.isSustainPedalOff())
    {
        pedal = false;
        each ([&] (int slot, Note& n) { if (! n.held && n.fadeStep >= 0.0f) release (slot, letGo); });
    }
    else if (m.isAllNotesOff() || m.isAllSoundOff()) each ([&] (int slot, Note&) { release (slot, 0.02); });
}

// The recording, untouched.
void Player::playAsItIs (Note& n, float* left, float* right, int samples)
{
    const auto& source = *n.sound->source;
    const int length = source.length;
    if (n.at < length && bloom < 1.0f && (n.fade > 0.0f || n.fadeStep > 0.0f))
    {
        const auto from = (int) std::floor (n.at) - margin / 2, count = (int) std::ceil (samples * n.step) + margin + 2;
        const double start = n.at - from;
        const bool asItIs = n.step == 1.0 && start == std::floor (start);
        float out[chunk];
        for (size_t side = 0; side < 2; ++side)
        {
            const auto& x = source.original->channels[std::min (side, source.original->channels.size() - 1)];
            for (int i = 0; i < count; ++i)
            {
                int at = from + i;
                if (source.loops) at = ((at % length) + length) % length;
                scratch[(size_t) i] = at >= 0 && at < length ? x[(size_t) at] : 0.0f;
            }
            if (asItIs) std::copy_n (scratch.data() + (int) start, samples, out);
            else interpolator.read (scratch.data(), start, n.step, out, samples);
            float fade = n.fade;
            float* to = side == 0 ? left : right;
            for (int i = 0; i < samples; ++i)
            {
                to[i] += (1.0f - bloom) * n.velocity * fade * out[i];
                fade = juce::jlimit (0.0f, 1.0f, fade + n.fadeStep);
            }
        }
    }
    n.fade = juce::jlimit (0.0f, 1.0f, n.fade + (float) samples * n.fadeStep);
    n.at += samples * n.step;
    if (source.loops && n.at >= length) n.at = std::fmod (n.at, (double) length);
}

void Player::render (juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi)
{
    buffer.clear();
    {
        const juce::SpinLock::ScopedTryLockType guard (lock);
        if (guard.isLocked() && waiting != current)
        {
            const bool same = waiting != nullptr && current != nullptr && waiting->source == current->source;
            if (! same)
                for (int i = 0; i < uni::Rack::slots; ++i)
                    if (notes[(size_t) i].active()) { release (i, 0.02); notes[(size_t) i].key = -2; }
            if (waiting != nullptr && (current == nullptr || waiting->deck != current->deck)) rack->setDeck (waiting->deck);
            current = waiting; // (the old one is still in `kept`, so nothing is freed here)
        }
    }
    rack->setPatch (patch, silent);
    rack->setStack (mixOn, silent);
    if (silent)
    {
        // Settings glide while something plays. In silence there's nothing to glide.
        bloom = mixOn ? 1.0f : 0.0f;
        if (current != nullptr) trim = current->take->trim;
    }
    if (const int command = previewCommand.exchange (0); command != 0)
    {
        if (notes[0].active()) { release (0, 0.01); notes[0].key = -2; }
        waitingPreview = command == 1 ? previewFrom.load() : -1.0;
    }

    auto* left = buffer.getWritePointer (0);
    auto* right = buffer.getWritePointer (std::min (1, buffer.getNumChannels() - 1));
    float other[chunk], cards[2][chunk];
    const bool mono = left == right;
    auto next = midi.cbegin();
    const int total = buffer.getNumSamples();
    for (int done = 0; done < total;)
    {
        while (next != midi.cend() && (*next).samplePosition <= done) { handle ((*next).getMessage()); ++next; }
        int samples = std::min (chunk, total - done);
        if (next != midi.cend()) samples = std::min (samples, std::max (1, (*next).samplePosition - done));
        if (waitingPreview >= 0.0 && ! notes[0].active())
        {
            if (current != nullptr) begin (0, -1, 1.0f, waitingPreview);
            waitingPreview = -1.0;
        }

        const float ease = 1.0f - (float) std::exp (-samples / (0.02 * rate)), target = mixOn ? 1.0f : 0.0f, before = bloom;
        bloom += (target - bloom) * ease;
        if (std::abs (bloom - target) < 1.0e-3f) bloom = target;
        if (current != nullptr) trim += (current->take->trim - trim) * ease;
        // Pressed in mid-note: the cards come in where the recording is now. And they stop when they're out of it.
        for (int i = 0; i < uni::Rack::slots; ++i)
            if (auto& n = notes[(size_t) i]; n.active() && ! n.own())
            {
                if (! n.racked && mixOn && n.fadeStep >= 0.0f) rackUp (i);
                else if (n.racked && bloom == 0.0f) { rack->release (i, 0.005); n.racked = false; }
            }

        float* l = left + done;
        float* r = right + done;
        if (mono) { r = other; std::fill_n (other, samples, 0.0f); }
        bool own = false;
        for (auto& n : notes) if (n.active()) { if (n.own()) own = true; else playAsItIs (n, l, r, samples); }
        if (! rack->quiet())
        {
            rack->render (cards[0], cards[1], samples);
            // (Own oscillators only play on the cards: one of them, or all.)
            const float a = own ? 1.0f + (trim - 1.0f) * before : trim * before, b = own ? 1.0f + (trim - 1.0f) * bloom : trim * bloom;
            for (int i = 0; i < samples; ++i)
            {
                const float g = a + (b - a) * (float) i / (float) samples;
                l[i] += g * cards[0][i];
                r[i] += g * cards[1][i];
            }
        }
        for (int i = 0; i < uni::Rack::slots; ++i)
            if (auto& n = notes[(size_t) i]; n.active())
            {
                const bool over = n.own() || n.at >= n.sound->source->length || (n.fadeStep < 0.0f && n.fade <= 0.0f);
                if (over && ! (n.racked && rack->sounding (i))) n = {};
            }
        if (mono) for (int i = 0; i < samples; ++i) l[i] = 0.5f * (l[i] + other[i]);
        done += samples;
    }
    for (; next != midi.cend(); ++next) handle ((*next).getMessage());
    if (const float top = buffer.getMagnitude (0, total); top > level) level = top;

    int newest = -1;
    bool preview = waitingPreview >= 0.0, any = preview;
    for (int i = 0; i < uni::Rack::slots; ++i)
    {
        const auto& n = notes[(size_t) i];
        if (! n.active()) continue;
        any = true;
        if (n.key == -2) continue;
        if (newest < 0 || n.age > notes[(size_t) newest].age) newest = i;
        preview = preview || n.key == -1;
    }
    silent = ! any && rack->quiet();
    previewing = preview;
    if (newest < 0) playhead = preview ? 0.0f : -1.0f;
    else
    {
        const auto& n = notes[(size_t) newest];
        playhead = n.own() && n.key >= 0 ? 0.0f : juce::jlimit (0.0f, 1.0f, (float) ((n.own() ? rack->position (newest) : n.at) / n.sound->source->length));
    }
}
