/* PALLBEARER — PluginEditor.cpp */
#include "PluginEditor.h"
#include <cmath>

namespace {
    const juce::Colour kInk   { 0xff07060a };
    const juce::Colour kSlab  { 0xff1b1522 };
    const juce::Colour kGold  { 0xffc9a227 };
    const juce::Colour kGoldHi{ 0xfff0d67a };
    const juce::Colour kBone  { 0xffe8e1d4 };
    const juce::Colour kLine  { 0xff2a2233 };
    const juce::Colour kBlood { 0xffa4161a };
    constexpr int kNeckH = 116;
    constexpr int kLayerH = 40;
    constexpr int kFrets = 15;

    juce::String noteName(int midi)
    {
        static const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return juce::String(names[((midi % 12) + 12) % 12]) + juce::String(midi / 12 - 1);
    }
}

PallbearerAudioProcessorEditor::PallbearerAudioProcessorEditor(PallbearerAudioProcessor& p)
    : AudioProcessorEditor(&p), proc(p), generic(p)
{
    addAndMakeVisible(generic);

    for (auto* b : { &loadButton, &clearButton }) {
        b->setColour(juce::TextButton::buttonColourId, kSlab);
        b->setColour(juce::TextButton::textColourOffId, kGoldHi);
        addAndMakeVisible(*b);
    }
    loadButton.setTooltip("Choose a recording of a single plucked note. Its attack is trimmed out and "
                          "pitched to whatever you play. You can also drop a file on the plugin.");
    clearButton.setTooltip("Remove the attack layer from this session.");
    loadButton.onClick = [this] { chooseLayerFile(); };
    clearButton.onClick = [this] { clearLayer(); };

    layerLine.setFont(juce::Font(12.0f));
    layerLine.setJustificationType(juce::Justification::centredLeft);
    layerLine.setMinimumHorizontalScale(0.8f);
    addAndMakeVisible(layerLine);
    describeLayer();

    setResizable(true, true);
    setResizeLimits(560, 460, 1400, 1100);
    setSize(760, 680);
    startTimerHz(24);
}

/* ---- the layer strip --------------------------------------------------- */
void PallbearerAudioProcessorEditor::say(const juce::String& text, bool warn)
{
    layerLine.setColour(juce::Label::textColourId, warn ? juce::Colour(0xffe8a0a2) : kBone.withAlpha(0.75f));
    layerLine.setText(text, juce::dontSendNotification);
}

void PallbearerAudioProcessorEditor::describeLayer()
{
    shownLayerSerial = proc.layerSerial.load();
    double seconds = 0.0, root = 33.0;
    const bool have = proc.attackLayerInfo(seconds, root);
    clearButton.setEnabled(have);
    if (have)
        say("Attack layer loaded: " + juce::String(seconds, 2) + " s, root " + noteName((int)std::lround(root))
            + ". Raise Attack Layer to hear it.", false);
    else
        say("No attack layer. Load or drop a recording of one plucked note.", false);
}

void PallbearerAudioProcessorEditor::chooseLayerFile()
{
    chooser = std::make_unique<juce::FileChooser>("Choose a recording for the attack layer",
                                                   juce::File(), PallbearerAudioProcessor::layerFileWildcard());
    juce::Component::SafePointer<PallbearerAudioProcessorEditor> safe(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [safe](const juce::FileChooser& fc) {
                             if (safe == nullptr) return;
                             const juce::File f = fc.getResult();
                             if (f != juce::File()) safe->loadLayer(f);
                         });
}

void PallbearerAudioProcessorEditor::loadLayer(const juce::File& file)
{
    const auto r = proc.loadAttackLayerFile(file);
    if (!r.ok) {
        /* The layer that was there is still there; say why this one is not. */
        shownLayerSerial = proc.layerSerial.load();
        say(file.getFileName() + ": " + r.message, true);
        return;
    }

    /* Make the seam obviously live rather than making them hunt for it: the
       browser instrument does the same when a layer lands on a silent knob. */
    if (auto* atk = proc.apvts.getParameter(pallbearer::pid::atkGain)) {
        if (atk->convertFrom0to1(atk->getValue()) < 0.05f) {
            atk->beginChangeGesture();
            atk->setValueNotifyingHost(atk->convertTo0to1(0.8f));
            atk->endChangeGesture();
        }
    }

    shownLayerSerial = proc.layerSerial.load();
    clearButton.setEnabled(true);
    say(file.getFileName() + ": " + juce::String(r.seconds, 2) + " s trimmed to the attack, root "
        + noteName(r.root) + (r.confident ? "" : " (uncertain, defaulted)")
        + ". Set String Level to 0 for the pure sampled path.", false);
}

void PallbearerAudioProcessorEditor::clearLayer()
{
    proc.setAttackLayer({}, 48000.0, 33.0);
    describeLayer();
}

bool PallbearerAudioProcessorEditor::isInterestedInFileDrag(const juce::StringArray& files)
{
    return files.size() == 1;
}

void PallbearerAudioProcessorEditor::filesDropped(const juce::StringArray& files, int, int)
{
    if (files.size() == 1) loadLayer(juce::File(files[0]));
}

void PallbearerAudioProcessorEditor::timerCallback()
{
    const int s = proc.lastString.load(), f = proc.lastFret.load();
    if (s != shownString || f != shownFret) { shownString = s; shownFret = f; repaint(); }
    /* The layer can change behind the editor's back: a host reopening a
       session, or restoring a preset, while this window is open. */
    if (proc.layerSerial.load() != shownLayerSerial) describeLayer();
}

void PallbearerAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(kInk);

    auto top = getLocalBounds().removeFromTop(kNeckH).reduced(10, 8);

    g.setColour(kGold);
    g.setFont(juce::Font(17.0f, juce::Font::plain));
    g.drawText("PALLBEARER", top.removeFromTop(20), juce::Justification::centredLeft);
    g.setColour(kBone.withAlpha(0.55f));
    g.setFont(juce::Font(11.0f));
    g.drawText(juce::String(proc.soundingCount.load()) + " ringing",
               top.removeFromTop(0).withHeight(20).withY(top.getY() - 20),
               juce::Justification::centredRight);

    /* The neck. Six rows at most, low string at the bottom, and a single
       gold dot where the fingering brain put the last note. It is the one
       piece of feedback that is genuinely worth having on screen: it shows
       a decision no other instrument makes. */
    auto neck = top.reduced(0, 2);
    const int rows = 4;
    const float rowH = (float)neck.getHeight() / (float)rows;
    const float nutW = 40.0f;
    const float cellW = (neck.getWidth() - nutW) / (float)(kFrets + 1);

    static const char* names[4] = { "G", "D", "A", "E" };
    for (int r = 0; r < rows; ++r) {
        const float y = neck.getY() + r * rowH + rowH * 0.5f;
        g.setColour(kGold.withAlpha(0.45f));
        g.setFont(juce::Font(10.0f));
        g.drawText(names[r], (int)neck.getX(), (int)(y - 8), (int)nutW - 6, 16,
                   juce::Justification::centredRight);
        g.setColour(kLine);
        g.drawLine(neck.getX() + nutW, y, (float)neck.getRight(), y, 1.0f);
    }
    g.setColour(kGold.withAlpha(0.7f));
    g.drawLine(neck.getX() + nutW, (float)neck.getY(), neck.getX() + nutW, (float)neck.getBottom(), 2.0f);
    for (int f = 1; f <= kFrets; ++f) {
        g.setColour(kLine.withAlpha(0.7f));
        const float x = neck.getX() + nutW + f * cellW;
        g.drawLine(x, (float)neck.getY(), x, (float)neck.getBottom(), 1.0f);
    }

    if (shownString >= 0 && shownFret >= 0 && shownFret <= kFrets) {
        const int rowFromTop = juce::jlimit(0, rows - 1, (rows - 1) - shownString);
        const float y = neck.getY() + rowFromTop * rowH + rowH * 0.5f;
        const float x = neck.getX() + nutW + (shownFret + 0.5f) * cellW - (shownFret == 0 ? cellW * 0.5f : 0.0f);
        g.setColour(kGold);
        g.fillEllipse(x - 6.0f, y - 6.0f, 12.0f, 12.0f);
        g.setColour(kGoldHi.withAlpha(0.35f));
        g.fillEllipse(x - 10.0f, y - 10.0f, 20.0f, 20.0f);
    }

    g.setColour(kBlood.withAlpha(0.5f));
    g.drawLine(0.0f, (float)kNeckH, (float)getWidth(), (float)kNeckH, 1.0f);
}

void PallbearerAudioProcessorEditor::resized()
{
    auto b = getLocalBounds();
    b.removeFromTop(kNeckH);
    auto strip = b.removeFromTop(kLayerH).reduced(10, 7);
    loadButton.setBounds(strip.removeFromLeft(150));
    strip.removeFromLeft(6);
    clearButton.setBounds(strip.removeFromLeft(60));
    strip.removeFromLeft(10);
    layerLine.setBounds(strip);
    generic.setBounds(b);
}
