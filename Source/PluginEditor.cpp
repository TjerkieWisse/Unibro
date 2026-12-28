#include "PluginEditor.h"

namespace
{
constexpr int windowWidth = 960, windowHeight = 640, stageTop = 84, stageHeight = 400, dialsTop = 520;
} // namespace

UnisonEditor::UnisonEditor (UnisonProcessor& p) : AudioProcessorEditor (p), processor (p)
{
    setLookAndFeel (&look);
    // The logo is black on nothing; here it has to be white.
    logo = juce::Drawable::createFromImageData (BinaryData::fortyvoltslockup_svg, BinaryData::fortyvoltslockup_svgSize);
    if (logo != nullptr) logo->replaceColour (juce::Colours::black, theme::ink);

    addAndMakeVisible (stage);
    stage.onBrowse = [this] { browse(); };
    stage.onDragOut = [this] { dragOut(); };
    stage.onPress = [this] { press(); };
    stage.onPlayFrom = [this] (float at) { processor.player.startPreview (at); };

    for (auto* b : { &loadButton, &exportButton, &playButton, &takeButton, &oscillatorButton }) addAndMakeVisible (*b);
    exportButton.getProperties().set ("primary", true);
    loadButton.setTooltip ("Pick a sound. You can also drop one anywhere on this window");
    exportButton.setTooltip ("Save the unison as a WAV");
    takeButton.setTooltip ("Another set of voice cards: every part on them is off in its own way");
    loadButton.onClick = [this] { browse(); };
    exportButton.onClick = [this] { save(); };
    takeButton.onClick = [this] { processor.newTake(); };
    oscillatorButton.setTooltip ("No sound at hand? The synth has oscillators of its own: play them on your keys");
    oscillatorButton.onClick = [this] { processor.useOscillators(); };
    playButton.onClick = [this]
    {
        if (processor.player.isPreviewing()) processor.player.stopPreview();
        else processor.player.startPreview();
    };

    for (auto [dial, id] : { std::pair<Dial*, const char*> { &voices, "voices" }, { &detune, "detune" }, { &width, "width" }, { &age, "age" }, { &cutoff, "cutoff" }, { &resonance, "resonance" }, { &drive, "drive" }, { &volume, "volume" } })
    {
        addAndMakeVisible (*dial);
        attachments.push_back (std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (processor.parameters, id, *dial));
        if (auto* parameter = processor.parameters.getParameter (id)) dial->setDoubleClickReturnValue (true, parameter->convertFrom0to1 (parameter->getDefaultValue()));
    }

    processor.addChangeListener (this);
    setSize (windowWidth, windowHeight);
    refresh();
    startTimerHz (60);
}

UnisonEditor::~UnisonEditor()
{
    processor.removeChangeListener (this);
    setLookAndFeel (nullptr);
}

void UnisonEditor::paint (juce::Graphics& g)
{
    g.fillAll (theme::ground);
    if (logo != nullptr) logo->drawWithin (g, { 28.0f, 30.0f, 158.0f, 20.0f }, juce::RectanglePlacement::xLeft | juce::RectanglePlacement::yMid, 1.0f);
    g.setColour (juce::Colour (0xff3a3a3a));
    g.fillRect (204.0f, 29.0f, 1.0f, 22.0f);
    g.setColour (theme::ink);
    g.setFont (theme::wide (11.5f));
    g.drawText (juce::String (UNI_PRODUCT_NAME).toUpperCase(), juce::Rectangle<float> (221.0f, 30.0f, 260.0f, 20.0f), juce::Justification::centredLeft);
    g.setColour (theme::hairline);
    g.fillRect (28.0f, (float) dialsTop - 18.0f, (float) getWidth() - 56.0f, 1.0f);
}

void UnisonEditor::resized()
{
    exportButton.setBounds (834, 22, 98, 36);
    loadButton.setBounds (750, 22, 76, 36);
    stage.setBounds (0, stageTop, getWidth(), stageHeight);
    const int middle = getWidth() / 2, under = stageTop + (int) (stage.centre().y + Stage::textBelow) - 16;
    playButton.setBounds (middle - 90, under, 80, 32);
    takeButton.setBounds (middle - 2, under, 92, 32);
    oscillatorButton.setBounds (middle - 82, under, 164, 32);
    constexpr int margin = 28, gap = 24;
    const int pitch = (getWidth() - 2 * margin + gap) / (int) dials.size();
    for (size_t i = 0; i < dials.size(); ++i) dials[i]->setBounds (margin + (int) i * pitch - Dial::room, dialsTop, pitch - gap + 2 * Dial::room, 92);
}

//==============================================================================
void UnisonEditor::press()
{
    if (processor.getView().sound == nullptr)
    {
        if (! processor.isBusy()) browse();
        return;
    }
    if (auto* on = processor.parameters.getParameter ("unison"))
    {
        const bool now = ! isOn();
        on->beginChangeGesture();
        on->setValueNotifyingHost (now ? 1.0f : 0.0f);
        on->endChangeGesture();
        // Pressed in silence, it lets you hear what it did. While something plays, you hear it change.
        if (now && processor.player.position() < 0.0f) processor.player.startPreview();
    }
}

void UnisonEditor::refresh()
{
    const auto view = processor.getView();
    const bool ready = view.sound != nullptr;
    stage.setView (view);
    for (auto* b : { &playButton, &takeButton }) b->setVisible (ready);
    oscillatorButton.setVisible (! ready && ! view.loading);
    exportButton.setEnabled (ready);
}

void UnisonEditor::timerCallback()
{
    // Only where there's no screen to follow.
    if (juce::Time::getMillisecondCounter() - lastRefresh > 200) frame (juce::Time::getMillisecondCounterHiRes() / 1000.0);
}

void UnisonEditor::frame (double now)
{
    const double seconds = juce::jlimit (0.0, 0.05, now - lastFrame);
    lastFrame = now;
    auto& player = processor.player;
    stage.advance (seconds, isOn(), player.takeLevel(), (float) detune.getValue(), (float) width.getValue() / 100.0f);
    const float alive = juce::jlimit (0.0f, 1.0f, stage.getBloom());
    for (auto* d : dials) d->setAlive (d == &volume ? 0.0f : alive);
    const auto label = player.isPreviewing() ? "Stop" : "Play";
    if (playButton.getButtonText() != label) playButton.setButtonText (label);
}

//==============================================================================
bool UnisonEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    // Not our own: a quick tap can turn into a drag that ends here, and shouldn't replace the sound.
    for (auto& f : files)
        if (const juce::File file (f); MediaReader::canRead (file) && ! file.isAChildOf (UnisonProcessor::dragFolder())) return true;
    return false;
}

void UnisonEditor::filesDropped (const juce::StringArray& files, int, int)
{
    stage.setHover (false);
    for (auto& f : files)
        if (isInterestedInFileDrag ({ f }))
        {
            processor.loadFile (juce::File (f));
            return;
        }
}

void UnisonEditor::browse()
{
    chooser = std::make_unique<juce::FileChooser> ("Pick a sound", juce::File(), MediaReader::wildcard());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& c)
    {
        if (const auto file = c.getResult(); file.existsAsFile()) processor.loadFile (file);
    });
}

void UnisonEditor::save()
{
    chooser = std::make_unique<juce::FileChooser> ("Save the unison", juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile (processor.unisonFileName()), "*.wav");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting, [this] (const juce::FileChooser& c)
    {
        if (c.getResult() == juce::File()) return;
        const auto file = processor.writeUnison (c.getResult().withFileExtension ("wav"));
        if (file != juce::File()) file.revealToUser();
        else juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, UNI_PRODUCT_NAME, "It couldn't be saved there. Try another folder.");
    });
}

void UnisonEditor::dragOut()
{
    const auto file = processor.writeUnison (UnisonProcessor::dragFolder().getChildFile (processor.unisonFileName()));
    if (file.existsAsFile()) juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
}
