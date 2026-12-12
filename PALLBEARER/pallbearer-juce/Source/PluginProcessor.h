/* PALLBEARER — PluginProcessor.h
   The processor owns no DSP of its own: it translates parameters and MIDI
   into calls on pallbearer::PallbearerCore, which is the same code the
   browser instrument runs and the same code the parity gate proves.

   The estate's first INSTRUMENT rather than effect, so three things differ
   from AUTOPSY/RIGOR/CASKET: it accepts MIDI, it has no input bus, and its
   state carries a version stamp from day one — NECROPHONE's round-15 note
   is emphatic that a stamp cannot be added retroactively once anyone has
   saved a real session, so it goes in before the first save, not after. */
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PallbearerCore.h"
#include "Parameters.h"
#include <memory>
#include <vector>
#include <atomic>

class PallbearerAudioProcessor : public juce::AudioProcessor
{
public:
    PallbearerAudioProcessor();
    ~PallbearerAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "PALLBEARER"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }

    /* A string set to a twelve-second decay is genuinely still sounding
       twelve seconds after the last note, and a host that trims the tail
       will cut it off. Report the worst case the parameter range allows. */
    double getTailLengthSeconds() const override { return 12.0; }

    /* THE FACTORY PATCHES, as host programs (2026-12-12). Program 0 is
       "Init", every parameter at its default, which is what a fresh
       instance sounds like, so the host's preset menu tells the truth
       before anybody touches it. Programs 1..N are patches/factory.json,
       compiled in as FactoryPatches.h by pallbearer_sync.js: the same nine
       voices as the browser's buttons, the same values its sanitize()
       produced. Choosing one sets every parameter through the host
       (setValueNotifyingHost), so automation and undo see it. Factory
       names cannot be changed from a host; a person's own patches are the
       host's own preset files, which getStateInformation already serves. */
    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    /* THE ATTACK LAYER. The recorded transient behind the hybrid and sampled
       paths. This is the seam a loader calls; since 2026-12-06 the plugin has
       one, loadAttackLayerFile below, behind the editor's button and its drop.
       Data is mono, at its own rate `sr`, recorded at MIDI note `root`, the
       same three things the browser instrument posts to its worklet. An
       empty vector clears the layer. Message thread only. Returns false and
       changes nothing if the layer is not one the core can play. */
    bool setAttackLayer(std::vector<double> data, double sr, double root);
    bool hasAttackLayer() const;
    /* a copy, made outside the lock: for tests and for an editor to draw */
    void copyAttackLayer(std::vector<double>& data, double& sr, double& root) const;
    /* how long the loaded layer is and what note it was recorded at; false
       when there is none. Cheap: it copies no samples. */
    bool attackLayerInfo(double& seconds, double& root) const;

    /* THE LOADER (2026-12-06). Reads an audio file, sums it to mono, trims it
       to the attack and detects its root exactly as the browser instrument
       does (LayerLoader.h), then hands the result to setAttackLayer. Message
       thread only. On any failure the layer already loaded is left alone and
       `message` says why, in words fit to show the player. */
    struct LayerLoad {
        bool ok = false;
        juce::String message;
        double seconds = 0.0;
        int root = 33;
        bool confident = false;
    };
    LayerLoad loadAttackLayerFile(const juce::File& file);
    /* the file types the loader can read on this machine, for a file chooser */
    static juce::String layerFileWildcard();
    /* An attack is over in well under a second. A file longer than this is
       read only this far, so a dropped album cannot stall the host. */
    static constexpr double kMaxLayerFileSeconds = 120.0;
    /* Rises every time the layer changes (a load, a clear, a session reopen),
       so an open editor can notice without holding anything. */
    std::atomic<int> layerSerial{ 0 };

    /* Bounds a stored layer must meet before it is played or restored. The
       browser trims to 0.6 s of attack; ten seconds at the highest rate a
       host offers is far beyond any attack and still a bounded session. */
    static constexpr int kMaxLayerSamples = 384000 * 10;

    juce::AudioProcessorValueTreeState apvts;

    /* The editor reads these to draw the neck. Written on the audio thread,
       read on the message thread, so they are atomics rather than a struct —
       a torn read here is a wrong dot on a diagram, not a click, but there
       is no reason to tolerate it. */
    std::atomic<int> lastString{ -1 };
    std::atomic<int> lastFret{ -1 };
    std::atomic<int> lastNote{ -1 };
    std::atomic<int> soundingCount{ 0 };

private:
    std::unique_ptr<pallbearer::PallbearerCore> core;
    double currentSr = 48000.0;
    int currentProgram = 0;                 // message thread only

    /* Scratch in double, because the core is a double engine and converting
       per sample inside the render loop would both cost more and put a
       float rounding step in the middle of a parity-proven signal path. */
    std::vector<double> scratchL, scratchR;

    /* The layer's storage. A LayerStore is IMMUTABLE once built: nobody ever
       writes to one after setAttackLayer has made it, so any thread holding a
       reference may read it with no lock at all. `layerLock` guards only the
       POINTERS, and is held for a pointer copy, never for a copy of samples.

       `layerShared` is the layer the session has. The audio thread keeps its
       own reference, `layerAudio`, refreshed by try-lock at the top of each
       block; when the try fails (a host saving the session, an editor
       drawing) it keeps playing the layer it already has. Until 2026-11-23
       a failed try handed the core no layer for that block, and the core
       ends a sampled attack for good the moment it sees none, so a save
       during a note cut the attack off. A save must never be audible.

       NOTHING IS FREED ON THE AUDIO THREAD. Every store is also held in
       `layerKeep`, which only the message thread edits, so the audio
       thread's reference is never the last one and dropping it is a
       decrement, not a free. setAttackLayer prunes `layerKeep` of stores
       nobody else holds, under the lock (where the audio thread cannot be
       changing its reference), and frees them after letting go of it. */
    struct LayerStore {
        std::vector<double> data;
        pallbearer::AttackLayer view;
    };
    using LayerRef = std::shared_ptr<const LayerStore>;
    LayerRef layerShared;                   // guarded by layerLock
    LayerRef layerAudio;                    // audio thread only; repointed under layerLock
    std::vector<LayerRef> layerKeep;        // guarded by layerLock; edited off the audio thread
    mutable juce::SpinLock layerLock;
    LayerRef currentLayer() const;          // a reference, taken under the lock

    /* tests/state_roundtrip.cpp holds the lock on purpose, to be the host
       that saves at the worst moment. Nothing in the plugin uses this. */
    friend struct PallbearerTestAccess;

    void pushParameters();
    void handleMidi(const juce::MidiMessage& m);

    /* Cached so we only rebuild filters and re-prime strings when something
       that actually needs it has moved. Comparing floats for equality is
       correct here: these are the exact values the host last gave us. */
    float lastTuningIdx = -1.f, lastBodyF = -1.f, lastBodyQ = -1.f, lastWood = -1.f;
    float lastCoilF = -1.f, lastCoilQ = -1.f, lastTone = -1.f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PallbearerAudioProcessor)
};
