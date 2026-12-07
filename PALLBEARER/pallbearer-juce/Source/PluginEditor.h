/* PALLBEARER — PluginEditor.h
   Deliberately plain. The bespoke face is a CI-loop job: writing a rich
   editor without a compiler is exactly how NECROPHONE's round-15 note says
   not to spend a session. This one is generic sliders plus a neck diagram,
   which is enough to play and enough to see the fingering brain working. */
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"

class PallbearerAudioProcessorEditor : public juce::AudioProcessorEditor,
                                       public juce::FileDragAndDropTarget,
                                       private juce::Timer
{
public:
    explicit PallbearerAudioProcessorEditor(PallbearerAudioProcessor&);
    ~PallbearerAudioProcessorEditor() override = default;

    void paint(juce::Graphics&) override;
    void resized() override;

    /* A recording dropped anywhere on the plugin becomes the attack layer,
       the same as the browser instrument's drop zone. */
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

private:
    void timerCallback() override;

    /* THE LAYER STRIP (2026-12-06). One row between the neck and the
       sliders: load a recording, clear it, and a line saying what is loaded.
       Until this existed the hybrid and sampled paths could only be reached
       from a session some other build had saved. */
    void chooseLayerFile();
    void loadLayer(const juce::File& file);
    void clearLayer();
    void describeLayer();                       // what is loaded, from the processor
    void say(const juce::String& text, bool warn);

    PallbearerAudioProcessor& proc;
    juce::GenericAudioProcessorEditor generic;
    juce::TextButton loadButton { "Load attack layer..." };
    juce::TextButton clearButton { "Clear" };
    juce::Label layerLine;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::TooltipWindow tooltips { this };
    int shownString = -1, shownFret = -1;
    int shownLayerSerial = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PallbearerAudioProcessorEditor)
};
