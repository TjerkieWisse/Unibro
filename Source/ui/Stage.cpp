#include "Stage.h"

namespace
{
float smooth (float x) { x = juce::jlimit (0.0f, 1.0f, x); return x * x * (3.0f - 2.0f * x); }

// How far something gets in one frame, when it glides most of its way in `time` seconds.
float share (double seconds, double time) { return (float) (1.0 - std::exp (-seconds / time)); }
bool approach (float& value, float goal, float amount, float close = 0.0005f)
{
    if (value == goal) return false;
    value += (goal - value) * amount;
    if (std::abs (goal - value) < close) value = goal;
    return true;
}

juce::String lengthText (double seconds)
{
    if (seconds < 10.0) return juce::String (seconds, 1) + " s";
    const int s = juce::roundToInt (seconds);
    return juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
}
} // namespace

UnisonButton::UnisonButton() : juce::Button ("Unison")
{
    setTitle ("Unison");
    setClickingTogglesState (false);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

bool UnisonButton::hitTest (int x, int y)
{
    return getLocalBounds().toFloat().getCentre().getDistanceFrom ({ (float) x, (float) y }) <= radius + 4.0f;
}

void UnisonButton::setMotion (float bloomNow, double secondsNow, float levelNow, float voicesNow, bool readyNow, bool workingNow, bool hoverNow)
{
    const bool still = bloom == bloomNow && bloom <= 0.0f && ready == readyNow && working == workingNow && ! working && hover == hoverNow && ! hover;
    bloom = bloomNow;
    seconds = secondsNow;
    level = levelNow;
    voices = voicesNow;
    ready = readyNow;
    working = workingNow;
    hover = hoverNow;
    if (! still) repaint();
}

void UnisonButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    const auto c = getLocalBounds().toFloat().getCentre();
    const float open = juce::jlimit (0.0f, 1.2f, bloom), lit = smooth (bloom * 1.6f);

    // One ring per voice, each a circle with waves on it. Together they make the slow patterns that voices make.
    if (open > 0.001f)
    {
        const int rings = (int) std::ceil (std::min (voices, 12.0f));
        for (int i = 0; i < rings; ++i)
        {
            const float there = juce::jlimit (0.0f, 1.0f, voices - (float) i); // the newest one fades in
            const float place = 2.0f * (float) std::fmod (0.5 + i * 0.618034, 1.0) - 1.0f; // spread out, however many there are
            const float depth = open * there * (3.4f + 2.0f * std::abs (place) + 8.0f * level), base = radius + open * (4.0f + 3.0f * std::abs (place) + 2.0f * level);
            const double turn = seconds * (0.24 + 0.1 * place) + i * 1.7;
            juce::Path ring;
            constexpr int steps = 180;
            for (int s = 0; s < steps; ++s)
            {
                const double angle = 2.0 * juce::MathConstants<double>::pi * s / steps;
                const float wave = (float) (0.55 * std::sin (6.0 * angle + turn * 2.2) + 0.45 * std::sin (4.0 * angle - turn * 1.7 + i));
                const float r = base + depth * wave;
                const juce::Point<float> p (c.x + r * (float) std::cos (angle + turn * 0.3), c.y + r * (float) std::sin (angle + turn * 0.3));
                if (s == 0) ring.startNewSubPath (p); else ring.lineTo (p);
            }
            ring.closeSubPath();
            g.setGradientFill (theme::flowGradient (c.translated (-radius, -radius * 0.4f), c.translated (radius, radius * 0.4f), i * 0.4 + seconds * 0.16, 1.6, 0.9f * there * std::min (1.0f, open)));
            g.strokePath (ring, juce::PathStrokeType (1.4f));
        }
    }

    const float r = radius - (down ? 2.0f : 0.0f);
    const auto disc = juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c);
    const auto dark = theme::ground.brighter (over && ready ? 0.08f : 0.0f);
    g.setColour (dark.interpolatedWith (over ? juce::Colours::white : theme::ink, lit));
    g.fillEllipse (disc);
    if (hover) g.setGradientFill (theme::flowGradient (disc.getTopLeft(), disc.getBottomRight(), seconds * 1.5, 3.0));
    else g.setColour (theme::ink.withAlpha ((ready || over ? 1.0f : 0.6f) * (1.0f - lit)));
    g.drawEllipse (disc.reduced (0.75f), hover ? 2.5f : 1.5f);
    if (working && lit < 0.5f)
    {
        juce::Path arc;
        const float from = (float) std::fmod (seconds * 5.0, 6.2831853);
        arc.addCentredArc (c.x, c.y, r - 0.75f, r - 0.75f, 0.0f, from, from + 1.4f, true);
        g.setGradientFill (theme::flowGradient (disc.getTopLeft(), disc.getBottomRight(), 0.0, 3.0));
        g.strokePath (arc, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // It says what to do next.
    g.setColour (hover ? (lit > 0.5f ? theme::ground : theme::ink) : theme::ink.interpolatedWith (theme::ground, lit));
    g.setFont (theme::wide (ready && ! hover ? 18.0f : 13.0f));
    g.drawText (hover ? "LET GO" : ready ? "UNISON" : working ? "LISTENING" : "DROP A SOUND", disc.translated (1.2f, 0.0f), juce::Justification::centred);
    if (hasKeyboardFocus (true))
    {
        g.setColour (theme::ink.interpolatedWith (theme::ground, lit));
        g.drawEllipse (disc.reduced (7.0f), 1.0f);
    }
}

//==============================================================================
Stage::Stage()
{
    addAndMakeVisible (button);
    button.onClick = [this] { if (onPress) onPress(); };
}

void Stage::resized()
{
    button.setBounds (juce::Rectangle<int> (280, 280).withCentre (centre().toInt()));
}

// From a waveform to a line: how high it is, with its sharpest corners taken off.
static std::vector<float> shapeOf (const std::vector<float>& outline, float peak)
{
    const int n = (int) outline.size();
    std::vector<float> high ((size_t) n), out ((size_t) n);
    for (int i = 0; i < n; ++i) high[(size_t) i] = std::pow (std::min (1.0f, std::abs (outline[(size_t) i]) / peak), 0.8f);
    constexpr float weights[] { 0.28f, 0.22f, 0.105f, 0.035f };
    for (int i = 0; i < n; ++i)
        for (int j = -3; j <= 3; ++j) out[(size_t) i] += weights[std::abs (j)] * high[(size_t) juce::jlimit (0, n - 1, i + j)];
    return out;
}

void Stage::setView (const UnisonProcessor::View& v)
{
    const bool fresh = v.outline != view.outline; // a new sound: its line comes in
    view = v;
    if (fresh)
    {
        arrival = 0.0f;
        peak = 1.0e-4f;
        for (float o : view.outline) peak = std::max (peak, std::abs (o));
        own = shapeOf (view.outline, peak);
    }
    if (ready())
    {
        std::vector<const uni::Voice*> up, down;
        float widest = 1.0f;
        for (auto& voice : view.sound->stems.voices)
        {
            (voice.cents >= 0.0f ? up : down).push_back (&voice);
            widest = std::max (widest, std::abs (voice.cents));
        }
        aim (above, std::move (up), widest, fresh);
        aim (below, std::move (down), widest, fresh);
    }
    repaint();
}

// Gives every line a voice to go to. The outermost stay the outermost; new ones come out of the middle, and
// go back there when they're no longer needed.
void Stage::aim (std::vector<Line>& lines, std::vector<const uni::Voice*> voices, float widest, bool fresh)
{
    std::sort (voices.begin(), voices.end(), [] (auto* a, auto* b) { return std::abs (a->cents) > std::abs (b->cents); });
    if (lines.size() < voices.size()) lines.resize (voices.size());
    for (size_t i = 0; i < lines.size(); ++i)
    {
        auto& line = lines[i];
        line.presenceGoal = i < voices.size() ? 1.0f : 0.0f;
        line.placeGoal = i < voices.size() ? -voices[i]->cents / widest : 0.0f;
        if (i >= voices.size()) continue;
        line.panGoal = voices[i]->pan;
        line.shapeGoal = shapeOf (voices[i]->outline, peak);
        if (fresh || line.shape.size() != line.shapeGoal.size()) line.shape = line.shapeGoal;
    }
}

bool Stage::glide (Line& line, float amount) const
{
    bool moving = approach (line.place, line.placeGoal, amount);
    moving = approach (line.pan, line.panGoal, amount) || moving;
    moving = approach (line.presence, line.presenceGoal, amount) || moving;
    for (size_t i = 0; i < line.shape.size(); ++i) moving = approach (line.shape[i], line.shapeGoal[i], amount) || moving;
    return moving;
}

void Stage::setHover (bool h)
{
    if (hover == h) return;
    hover = h;
    repaint();
}

void Stage::advance (double seconds, bool on, float loudest, float detune, float blendNow, float widthNow)
{
    time += seconds;
    // A spring, so the voices fan out and settle.
    const float target = on && ready() ? 1.0f : 0.0f;
    bool moving = bloom != target || bloom > 0.0f;
    for (int i = 0; i < 4; ++i)
    {
        const float dt = (float) seconds / 4.0f;
        speed += ((target - bloom) * (on ? 85.0f : 120.0f) - speed * (on ? 15.0f : 22.0f)) * dt;
        bloom += speed * dt;
    }
    if (std::abs (target - bloom) < 0.0005f && std::abs (speed) < 0.005f) { bloom = target; speed = 0.0f; }

    const float glideShare = share (seconds, 0.11);
    moving = approach (spread, 14.0f + 112.0f * std::pow (detune / 100.0f, 0.55f), glideShare, 0.02f) || moving;
    moving = approach (blend, blendNow, glideShare) || moving;
    moving = approach (width, widthNow, glideShare) || moving;
    if (ready())
    {
        moving = approach (count, (float) view.sound->stems.voices.size() + 1.0f, glideShare, 0.005f) || moving;
        moving = moving || arrival < 1.0f;
        arrival = std::min (1.0f, arrival + (float) seconds * 1.2f);
        for (auto* lines : { &above, &below })
        {
            for (auto& line : *lines) moving = glide (line, glideShare) || moving;
            while (! lines->empty() && lines->back().presence == 0.0f && lines->back().presenceGoal == 0.0f) lines->pop_back();
        }
    }

    // Loudness comes in steps, one per block of sound. The picture breathes with it: up quickly, down slowly,
    // and rounded off at both ends.
    held = std::max (std::min (1.0f, loudest), held * (1.0f - share (seconds, 0.12)));
    level += (held - level) * share (seconds, held > level ? 0.1 : 0.5);
    swell += (level - swell) * share (seconds, 0.09);
    if (held < 0.001f && swell < 0.001f) held = level = swell = 0.0f;
    moving = moving || swell > 0.0f;

    button.setMotion (bloom, time, swell, count, ready(), view.loading || view.making, hover);
    if (moving) repaint();
}

// The sound flowing from left to right: long, slow waves that every line rides on. -1 to 1.
float Stage::ripple (float x, float phase) const
{
    const float t = (float) std::fmod (time, 400.0 * juce::MathConstants<double>::pi); // (all speeds below fit a whole number of times)
    return 0.62f * std::sin (x * 0.0185f - t * 1.9f + phase) + 0.38f * std::sin (x * 0.0105f - t * 1.2f + phase * 1.7f);
}

void Stage::drawLine (juce::Graphics& g, const Shape& shape, float x0, float x1, float offset, float height, float swing, float phase, const juce::FillType& fill, float thickness, bool cover) const
{
    const auto n = (int) shape.size();
    if (n < 2) return;
    const float y = centre().y;
    const bool incoming = x1 < centre().x;
    juce::Path line;
    std::vector<juce::Point<float>> ground ((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        const float x = x0 + (float) i / (float) (n - 1) * (x1 - x0), fromButton = incoming ? x1 - x : x - x0;
        // All lines leave from one point; and near the button they're calm.
        const float base = y + (offset + swing * ripple (x, phase)) * smooth (fromButton / 190.0f);
        const float top = base - shape[(size_t) i] * height * smooth ((fromButton - 6.0f) / 70.0f);
        ground[(size_t) i] = { x, base + 1.0f };
        if (i == 0) line.startNewSubPath (x, top); else line.lineTo (x, top);
    }
    if (cover)
    {
        auto under = line;
        for (int i = n - 1; i >= 0; i -= 3) under.lineTo (ground[(size_t) i]);
        under.closeSubPath();
        g.setColour (theme::ground);
        g.fillPath (under);
    }
    g.setFillType (fill);
    g.strokePath (line, juce::PathStrokeType (thickness, juce::PathStrokeType::curved));
}

void Stage::drawLines (juce::Graphics& g) const
{
    const auto c = centre();
    const float w = (float) getWidth(), rim = UnisonButton::radius, inEnd = c.x - rim - 1.0f, outStart = c.x + rim + 1.0f;
    const float seen = smooth (arrival), open = std::max (0.0f, bloom), shut = std::min (1.0f, open);
    // What comes in.
    {
        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (juce::Rectangle<float> (0.0f, 0.0f, inEnd * seen + 1.0f, (float) getHeight()).toNearestInt());
        drawLine (g, own, 0.0f, inEnd, 0.0f, 62.0f, 7.0f * swell, 0.0f, juce::FillType (over == -1 ? juce::Colours::white : theme::ink), over == -1 ? 1.9f : 1.5f, false);
    }
    // What goes out: every voice where its detune puts it, highest at the back.
    const juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (juce::Rectangle<float> (outStart, 0.0f, (w - outStart) * (0.02f + 0.98f * seen) + 1.0f, (float) getHeight()).toNearestInt());
    const float height = juce::jmap (shut, 62.0f, juce::jlimit (16.0f, 40.0f, 2.6f * spread / count + 13.0f)), swing = open * 2.0f + 7.0f * swell;
    const float angle = 0.5f * juce::MathConstants<float>::pi * blend; // blend: how bright the original is next to the voices
    const auto voice = [&] (const Line& line)
    {
        const float bright = line.presence * std::min (1.0f, open * 1.5f) * (0.3f + 0.7f * std::sin (angle));
        if (bright < 0.01f) return;
        // The colours go along with the waves, slower.
        const auto fill = theme::flowGradient ({ outStart, 0.0f }, { w, 0.0f }, 1.3 * (1.0 + line.place) + 0.4 * width * line.pan - time * 0.16, 1.3, bright);
        drawLine (g, line.shape, outStart, w, line.place * spread * open, height, swing, line.place * 1.4f, juce::FillType (fill), over == 1 ? 1.8f : 1.4f, open > 0.05f);
    };
    for (auto& line : above) voice (line);
    drawLine (g, own, outStart, w, 0.0f, height, swing, 0.0f, juce::FillType (theme::ink.withAlpha (juce::jmap (shut, 1.0f, 0.25f + 0.75f * std::cos (angle)))), over == 1 ? 1.8f : 1.4f, open > 0.05f);
    for (auto line = below.rbegin(); line != below.rend(); ++line) voice (*line);
}

void Stage::paint (juce::Graphics& g)
{
    const auto c = centre();
    if (! ready())
    {
        const float w = (float) getWidth(), rim = UnisonButton::radius, inEnd = c.x - rim - 1.0f, outStart = c.x + rim + 1.0f;
        const auto line = hover ? theme::ink : theme::faint;
        g.setColour (line);
        g.fillRect (juce::Rectangle<float> (0.0f, c.y - 0.75f, inEnd, 1.5f));
        g.setColour (theme::hairline);
        g.fillRect (juce::Rectangle<float> (outStart, c.y - 0.75f, w - outStart, 1.5f));
    }
    else
    {
        // As many pixels as the screen has here.
        const float scale = juce::jlimit (1.0f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
        const int across = juce::roundToInt (std::ceil ((float) getWidth() * scale)), down = juce::roundToInt (std::ceil ((float) getHeight() * scale));
        if (picture.getWidth() != across || picture.getHeight() != down) picture = juce::Image (juce::Image::ARGB, across, down, false, juce::SoftwareImageType());
        {
            juce::Graphics lines (picture);
            lines.fillAll (theme::ground);
            lines.addTransform (juce::AffineTransform::scale (scale));
            drawLines (lines);
        }
        g.drawImageTransformed (picture, juce::AffineTransform::scale (1.0f / scale));
    }

    // What it says under the lines.
    const auto info = getLocalBounds().toFloat().withTrimmedTop (c.y + textBelow - 21.0f).reduced (28.0f, 0.0f);
    const auto top = info.withHeight (20.0f), bottom = info.withTrimmedTop (25.0f).withHeight (16.0f);
    const auto half = [] (juce::Rectangle<float> r, bool right) { const float k = r.getWidth() * 0.4f; return right ? r.withTrimmedLeft (r.getWidth() - k) : r.withWidth (k); };
    const auto write = [&] (const juce::String& title, const juce::String& line, bool right, juce::Colour second)
    {
        const auto side = right ? juce::Justification::centredRight : juce::Justification::centredLeft;
        g.setColour (theme::ink);
        g.setFont (theme::text (15.0f));
        g.drawText (title, half (top, right), side, true);
        g.setColour (second);
        g.setFont (theme::mono (11.0f));
        g.drawText (line, half (bottom, right), side, true);
    };
    if (view.error.isNotEmpty())
        write (ready() ? view.name : "A synth, a sample, a loop", view.error, false, theme::warning);
    else if (! ready())
        write ("A synth, a sample, a loop", "or click the circle to browse", false, theme::grey);
    else
    {
        const auto& h = view.heard;
        juce::String what = lengthText (view.fileSeconds);
        const auto key = h.midi >= 0 ? juce::MidiMessage::getMidiNoteName (h.midi, true, true, 3) : juce::String();
        if (h.segments.size() > 1) what << theme::dot() << (int) h.segments.size() << " hits";
        else if (h.kind == uni::Heard::Kind::note) what << theme::dot() << "note " << key;
        else if (h.kind == uni::Heard::Kind::chord) what << theme::dot() << "chord on " << key;
        if (h.loops) what << theme::dot() << "loops";
        if (view.shortened) what << theme::dot() << "first minute";
        write (view.name, what, false, theme::grey);
    }
    if (ready())
    {
        if (bloom > 0.5f) write (juce::String ((int) view.sound->stems.voices.size() + 1) + " voices", "drag me into your track", true, over == 1 ? theme::ink : theme::grey);
        else write ("1 voice", "press the button", true, theme::grey);
    }
}

void Stage::mouseMove (const juce::MouseEvent& e)
{
    const float x = e.position.x;
    const int now = ! ready() ? 0 : x < centre().x - UnisonButton::radius ? -1 : x > centre().x + UnisonButton::radius ? 1 : 0;
    setMouseCursor (now == 1 && bloom > 0.5f ? juce::MouseCursor::DraggingHandCursor : now == 0 && ready() ? juce::MouseCursor::NormalCursor : juce::MouseCursor::PointingHandCursor);
    if (now != over) { over = now; repaint(); }
}

void Stage::mouseExit (const juce::MouseEvent&)
{
    if (over != 0) { over = 0; repaint(); }
}

void Stage::mouseDown (const juce::MouseEvent& e)
{
    dragging = false;
    if (! ready()) { if (onBrowse) onBrowse(); return; }
    // Click either picture to hear it from there.
    const float x = e.position.x, in = centre().x - UnisonButton::radius, out = centre().x + UnisonButton::radius;
    if (e.position.y > centre().y + 150.0f || ! onPlayFrom) return;
    if (x < in) onPlayFrom (x / in);
    else if (x > out && bloom < 0.5f) onPlayFrom ((x - out) / ((float) getWidth() - out));
}

void Stage::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || ! ready() || bloom < 0.5f || e.getMouseDownX() < (int) (centre().x + UnisonButton::radius) || e.getDistanceFromDragStart() < 6) return;
    dragging = true;
    if (onDragOut) onDragOut();
}
