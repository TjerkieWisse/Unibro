#include "Stage.h"

namespace
{
float smooth (float x) { x = juce::jlimit (0.0f, 1.0f, x); return x * x * (3.0f - 2.0f * x); }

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

void UnisonButton::setMotion (float bloomNow, double secondsNow, float levelNow, int voicesNow, bool readyNow, bool workingNow, bool hoverNow)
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
        const int rings = std::min (voices, 12);
        for (int i = 0; i < rings; ++i)
        {
            const float place = rings > 1 ? (float) i / (float) (rings - 1) * 2.0f - 1.0f : 0.0f;
            const float depth = open * (3.0f + 2.2f * std::abs (place) + 9.0f * level), base = radius + open * (4.0f + 3.0f * std::abs (place));
            const double turn = seconds * (0.22 + 0.16 * place) + i * 1.7;
            juce::Path ring;
            constexpr int steps = 120;
            for (int s = 0; s <= steps; ++s)
            {
                const double angle = 2.0 * juce::MathConstants<double>::pi * s / steps;
                const float wave = (float) (0.6 * std::sin (7.0 * angle + turn * 3.0) + 0.4 * std::sin (4.0 * angle - turn * 2.0 + i));
                const float r = base + depth * wave;
                const juce::Point<float> p (c.x + r * (float) std::cos (angle + turn * 0.3), c.y + r * (float) std::sin (angle + turn * 0.3));
                if (s == 0) ring.startNewSubPath (p); else ring.lineTo (p);
            }
            ring.closeSubPath();
            g.setGradientFill (theme::flowGradient (c.translated (-radius, -radius * 0.4f), c.translated (radius, radius * 0.4f), i * 2.4 / std::max (1, rings - 1) + seconds * 0.05, 1.6, 0.9f * std::min (1.0f, open)));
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

void Stage::setView (const UnisonProcessor::View& v)
{
    if (v.outline != view.outline) arrival = 0.0f; // a new sound: its line comes in
    view = v;
    peak = 1.0e-4f;
    for (float o : view.outline) peak = std::max (peak, std::abs (o));
    repaint();
}

void Stage::setHover (bool h)
{
    if (hover == h) return;
    hover = h;
    repaint();
}

void Stage::advance (double seconds, bool on, float playheadNow, float levelNow, float detune, float blendNow, float widthNow)
{
    time += seconds;
    // A spring, so the voices fan out and settle.
    const float target = on && ready() ? 1.0f : 0.0f, before = bloom;
    for (int i = 0; i < 4; ++i)
    {
        const float dt = (float) std::min (seconds, 0.05) / 4.0f;
        speed += ((target - bloom) * (on ? 190.0f : 260.0f) - speed * (on ? 17.0f : 30.0f)) * dt;
        bloom += speed * dt;
    }
    if (std::abs (target - bloom) < 0.0005f && std::abs (speed) < 0.005f) { bloom = target; speed = 0.0f; }
    const float wanted = 14.0f + 112.0f * std::pow (detune / 100.0f, 0.55f), spreadBefore = spread;
    spread += (wanted - spread) * std::min (1.0f, (float) seconds * 14.0f);
    if (std::abs (wanted - spread) < 0.05f) spread = wanted;
    const float arrivalBefore = arrival;
    if (ready()) arrival = std::min (1.0f, arrival + (float) seconds * 1.6f);
    level = std::max (levelNow, level * (float) std::exp (-seconds * 7.0));
    if (level < 0.001f) level = 0.0f;

    const bool moving = bloom != before || spread != spreadBefore || arrival != arrivalBefore || playheadNow != playhead || level > 0.0f || blendNow != blend || widthNow != width;
    playhead = playheadNow;
    blend = blendNow;
    width = widthNow;
    button.setMotion (bloom, time, std::min (1.0f, level), view.sound != nullptr ? (int) view.sound->stems.voices.size() + 1 : 7, ready(), view.loading || view.making, hover);
    if (moving) repaint();
}

void Stage::drawLine (juce::Graphics& g, const std::vector<float>& outline, float x0, float x1, float y, float offset, float height, const juce::FillType& fill, float thickness, bool cover)
{
    const auto n = (int) outline.size();
    juce::Path line;
    const bool incoming = x1 < centre().x;
    for (int i = 0; i < n; ++i)
    {
        const float u = (float) i / (float) (n - 1), x = x0 + u * (x1 - x0);
        const float fromButton = incoming ? x1 - x : x - x0;
        // All lines leave from one point; and near the button and the edge of the window they're calm.
        const float base = y + offset * smooth (fromButton / 170.0f);
        const float calm = smooth ((fromButton - 6.0f) / 60.0f);
        const float shape = std::abs (outline[(size_t) i]) / peak;
        const float up = std::pow (shape, 0.8f) * height * calm;
        if (i == 0) line.startNewSubPath (x, base - up); else line.lineTo (x, base - up);
    }
    if (cover)
    {
        auto under = line;
        under.lineTo (x1, y + offset * smooth ((incoming ? 0.0f : x1 - x0) / 170.0f) + 1.0f);
        for (int i = n - 1; i >= 0; i -= 6)
        {
            const float x = x0 + (float) i / (float) (n - 1) * (x1 - x0);
            under.lineTo (x, y + offset * smooth ((incoming ? x1 - x : x - x0) / 170.0f) + 1.0f);
        }
        under.closeSubPath();
        g.setColour (theme::ground);
        g.fillPath (under);
    }
    g.setFillType (fill);
    g.strokePath (line, juce::PathStrokeType (thickness, juce::PathStrokeType::curved));
}

void Stage::paint (juce::Graphics& g)
{
    const auto c = centre();
    const float w = (float) getWidth(), rim = UnisonButton::radius, inEnd = c.x - rim - 1.0f, outStart = c.x + rim + 1.0f;

    if (! ready())
    {
        const auto line = hover ? theme::ink : theme::faint;
        g.setColour (line);
        g.fillRect (juce::Rectangle<float> (0.0f, c.y - 0.75f, inEnd, 1.5f));
        g.setColour (theme::hairline);
        g.fillRect (juce::Rectangle<float> (outStart, c.y - 0.75f, w - outStart, 1.5f));
    }
    else
    {
        const auto& v = view.outline;
        const float seen = smooth (arrival), open = std::max (0.0f, bloom);
        // What comes in.
        {
            const juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (juce::Rectangle<float> (0.0f, 0.0f, inEnd * seen + 1.0f, (float) getHeight()).toNearestInt());
            drawLine (g, v, 0.0f, inEnd, c.y, 0.0f, 62.0f, juce::FillType (over == -1 ? juce::Colours::white : theme::ink), over == -1 ? 1.9f : 1.5f, false);
        }
        // What goes out: every voice where its detune puts it, highest at the back.
        const auto& voices = view.sound->stems.voices;
        struct Row { float cents; const std::vector<float>* outline; float pan; bool original; };
        std::vector<Row> rows { { 0.0f, &v, 0.0f, true } };
        float widest = 1.0f;
        for (auto& voice : voices) { rows.push_back ({ voice.cents, &voice.outline, voice.pan, false }); widest = std::max (widest, std::abs (voice.cents)); }
        std::sort (rows.begin(), rows.end(), [] (auto& a, auto& b) { return a.cents > b.cents; });
        const float height = juce::jmap (std::min (1.0f, open), 62.0f, juce::jlimit (16.0f, 40.0f, 2.6f * spread / (float) rows.size() + 13.0f));
        int i = 0;
        for (auto& row : rows)
        {
            const float place = -row.cents / widest;
            const float hue = 2.6f * (float) i++ / (float) std::max<size_t> (1, rows.size() - 1);
            // Blend: how bright the original is next to the added voices.
            const float share = row.original ? juce::jmap (std::min (1.0f, open), 1.0f, 0.25f + 0.75f * (float) std::cos (0.5 * juce::MathConstants<double>::pi * blend))
                                             : std::min (1.0f, open * 1.5f) * (0.3f + 0.7f * (float) std::sin (0.5 * juce::MathConstants<double>::pi * blend));
            if (share < 0.01f) continue;
            const float sway = open * (1.5f + 5.0f * std::min (1.0f, level)) * (float) std::sin (time * (0.7 + 0.11 * i) + i * 1.9);
            juce::FillType fill = row.original ? juce::FillType (theme::ink.withAlpha (share))
                                               : juce::FillType (theme::flowGradient ({ outStart, 0.0f }, { w, 0.0f }, hue + 0.4 * width * row.pan, 1.3, share));
            const juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (juce::Rectangle<float> (outStart, 0.0f, (w - outStart) * (0.02f + 0.98f * seen) + 1.0f, (float) getHeight()).toNearestInt());
            drawLine (g, *row.outline, outStart, w, c.y, place * spread * open + (row.original ? 0.0f : sway), height, fill, over == 1 ? 1.8f : 1.4f, open > 0.05f);
        }

        // Where it is now, in both.
        if (playhead >= 0.0f)
        {
            const float reach = 74.0f, tall = juce::jmap (std::min (1.0f, open), reach, spread + 34.0f);
            const float a = playhead * inEnd, b = outStart + playhead * (w - outStart);
            const auto mark = [&] (float x, float up, float down)
            {
                g.setColour (theme::ink.withAlpha (0.9f));
                g.fillRect (juce::Rectangle<float> (x - 0.5f, c.y - up, 1.0f, up + down));
                g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre ({ x, c.y - up }));
            };
            mark (a, reach, 6.0f);
            mark (b, tall, juce::jmap (std::min (1.0f, open), 6.0f, spread + 8.0f));
        }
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
