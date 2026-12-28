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
    for (auto& s : scratch) s.assign ((size_t) (chunk * maxStep) + 2 * margin + 8, 0.0f);
    bloom = bloomBefore = mixOn ? 1.0f : 0.0f;
    blend = mixBlend;
    width = mixWidth;
    playhead = -1.0f;
    previewing = false;
    silent = true;
    presses = 0; // (so a bounce is the same every time)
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

Player::Note& Player::freeNote()
{
    Note* oldest = &notes[0];
    for (auto& n : notes)
    {
        if (! n.active()) return n;
        if (n.age < oldest->age) oldest = &n;
    }
    return *oldest;
}

void Player::begin (int key, float velocity, double from)
{
    if (current == nullptr) return;
    auto& n = freeNote();
    n = {};
    n.sound = current;
    n.stems = current->stems.get();
    if (key >= 0)
        if (const size_t turn = presses++ % (current->again.size() + 1); turn > 0) n.stems = current->again[turn - 1].get();
    n.key = key;
    n.velocity = velocity;
    n.held = true;
    n.age = ++clock;
    n.step = juce::jlimit (0.01, maxStep, current->stems->original->rate / rate * (key < 0 ? 1.0 : std::exp2 ((key - current->root) / 12.0)));
    n.at = juce::jlimit (0.0, 1.0, from) * current->stems->original->length();
    n.fade = from > 0.0 ? 0.0f : 1.0f; // from the start it begins as it was recorded
    n.fadeStep = (float) (1.0 / (0.004 * rate));
}

void Player::release (Note& n, double seconds)
{
    n.held = false;
    n.fadeStep = -(float) (1.0 / (seconds * rate));
}

void Player::handle (const juce::MidiMessage& m)
{
    if (m.isNoteOn()) begin (m.getNoteNumber(), 0.25f + 0.75f * m.getFloatVelocity(), 0.0);
    else if (m.isNoteOff())
    {
        for (auto& n : notes)
            if (n.active() && n.held && n.key == m.getNoteNumber()) { if (pedal) n.held = false; else release (n, 0.12); }
    }
    else if (m.isSustainPedalOn()) pedal = true;
    else if (m.isSustainPedalOff())
    {
        pedal = false;
        for (auto& n : notes) if (n.active() && n.key >= 0 && ! n.held && n.fadeStep >= 0.0f) release (n, 0.12);
    }
    else if (m.isAllNotesOff() || m.isAllSoundOff())
        for (auto& n : notes) if (n.active() && n.key >= 0) release (n, 0.02);
}

void Player::play (Note& n, float* left, float* right, int samples)
{
    const auto& s = *n.stems;
    const int length = s.original->length();
    // Mixed first, at the sound's own speed, and then read at the note's.
    const auto from = (int) std::floor (n.at) - margin / 2, count = (int) std::ceil (samples * n.step) + margin + 2;
    const auto to = uni::balance (s, blend, width);
    const float a = bloomBefore, b = bloom;
    const bool voices = to.on > 0.0f && (a > 0.0f || b > 0.0f);
    for (size_t side = 0; side < 2; ++side)
    {
        const size_t c = std::min (side, s.original->channels.size() - 1);
        const auto &original = s.original->channels[c], &played = s.notes->channels[c], &lows = s.lows->channels[c];
        const uni::Stack stack (s, to, side);
        float* mix = scratch[side].data();
        const auto place = [&] (int i) { const int at = from + i; return n.sound->loops ? ((at % length) + length) % length : at; };
        const auto inside = [&] (int at) { return at >= 0 && at < length; };
        float before = voices && inside (place (-1)) ? stack[place (-1)] : 0.0f;
        for (int i = 0; i < count; ++i)
        {
            const int at = place (i);
            if (! inside (at)) { mix[i] = before = 0.0f; continue; }
            const auto j = (size_t) at;
            mix[i] = original[j];
            if (! voices) continue;
            const float on = a + (b - a) * juce::jlimit (0.0f, 1.0f, (float) (i - margin / 2) / (float) (samples * n.step));
            const float now = stack[at];
            mix[i] += on * (to.makeup * to.warmth (now, before) - lows[j] - played[j]);
            before = now;
        }
    }
    float out[2][chunk];
    const double start = n.at - from;
    for (size_t side = 0; side < 2; ++side)
    {
        const bool asItIs = n.step == 1.0 && start == std::floor (start);
        if (asItIs) std::copy_n (scratch[side].data() + (int) start, samples, out[side]);
        else interpolator.read (scratch[side].data(), start, n.step, out[side], samples);
    }
    for (int i = 0; i < samples; ++i)
    {
        const float g = n.velocity * n.fade;
        left[i] += g * out[0][i];
        right[i] += g * out[1][i];
        n.fade = juce::jlimit (0.0f, 1.0f, n.fade + n.fadeStep);
    }
    n.at += samples * n.step;
    if (n.sound->loops && n.at >= length) n.at = std::fmod (n.at, (double) length);
    if (n.at >= length || (n.fadeStep < 0.0f && n.fade <= 0.0f)) n = {};
}

void Player::render (juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi)
{
    buffer.clear();
    {
        const juce::SpinLock::ScopedTryLockType guard (lock);
        if (guard.isLocked() && waiting != current)
        {
            const bool sameVoices = waiting != nullptr && current != nullptr && waiting->stems == current->stems;
            const bool sameFile = waiting != nullptr && current != nullptr && waiting->file == current->file;
            current = waiting; // (the old one is still in `kept`, so nothing is freed here)
            // Another version of the same sound goes on where the old one was; another sound doesn't.
            const auto playing = notes;
            if (! sameVoices) for (auto& n : notes) if (n.active()) { release (n, 0.02); n.key = -2; }
            if (sameFile && ! sameVoices)
                for (auto& old : playing)
                    if (old.active() && old.fadeStep >= 0.0f)
                    {
                        auto& n = freeNote();
                        n = old;
                        n.sound = current;
                        n.stems = current->stems.get();
                        n.fade = 0.0f;
                        n.fadeStep = (float) (1.0 / (0.02 * rate));
                    }
        }
    }
    if (silent)
    {
        // Settings glide while something plays. In silence there's nothing to glide.
        bloom = mixOn ? 1.0f : 0.0f;
        blend = mixBlend;
        width = mixWidth;
    }
    if (const int command = previewCommand.exchange (0); command != 0)
    {
        for (auto& n : notes) if (n.active() && n.key == -1) { release (n, 0.01); n.key = -2; }
        if (command == 1) begin (-1, 1.0f, previewFrom);
    }

    auto* left = buffer.getWritePointer (0);
    auto* right = buffer.getWritePointer (std::min (1, buffer.getNumChannels() - 1));
    float other[chunk];
    const bool mono = left == right;
    auto next = midi.cbegin();
    const int total = buffer.getNumSamples();
    float top = 0.0f;
    for (int done = 0; done < total;)
    {
        while (next != midi.cend() && (*next).samplePosition <= done) { handle ((*next).getMessage()); ++next; }
        int samples = std::min (chunk, total - done);
        if (next != midi.cend()) samples = std::min (samples, std::max (1, (*next).samplePosition - done));

        const float ease = 1.0f - (float) std::exp (-samples / (0.025 * rate));
        bloomBefore = bloom;
        const float target = mixOn ? 1.0f : 0.0f;
        bloom += (target - bloom) * ease;
        if (std::abs (bloom - target) < 1.0e-4f) bloom = target;
        blend += (mixBlend - blend) * ease;
        width += (mixWidth - width) * ease;

        float* r = right + done;
        if (mono) { r = other; std::fill_n (other, samples, 0.0f); }
        for (auto& n : notes) if (n.active()) play (n, left + done, r, samples);
        if (mono) for (int i = 0; i < samples; ++i) left[done + i] = 0.5f * (left[done + i] + other[i]);
        done += samples;
    }
    for (; next != midi.cend(); ++next) handle ((*next).getMessage());
    top = buffer.getMagnitude (0, total);
    if (top > level) level = top;

    const Note* newest = nullptr;
    bool preview = false, any = false;
    for (auto& n : notes) any = any || n.active();
    silent = ! any;
    for (auto& n : notes)
        if (n.active() && n.key > -2)
        {
            if (newest == nullptr || n.age > newest->age) newest = &n;
            preview = preview || n.key == -1;
        }
    previewing = preview;
    playhead = newest != nullptr ? (float) (newest->at / newest->stems->original->length()) : -1.0f;
}
