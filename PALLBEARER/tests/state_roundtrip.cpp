/* PALLBEARER: does a session save carry the attack layer?
   tests/state_roundtrip.cpp

   The real processor, not a model of it: PluginProcessor.cpp compiled
   against real JUCE, driven through the exact calls a host makes.

     A  load a layer, set the sampled path (strGain 0, atkGain 0.8)
     A  getStateInformation      (the host saves the session)
     B  a fresh processor, setStateInformation   (the host reopens it)
     A and B each play the same note; the two renders must be bit-identical
     and not silent.

   Before the fix, B reopened with no layer and the sampled patch was
   silent, which is the README's "reloads silent", reproduced rather than
   described.

   SECTION V (2026-11-23): a save DURING a note. processBlock only ever
   tries the layer lock. This test is the host that holds it at the worst
   moment, deterministically, through PallbearerTestAccess (a friend of the
   processor that nothing in the plugin uses). The note must render
   bit-identical to one nobody interrupted. Against the code before the fix
   this section fails: the first contended block ended the sampled attack
   for good.

   BUILD (no host, no listening; about two minutes the first time):
     cmake -S PALLBEARER/pallbearer-juce -B <dir> -DPALLBEARER_TESTS=ON \
           -DFETCHCONTENT_SOURCE_DIR_JUCE=<a JUCE 7.0.12 checkout>
     cmake --build <dir> --target PallbearerStateTest
     <dir>/PallbearerStateTest_artefacts/PallbearerStateTest
   (under Release/ or Debug/ when a build type is given, which is why CI
   finds the binary rather than naming it). CI runs exactly this in the
   macOS job of .github/workflows/pallbearer.yml.

   SECTIONS VII and VIII (2026-12-06): THE LOADER. Until now nothing in the
   plugin could fill the seam; the editor has a button and a drop for it.
   VII holds the trim and the root detection (LayerLoader.h) to the numbers
   the BROWSER's own code produced for the same three signals, measured by
   running pallbearer.html's trimToAttack and the core's estimateF0 in Node.
   VIII writes real WAV files and loads them through loadAttackLayerFile,
   the call the button makes, including the files it must refuse.

   SECTION IX (2026-12-12): THE FACTORY PROGRAMS. The host's preset menu is
   patches/factory.json compiled in as FactoryPatches.h. The expected values
   here are read from the JSON itself, found beside this file through
   __FILE__, so the generated header is held to its source rather than to
   itself. Choosing a program must set real parameters, change the sound,
   survive a session save, and refuse an index off the list.          */
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "../pallbearer-juce/Source/PluginProcessor.h"
#include "../pallbearer-juce/Source/LayerLoader.h"
#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

/* The test's hand on the processor's private lock and its keep list. */
struct PallbearerTestAccess {
    static void lock(PallbearerAudioProcessor& p)   { p.layerLock.enter(); }
    static void unlock(PallbearerAudioProcessor& p) { p.layerLock.exit(); }
    static int kept(PallbearerAudioProcessor& p)    { return (int)p.layerKeep.size(); }
    static long audioRefs(PallbearerAudioProcessor& p) { return p.layerAudio ? p.layerAudio.use_count() : 0; }
};

static int pass = 0, fail = 0;
static void ok(const char* name, bool cond, const juce::String& detail = {})
{
    if (cond) ++pass; else ++fail;
    std::printf("  %s %s%s%s\n", cond ? "\xE2\x9C\x93" : "\xE2\x9C\x97", name,
                detail.isEmpty() ? "" : "   ", detail.toRawUTF8());
}

static void setParam(PallbearerAudioProcessor& p, const char* id, float value)
{
    auto* prm = p.apvts.getParameter(id);
    jassert(prm != nullptr);
    prm->setValueNotifyingHost(prm->convertTo0to1(value));
}

/* a deterministic struck-wire transient: decaying partials plus a click */
static std::vector<double> makeLayer(int n, double sr)
{
    std::vector<double> d((size_t)n);
    std::uint32_t s = 0x2545F491u;
    for (int i = 0; i < n; ++i) {
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        const double t = i / sr, noise = (double)(s & 0xFFFF) / 32768.0 - 1.0;
        d[(size_t)i] = std::exp(-t * 9.0) * (0.5 * std::sin(6.283185307179586 * 82.4 * t)
                     + 0.25 * std::sin(6.283185307179586 * 164.8 * t))
                     + std::exp(-t * 120.0) * 0.3 * noise;
    }
    return d;
}

/* `contended(b)` true: block b is rendered while somebody else holds the
   layer lock, so processBlock's try fails. `between(b)` runs after block b,
   on this thread, the way a host calls into a plugin between callbacks. */
static std::vector<float> playNote(PallbearerAudioProcessor& p, int blocks,
                                   const std::function<bool(int)>& contended = {},
                                   const std::function<void(int)>& between = {})
{
    const int bs = 256;
    juce::AudioBuffer<float> buf(2, bs);
    std::vector<float> out;
    for (int b = 0; b < blocks; ++b) {
        juce::MidiBuffer midi;
        if (b == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 40, (juce::uint8)110), 0);
        const bool held = contended && contended(b);
        if (held) PallbearerTestAccess::lock(p);
        p.processBlock(buf, midi);
        if (held) PallbearerTestAccess::unlock(p);
        if (between) between(b);
        const float* L = buf.getReadPointer(0);
        out.insert(out.end(), L, L + bs);
    }
    return out;
}

/* A plucked note with silence in front of it: what a player would record.
   The same formula, term for term, as the Node script that measured the
   browser's answers below. */
static std::vector<double> makeNote(double sr, double lead, double secs, double hz)
{
    const int n = (int)std::floor((lead + secs) * sr), L = (int)std::floor(lead * sr);
    std::vector<double> d((size_t)n, 0.0);
    for (int i = L; i < n; ++i) {
        const double t = (i - L) / sr;
        d[(size_t)i] = std::exp(-t * 3.0) * (0.6 * std::sin(6.283185307179586 * hz * t)
                                             + 0.2 * std::sin(6.283185307179586 * 2 * hz * t));
    }
    return d;
}

static bool near(double a, double b, double rel) { return std::fabs(a - b) <= rel * std::fabs(b); }

static bool writeWav(const juce::File& f, const std::vector<double>& mono, double sr, int chans)
{
    f.deleteFile();
    auto stream = std::make_unique<juce::FileOutputStream>(f);
    if (!stream->openedOk()) return false;
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(stream.get(), sr, (unsigned int)chans, 24, {}, 0));
    if (w == nullptr) return false;
    stream.release();                                   // the writer owns it now
    juce::AudioBuffer<float> buf(chans, (int)mono.size());
    for (int ch = 0; ch < chans; ++ch)
        for (int i = 0; i < (int)mono.size(); ++i) buf.setSample(ch, i, (float)mono[(size_t)i]);
    return w->writeFromAudioSampleBuffer(buf, 0, (int)mono.size());
}

static double rms(const std::vector<float>& v)
{
    double s = 0; for (float x : v) s += (double)x * x;
    return std::sqrt(s / juce::jmax<size_t>(1, v.size()));
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juce;   // apvts wants a message manager
    const double SR = 48000.0, LAYER_SR = 44100.0, ROOT = 40.0;
    const auto data = makeLayer(26460, LAYER_SR);

    std::printf("\n-- I . the seam itself\n");
    PallbearerAudioProcessor a;
    a.prepareToPlay(SR, 256);
    ok("a fresh processor has no attack layer", !a.hasAttackLayer());
    ok("a layer with a NaN in it is refused", !a.setAttackLayer({ 0.1, std::nan(""), 0.2 }, LAYER_SR, ROOT));
    ok("a layer at an absurd rate is refused", !a.setAttackLayer(data, 10.0, ROOT));
    ok("a refused layer leaves the processor without one", !a.hasAttackLayer());
    ok("a real layer is accepted", a.setAttackLayer(data, LAYER_SR, ROOT));
    setParam(a, "strGain", 0.0f);
    setParam(a, "atkGain", 0.8f);

    std::printf("\n-- II . the session round trip\n");
    juce::MemoryBlock saved;
    a.getStateInformation(saved);
    ok("the saved state is not empty", saved.getSize() > 0, juce::String((int)saved.getSize()) + " bytes");

    PallbearerAudioProcessor b;
    b.prepareToPlay(SR, 256);
    b.setStateInformation(saved.getData(), (int)saved.getSize());

    std::vector<double> bd; double bsr = 0, broot = 0;
    b.copyAttackLayer(bd, bsr, broot);
    ok("the reopened session HAS the attack layer", b.hasAttackLayer());
    ok("every sample came back bit-exact", bd == data,
       juce::String((int)bd.size()) + " of " + juce::String((int)data.size()));
    ok("its own sample rate came back", bsr == LAYER_SR, juce::String(bsr));
    ok("its root note came back", broot == ROOT, juce::String(broot));
    ok("the parameters came back too",
       b.apvts.getRawParameterValue("atkGain")->load() == a.apvts.getRawParameterValue("atkGain")->load()
       && b.apvts.getRawParameterValue("strGain")->load() == 0.0f);

    std::printf("\n-- III . and it SOUNDS the same\n");
    const auto ra = playNote(a, 120), rb = playNote(b, 120);
    ok("the saved patch is not silent (the sampled path is live)", rms(ra) > 1e-4, juce::String(rms(ra), 6));
    ok("the reopened patch is not silent", rms(rb) > 1e-4, juce::String(rms(rb), 6));
    ok("the two renders are bit-identical", ra == rb);

    std::printf("\n-- IV . what must NOT come back\n");
    PallbearerAudioProcessor c;
    c.prepareToPlay(SR, 256);
    juce::MemoryBlock plain;
    c.getStateInformation(plain);
    PallbearerAudioProcessor d2;
    d2.prepareToPlay(SR, 256);
    d2.setAttackLayer(data, LAYER_SR, ROOT);
    d2.setStateInformation(plain.getData(), (int)plain.getSize());
    ok("a session saved WITHOUT a layer clears one on load", !d2.hasAttackLayer());
    {
        auto xml = juce::AudioProcessor::getXmlFromBinary(plain.getData(), (int)plain.getSize());
        ok("a layer-less session is still stamped version 1, readable by every build",
           xml != nullptr && (int)xml->getIntAttribute("pallbearerVersion") == 1);
        auto xl = juce::AudioProcessor::getXmlFromBinary(saved.getData(), (int)saved.getSize());
        ok("a session WITH a layer is stamped version 2", xl != nullptr && xl->getIntAttribute("pallbearerVersion") == 2);
    }
    {
        /* the stored layer is a child of the saved tree; it must not leak into
           apvts' own state, or every later save would carry two */
        juce::MemoryBlock again;
        b.getStateInformation(again);
        auto xml = juce::AudioProcessor::getXmlFromBinary(again.getData(), (int)again.getSize());
        int layers = 0;
        if (xml) for (auto* e : xml->getChildIterator()) if (e->hasTagName("AttackLayer")) ++layers;
        ok("saving a reopened session writes exactly one layer", layers == 1, juce::String(layers));
    }
    {
        /* a corrupt layer in a saved session is dropped, the parameters kept */
        auto xml = juce::AudioProcessor::getXmlFromBinary(saved.getData(), (int)saved.getSize());
        if (xml) if (auto* e = xml->getChildByName("AttackLayer")) e->setAttribute("sr", 3.0);
        juce::MemoryBlock bad;
        if (xml) juce::AudioProcessor::copyXmlToBinary(*xml, bad);
        PallbearerAudioProcessor e2;
        e2.prepareToPlay(SR, 256);
        e2.setStateInformation(bad.getData(), (int)bad.getSize());
        ok("a corrupt stored layer is refused, not played", !e2.hasAttackLayer());
        ok("and the rest of that session still loads", e2.apvts.getRawParameterValue("strGain")->load() == 0.0f);
    }

    std::printf("\n-- V . a save during a note changes nothing that is heard\n");
    {
        auto fresh = [&](PallbearerAudioProcessor& p) {
            p.prepareToPlay(SR, 256);
            p.setAttackLayer(data, LAYER_SR, ROOT);
            setParam(p, "strGain", 0.0f);
            setParam(p, "atkGain", 0.8f);
        };
        PallbearerAudioProcessor q0; fresh(q0);
        const auto ref = playNote(q0, 120);
        ok("the uninterrupted note is not silent", rms(ref) > 1e-4, juce::String(rms(ref), 6));
        /* the attack is still sounding in the blocks about to be contended,
           or this section would prove nothing */
        double mid = 0; for (int i = 256 * 3; i < 256 * 9; ++i) mid += (double)ref[(size_t)i] * ref[(size_t)i];
        ok("the attack is still sounding where the lock will be held", mid > 1e-6, juce::String(mid, 6));

        PallbearerAudioProcessor q1; fresh(q1);
        const auto r1 = playNote(q1, 120, [](int b) { return b >= 3 && b < 9; });
        ok("blocks rendered while the lock is HELD ELSEWHERE are bit-identical", r1 == ref);

        PallbearerAudioProcessor q2; fresh(q2);
        int saves = 0; size_t savedBytes = 0;
        const auto r2 = playNote(q2, 120, {}, [&](int b) {
            if (b % 2 == 0 && b < 40) { juce::MemoryBlock m; q2.getStateInformation(m); ++saves; savedBytes = m.getSize(); }
        });
        ok("twenty real saves between blocks of the note are bit-identical", r2 == ref,
           juce::String(saves) + " saves, " + juce::String((int)savedBytes) + " bytes each");
        ok("and a save made mid-note is the same session as one made at rest", savedBytes == saved.getSize());

        /* contended from the very first block: prepareToPlay has already put
           the layer in the audio thread's hand, so even that note has it */
        PallbearerAudioProcessor q3;
        q3.setAttackLayer(data, LAYER_SR, ROOT);
        setParam(q3, "strGain", 0.0f);
        setParam(q3, "atkGain", 0.8f);
        q3.prepareToPlay(SR, 256);
        const auto r3 = playNote(q3, 120, [](int) { return true; });
        ok("a session loaded before playback plays its layer even if the lock is NEVER free", r3 == ref);

        /* the one case a try-lock cannot rescue, stated rather than hidden:
           a layer loaded while audio is running reaches the audio thread at
           the first block whose try succeeds, and not before */
        PallbearerAudioProcessor q4; fresh(q4);
        const auto r4 = playNote(q4, 120, [](int b) { return b == 0; });
        ok("(known limit) a layer loaded DURING playback is not heard until one try succeeds",
           rms(r4) < rms(ref) * 0.01, juce::String(rms(r4), 6));
    }

    std::printf("\n-- VI . the audio thread never frees a layer\n");
    {
        PallbearerAudioProcessor r;
        r.prepareToPlay(SR, 256);
        juce::AudioBuffer<float> buf(2, 256);
        auto block = [&] { juce::MidiBuffer m; r.processBlock(buf, m); };
        const auto other = makeLayer(4000, LAYER_SR);

        r.setAttackLayer(data, LAYER_SR, ROOT);
        block();                                         // the audio thread now plays layer 1
        ok("a loaded layer is kept alive off the audio thread", PallbearerTestAccess::kept(r) == 1);
        r.setAttackLayer(other, LAYER_SR, ROOT);          // layer 1 replaced while still being played
        ok("a replaced layer the audio thread still plays is NOT freed", PallbearerTestAccess::kept(r) == 2);
        block();                                         // the audio thread lets go of layer 1
        ok("when the audio thread moves on, it was not the last holder",
           PallbearerTestAccess::kept(r) == 2 && PallbearerTestAccess::audioRefs(r) >= 2,
           juce::String((int)PallbearerTestAccess::audioRefs(r)) + " holders of the one it plays");
        r.setAttackLayer({}, LAYER_SR, ROOT);             // cleared: layer 1 can go, layer 2 is still played
        ok("the next load frees the abandoned layer, on the calling thread", PallbearerTestAccess::kept(r) == 1);
        ok("clearing reports no layer at once", !r.hasAttackLayer());
        block();
        r.setAttackLayer({}, LAYER_SR, ROOT);
        ok("and once nothing plays the last one, nothing is kept", PallbearerTestAccess::kept(r) == 0);
    }

    std::printf("\n-- VII . the loader's arithmetic, against the browser's own answers\n");
    {
        /* sr, silence in front, note length, pitch; then what Node printed
           for pallbearer.html's trimToAttack and the core's estimateF0. */
        struct Case { double sr, lead, secs, hz; int len; double sum, f0; int root; };
        const Case cases[] = {
            { 48000.0, 0.20, 1.5,  55.0, 28800,  98.520970980772589,  55.160709642933895, 33 },
            { 44100.0, 0.05, 1.0, 110.0, 26460,  45.016908215141839, 110.11160719879140,  45 },
            { 96000.0, 0.30, 1.2,  82.4, 57600, 129.51624682718884,   82.571215850355983, 40 },
        };
        for (const auto& c : cases) {
            const auto mono = makeNote(c.sr, c.lead, c.secs, c.hz);
            pallbearer::LayerFromAudio L;
            const bool made = pallbearer::layerFromMono(mono, c.sr, L);
            double sum = 0; for (double v : L.data) sum += v;
            long a = (long)std::floor(c.sr * 0.06), e = juce::jmin<long>((long)L.data.size(), a + 16384);
            const double f0 = made ? pallbearer::estimateF0(L.data.data() + a, e - a, c.sr, 28.0, 400.0) : 0.0;
            const juce::String tag = juce::String(c.hz, 1) + " Hz at " + juce::String((int)c.sr);
            ok(("trimmed to the browser's length: " + tag).toRawUTF8(), made && (int)L.data.size() == c.len,
               juce::String((int)L.data.size()) + " samples");
            ok(("the trimmed samples are the browser's: " + tag).toRawUTF8(), near(sum, c.sum, 1e-9),
               "sum " + juce::String(sum, 12));
            ok(("the pitch estimate is the browser's: " + tag).toRawUTF8(), near(f0, c.f0, 1e-9),
               juce::String(f0, 10) + " Hz");
            ok(("the root is the browser's, and found rather than defaulted: " + tag).toRawUTF8(),
               L.root == c.root && L.confident, "MIDI " + juce::String(L.root));
            ok(("the layer does not end on a step: " + tag).toRawUTF8(), made && L.data.back() == 0.0);
        }
        pallbearer::LayerFromAudio untouched;
        untouched.root = 77;
        ok("a silent recording is refused", !pallbearer::layerFromMono(std::vector<double>(48000, 0.0), 48000.0, untouched));
        ok("a recording too short to use is refused", !pallbearer::layerFromMono(std::vector<double>(20, 0.5), 48000.0, untouched));
        ok("a refusal leaves the caller's layer untouched", untouched.root == 77 && untouched.data.empty());
        pallbearer::LayerFromAudio brief;
        ok("a clip too brief to hear a pitch in still loads", pallbearer::layerFromMono(makeNote(8000.0, 0.0, 0.1, 110.0), 8000.0, brief));
        ok("and its root is the default, said to be a default", brief.root == pallbearer::kLayerDefaultRoot && !brief.confident,
           "MIDI " + juce::String(brief.root));
    }

    std::printf("\n-- VIII . the loader, through real files, the way the button calls it\n");
    {
        const juce::File dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                                   .getChildFile("pallbearer_loader_test_" + juce::String(juce::Random::getSystemRandom().nextInt(1 << 30)));
        dir.createDirectory();
        const juce::File mono = dir.getChildFile("a1_mono.wav"), stereo = dir.getChildFile("a2_stereo.wav"),
                         junk = dir.getChildFile("not_audio.wav"), quiet = dir.getChildFile("silence.wav"),
                         gone = dir.getChildFile("never_written.wav");
        const bool wrote = writeWav(mono, makeNote(48000.0, 0.2, 1.5, 55.0), 48000.0, 1)
                        && writeWav(stereo, makeNote(44100.0, 0.05, 1.0, 110.0), 44100.0, 2)
                        && writeWav(quiet, std::vector<double>(48000, 0.0), 48000.0, 1)
                        && junk.replaceWithText("this is a text file wearing a wav's name");
        ok("the test could write its files", wrote, dir.getFullPathName());

        PallbearerAudioProcessor p;
        p.prepareToPlay(SR, 256);
        const int serial0 = p.layerSerial.load();
        const auto r1 = p.loadAttackLayerFile(mono);
        double secs = 0, root = 0;
        ok("a mono WAV loads", r1.ok && p.hasAttackLayer(), r1.message);
        ok("it is trimmed to the attack", r1.ok && near(r1.seconds, 0.6, 1e-9) && p.attackLayerInfo(secs, root) && near(secs, 0.6, 1e-9),
           juce::String(r1.seconds, 4) + " s");
        ok("its root is found from the file", r1.root == 33 && r1.confident && root == 33.0, "MIDI " + juce::String(r1.root));
        ok("an open editor is told the layer changed", p.layerSerial.load() != serial0);

        setParam(p, "strGain", 0.0f);
        setParam(p, "atkGain", 0.8f);
        ok("the loaded file is what sounds on the sampled path", rms(playNote(p, 40)) > 1e-4);

        juce::MemoryBlock saved;
        p.getStateInformation(saved);
        PallbearerAudioProcessor q;
        q.prepareToPlay(SR, 256);
        q.setStateInformation(saved.getData(), (int)saved.getSize());
        double qsecs = 0, qroot = 0;
        ok("a layer loaded from a file survives the session save", q.attackLayerInfo(qsecs, qroot) && qsecs == secs && qroot == root);

        std::vector<double> before, after; double bsr = 0, broot = 0, asr = 0, aroot = 0;
        p.copyAttackLayer(before, bsr, broot);
        const auto rj = p.loadAttackLayerFile(junk);
        ok("a file that is not audio is refused, with words for the player", !rj.ok && rj.message.isNotEmpty(), rj.message);
        const auto rq = p.loadAttackLayerFile(quiet);
        ok("a silent file is refused", !rq.ok && rq.message.isNotEmpty(), rq.message);
        const auto rg = p.loadAttackLayerFile(gone);
        ok("a file that is not there is refused", !rg.ok && rg.message.isNotEmpty(), rg.message);
        p.copyAttackLayer(after, asr, aroot);
        ok("every refusal left the loaded layer exactly as it was", before == after && bsr == asr && broot == aroot && !before.empty());

        const auto r2 = p.loadAttackLayerFile(stereo);
        ok("a stereo file loads as one mono layer", r2.ok && p.attackLayerInfo(secs, root) && near(secs, 0.6, 1e-9), r2.message);
        ok("a second file replaces the first, at its own root", r2.root == 45 && root == 45.0, "MIDI " + juce::String(r2.root));

        p.setAttackLayer({}, 48000.0, 33.0);
        ok("Clear leaves no layer", !p.attackLayerInfo(secs, root) && !p.hasAttackLayer());
        dir.deleteRecursively();
    }

    std::printf("\n-- IX . the factory programs\n");
    {
        const auto json = juce::JSON::parse(juce::File(__FILE__).getParentDirectory()
                                                .getSiblingFile("patches").getChildFile("factory.json"));
        const auto* list = json.getProperty("patches", juce::var()).getArray();
        ok("patches/factory.json was found beside the test and parsed", list != nullptr && list->size() > 0,
           list ? juce::String(list->size()) + " patches" : juce::String("not found"));
        if (list != nullptr) {
            PallbearerAudioProcessor p, ref;
            p.prepareToPlay(SR, 256);
            ok("programs are Init plus every factory patch", p.getNumPrograms() == 1 + list->size(),
               juce::String(p.getNumPrograms()));
            ok("a fresh instance is on program 0, called Init", p.getCurrentProgram() == 0 && p.getProgramName(0) == "Init");
            bool namesOk = true;
            for (int i = 0; i < list->size(); ++i)
                namesOk = namesOk && p.getProgramName(i + 1) == (*list)[i].getProperty("name", "").toString();
            ok("every program name is the name in the JSON, in order", namesOk);
            ok("a name off the list is empty, not a neighbour's", p.getProgramName(p.getNumPrograms()).isEmpty());

            /* the option keys a host stores as an index, from Parameters.h */
            auto keysFor = [](const juce::String& id) -> juce::StringArray {
                if (id == "tuning") return pallbearer::tuningKeys();
                if (id == "style") return pallbearer::styleKeys();
                if (id == "artic") return pallbearer::articKeys();
                if (id == "pickupInv") return pallbearer::polarityKeys();
                return {};
            };
            /* every parameter: the JSON's value when it names one, the
               default when it does not, exactly as sanitize() reads a delta */
            auto matches = [&](int prog, juce::String& why) {
                const auto patch = (*list)[prog - 1].getProperty("patch", juce::var());
                for (auto* prm : p.getParameters()) {
                    auto* r = dynamic_cast<juce::RangedAudioParameter*>(prm);
                    if (!r) continue;
                    const auto id = r->getParameterID();
                    const float have = p.apvts.getRawParameterValue(id)->load();   // what the core is fed
                    float want = r->convertFrom0to1(r->getDefaultValue());
                    if (patch.hasProperty(id)) {
                        const auto keys = keysFor(id);
                        want = keys.isEmpty() ? (float)(double)patch.getProperty(id, 0.0)
                                              : (float)keys.indexOf(patch.getProperty(id, "").toString());
                    }
                    /* A host stores a parameter as 0..1 in a float, so a
                       value set from outside lands a few ulp from the
                       decimal. The expectation is therefore what a host
                       setting the JSON's value would leave in a second,
                       untouched processor: same quantization, independent
                       source (the JSON, not the generated header). */
                    auto* rr = ref.apvts.getParameter(id);
                    rr->setValueNotifyingHost(rr->convertTo0to1(want));
                    want = ref.apvts.getRawParameterValue(id)->load();
                    if (have != want) { char b[160]; std::snprintf(b, sizeof b, " %.9g vs %.9g (getValue %.9g)", have, want, r->convertFrom0to1(r->getValue())); why = id + juce::String(b); return false; }
                }
                return true;
            };
            bool allOk = true; juce::String why;
            for (int i = 1; i <= list->size() && allOk; ++i) {
                p.setCurrentProgram(i);
                allOk = p.getCurrentProgram() == i && matches(i, why);
                if (!allOk) why = p.getProgramName(i) + ": " + why;
            }
            ok("every program sets every parameter to the JSON's value or its default", allOk, why);

            p.setCurrentProgram(0);
            const auto init = playNote(p, 40);
            p.setCurrentProgram(5);                 // Slap
            const auto slap = playNote(p, 40);
            ok("choosing a program changes the sound", init != slap && rms(slap) > 1e-4,
               "rms " + juce::String(rms(init), 5) + " -> " + juce::String(rms(slap), 5));

            p.setCurrentProgram(0);
            bool atDefault = true;
            for (auto* prm : p.getParameters())
                if (auto* r = dynamic_cast<juce::RangedAudioParameter*>(prm))
                    atDefault = atDefault && r->getValue() == r->getDefaultValue();
            ok("Init after a program puts every parameter back to its default", atDefault && p.getCurrentProgram() == 0);

            p.setCurrentProgram(3);
            juce::MemoryBlock sess;
            p.getStateInformation(sess);
            PallbearerAudioProcessor q;
            q.prepareToPlay(SR, 256);
            q.setStateInformation(sess.getData(), (int)sess.getSize());
            juce::String qwhy;
            ok("a session saved on a program reopens on it, with its values", q.getCurrentProgram() == 3 && [&] {
                   for (int k = 0; k < p.getParameters().size(); ++k)
                       if (p.getParameters()[k]->getValue() != q.getParameters()[k]->getValue()) return false;
                   return true; }());

            p.setCurrentProgram(99);
            p.setCurrentProgram(-1);
            ok("an index off the list is ignored: program and sound unchanged", p.getCurrentProgram() == 3 && matches(3, why), why);

            /* a session written by a build with fewer programs, or by hand */
            auto st = p.apvts.copyState();
            st.setProperty("program", 4000, nullptr);
            juce::MemoryBlock odd;
            if (auto x = st.createXml()) p.copyXmlToBinary(*x, odd);
            q.setStateInformation(odd.getData(), (int)odd.getSize());
            ok("a saved program number off the list reopens as 0, not out of range", q.getCurrentProgram() == 0);
        }
    }

    std::printf("\n%d passed, %d failed\n", pass, fail);
    return fail ? 1 : 0;
}
