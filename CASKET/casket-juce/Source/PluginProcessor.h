/* CASKET — PluginProcessor.h
   Twenty-two parameters (this comment said eighteen for months while the
   layout said twenty-two — the count is now gated by casket_plugin_test.js
   against the layout itself, so prose can no longer drift from it).
   AUTOPSY needed 146; a limiter is a knob and a promise.
   Three things here are not boilerplate:
     - latency is reported from the SAME pure function the browser and the
       parity gate use, so the host, the harness and the instrument can
       never disagree about it;
     - vigil, lining and style are STRUCTURAL. Changing them reallocates
       the gain path and moves the reported latency, so they are handled
       off the audio thread rather than per block;
     - the editor NEVER touches the engine. Meters and the trace cross to
       the message thread as whole snapshots through Handoff<T> (see the
       long comment in CasketCore.h), and the reset button crosses back as
       an atomic epoch the audio thread services. Before 2026-08-18 the
       editor's 30 Hz timer called engine.meters()/trace() directly while
       processBlock was writing the same fields — a data race over the
       Meter's ~1,500 doubles that no single-threaded harness could see. */
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "CasketCore.h"

class CasketProcessor : public juce::AudioProcessor {
public:
    CasketProcessor();
    ~CasketProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "CASKET"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    /* THE FACTORY ARRANGEMENTS, published as host programs (2026-12-12).
       Until today getNumPrograms() said 1, so a host's preset menu offered
       nothing while the plugin carried five recipes. A program IS an
       arrangement: the same five names, in the same index order as the
       `style` choice, and selecting one goes through applyArrangement() —
       the whole recipe, as eight host-visible parameter gestures, exactly
       what a pick from the dropdown does. Not a second code path.
       The program number is remembered in the saved state, and restoring
       it NEVER re-applies the recipe (CASKET_ARCHITECTURE.md §16: a
       restored session must not have its tweaked knobs stomped). */
    int getNumPrograms() override { return casket::NUM_ARRANGEMENTS; }
    int getCurrentProgram() override { return currentProgram.load(std::memory_order_relaxed); }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    /* factory names are fixed: renaming "Lead" would make the program
       menu and the arrangement box disagree about what Lead is */
    void changeProgramName(int, const juce::String&) override {}

    /* Apply an arrangement's WHOLE recipe (see the .cpp). Called by the
       editor's arrangement box and by setCurrentProgram, so a host program
       change and a user pick are the same event. `notifyHost` asks the host
       to re-read the current program name; it is false when the host is the
       one that asked. */
    void applyArrangement(int styleIndex, bool notifyHost = true);
    static const juce::StringArray& arrangementNames();

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    casket::State buildState() const;
    double currentSampleRate() const { return sr; }

    /* ---- the seam to the editor (message thread) ----
       All three are snapshot/request operations now; none touches the
       engine. A declined Handoff read (publishes overtook the copy —
       rare at 30 Hz against ~100 publishes/s, but possible) keeps the
       last good frame rather than handing the editor a torn one. */
    void latestMeters(casket::Meters& m) {
        metersPub.read(lastMeters);      /* on decline, lastMeters keeps the previous frame */
        m = lastMeters;
    }
    void latestTrace(casket::Trace& t) {
        /* Only a SUCCESSFUL read consumes the accumulator: the epoch bump
           asks the audio thread to clear peaks the editor has now drawn.
           Bumping on a declined read would discard peaks nobody saw. */
        if (tracePub.read(lastTrace))
            traceResetReq.fetch_add(1, std::memory_order_release);
        t = lastTrace;
    }
    /* Takes effect at the start of the next audio block rather than
       instantly — the price of the message thread never touching the
       engine, and invisible at any human timescale. */
    void resetMeters() { meterResetReq.fetch_add(1, std::memory_order_release); }
    /* THE RANGE. Same snapshot discipline as the meters; published about
       once a second rather than per block, because the chart is a
       distribution over a 3 s window and redrawing it faster shows nothing
       new. Returns false until the short-term window has filled, so the
       editor can say "listening…" instead of drawing an empty axis. */
    bool latestHistogram(casket::Hist& h) {
        histPub.read(lastHist);
        h = lastHist;
        return lastHist.any;
    }

    /* The rate the host prepared us at, for the editor's benefit only —
       a latency in samples means nothing at a glance and everything once
       it is also in milliseconds, and converting needs the rate.

       ATOMIC for the same reason `lat` in CasketCore.h is: it is written
       in prepareToPlay and read from the editor's 30 Hz timer, which are
       different threads. The window is tiny (the rate moves only when a
       host re-prepares) and the consequence of a torn read would be one
       wrong frame of a text label — but "the race is small and the
       symptom is cosmetic" is the argument that left five doubles
       unsynchronised in this very file until 2026-08-18, and it was wrong
       then. Relaxed ordering: nothing else is published through it. */
    double rate() const { return sr.load(std::memory_order_relaxed); }

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    void refreshLatency();

    /* The largest run of samples we ever hand the engine in one call.
       Anything longer is chunked. 8192 is comfortably above every host
       block size in practice while keeping the scratch under 256 kB. */
    static const int MAX_CHUNK = 8192;

    casket::Engine engine;
    std::atomic<double> sr { 48000.0 };
    /* the host-facing program number. Starts on Velvet because the layout's
       defaults ARE Velvet's recipe (casket_plugin_test.js asserts that), so
       a fresh instance reporting program 1 is telling the truth. */
    std::atomic<int> currentProgram { casket::VELVET };
    int lastLatency = 0;
    /* scratch doubles — the core is double throughout and JUCE hands us
       floats; converting per block keeps the DSP identical to the JS */
    std::vector<double> dL, dR, oL, oR;

    /* ---- the audio→UI seam ----
       Snapshots cross via Handoff (audio publishes, editor copies).
       Requests cross back as monotonic epochs (editor bumps, audio
       services at the next block). The trace needs the extra accumulator
       because engine.trace() resets on read: reading it per block on the
       audio thread would hand the editor only the LAST block's peaks,
       when the scrolling display needs peaks since the last frame —
       so the audio thread accumulates across blocks and clears only when
       the editor says it has drawn them. */
    casket::Handoff<casket::Meters> metersPub;
    casket::Handoff<casket::Trace>  tracePub;
    casket::Handoff<casket::Hist>   histPub;
    casket::Meters lastMeters {};        /* message thread only */
    casket::Trace  lastTrace {};         /* message thread only */
    casket::Hist   lastHist {};          /* message thread only */
    casket::Trace  traceAcc {};          /* audio thread only */
    /* ~1 s between histogram publishes, counted in samples on the audio
       thread — the same throttle the browser uses, for the same reason:
       building the snapshot every block would be work nobody can see. */
    int histCount = 0;
    std::atomic<unsigned> traceResetReq {0}, meterResetReq {0};
    unsigned traceResetSeen = 0, meterResetSeen = 0;   /* audio thread only */

    /* emptyTrace() and foldTrace() moved to CasketCore.h 2026-08-19 — they
       are JUCE-free rules about what the meter shows, and living here put
       them out of reach of any test. */
    static casket::Trace emptyTrace() { return casket::emptyTrace(); }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CasketProcessor)
};
