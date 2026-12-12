# PALLBEARER

### The bass that carries the weight — fifth of the estate

*Six carry the box. Four carry the song.*

A physically modelled bass instrument. There are no samples in the string: every note
is computed from a vibrating string, a pair of pickups and a resonant body. The whole
instrument is 32 KB of arithmetic where Trilian is 34 GB of recordings.

---

## Why this shape

The obvious target was Spectrasonics Trilian — 21,000 samples, 60-plus basses, the
category benchmark since 2009. It cannot be cloned. It is a recording project needing
instruments nobody here owns and a player nobody here is.

MODO Bass reaches a comparable place from the opposite direction: physics instead of
recordings. That path is pure DSP, which is the thing this estate has already shipped
three times. So PALLBEARER takes the modelled route — and then keeps the door open for
the other two, because the interesting part turned out to be the brain rather than the
sound source.

**The three paths, one instrument:**

| Path | What makes the sound | Status |
|---|---|---|
| **Modelled** | The waveguide alone. Zero megabytes. | Running today |
| **Hybrid** | Waveguide sustain + a short recorded attack layer | **Live** — drop a .wav on the test bed |
| **Sampled** | The attack layer with `strGain` at 0 | **Live** — root pitch detected from the file |

All three share the fingering brain, the voice allocation and the string-stealing rule.
That sharing is the whole argument for doing it this way — the part that makes modelled
bass read as *played* is not the string model, it is the decision about which string.

---

## Files

| File | What it is |
|---|---|
| `pallbearer_core.js` | The DSP. **Single source of truth.** |
| `pallbearer-juce/Source/PallbearerCore.h` | The C++ twin. Follows the JS, never leads it. |
| `pallbearer.html` | The test bed. Self-contained — carries a verbatim copy of NM + core. |
| `pallbearer_sync.js` | Writes that copy, and every other derived copy below. `--check` verifies them all and exits 1 on drift. |
| `patches/factory.json` | **The factory patches.** The one place the nine voices live. Each is a delta from the defaults. |
| `pallbearer_library.js` | Reading and writing patch libraries, and a person's own patches in localStorage. No DOM; embedded in the page by the sync. |
| `pallbearer-juce/Source/FactoryPatches.h` | The factory file for the plugin, **generated** by the sync. The host's programs. |
| `pallbearer-juce/` | The plugin: CMake, `Parameters.h`, processor, editor. First build happens on CI. |
| `pallbearer_test.js` | The harness. **<!--c:pallbearer.pallbearer_test-->240<!--/c--> checks.** |
| `tests/parity_emit.js` · `tests/core_parity.cpp` | The parity gate. **<!--c:pallbearer.parity-->14,275<!--/c--> checks, bit-exact.** |
| `tests/pallbearer_plugin_test.js` | **<!--c:pallbearer.pallbearer_plugin_test-->60<!--/c--> checks** that the DAW parameter list matches the core, and that the plugin's factory programs are the JSON's. |
| `tests/pallbearer_library_test.js` | **<!--c:pallbearer.pallbearer_library_test-->81<!--/c--> checks** on the patch library: the factory file, hostile imports, the user store. |
| `tests/pallbearer_regression.js` | **<!--c:pallbearer.baselines-->22<!--/c--> byte-stable baselines:** eleven phrases, and a twin of each with drive at 0. |
| `tests/pallbearer_fuzz.js` | **94,241 hostile cases.** |
| `tests/pallbearer_cpu.js` | Cost gate. Ratios, minimum-of-seven, 50% tolerance, and a 1x realtime floor. In CI since 2026-12-12 (`--ci`). |
| `tests/underworld_handoff.js` | **25 checks** through the real mastering chain. |
| `tools/build_report.js` | Runs every gate and writes `THE_CARRY.html`. |
| `tools/compile_check.sh` | Compiles the plugin sources against real JUCE headers. Seconds, any platform. |

```
node pallbearer_test.js                    # the harness
node tests/pallbearer_plugin_test.js       # DAW parameter list vs the core
node tests/pallbearer_library_test.js      # the patch library
node tests/pallbearer_regression.js        # byte-stable baselines  (--bless to re-record)
node tests/pallbearer_fuzz.js              # hostile input
node tests/pallbearer_cpu.js               # cost gate            (--ci as CI runs it; --bless only on the baseline's machine)
node tests/underworld_handoff.js           # the seam into AUTOPSY/RIGOR/CASKET
node pallbearer_sync.js                    # after editing patches/factory.json or the library
node pallbearer_sync.js --check            # verify the embeds and FactoryPatches.h
node tools/build_report.js                 # run everything, write THE_CARRY.html

# the parity gate — LAW 1, always
node tests/parity_emit.js
g++ -std=c++17 -O2 -ffp-contract=off -o build/pb_parity tests/core_parity.cpp && ./build/pb_parity
```

Open `pallbearer.html`, press **Wake it up**, then **Connect MIDI** for the P-155.

---

## What the model actually does

**Fractional-delay waveguide.** A plain Karplus-Strong line can only tune to `sr/N`,
so pitch comes out quantised — this is the flaw in NECROPHONE's Bone & Sinew engine,
where `N = round(sr/freq)`. A first-order allpass carries the fractional part.
**Measured worst-case tuning error across the whole range: 0.085 cents.**

Honest note on that: at 48 kHz in the *bass* register, an integer line is only about
0.7 cents off at the top, which is under the melodic JND. The fractional line's real
payoff is elsewhere — fine pitch motion. A 10-cent vibrato at G3 collapses to **4
distinct integer delays across 48 points**; the fractional line moves smoothly. That
is what the harness asserts, because it is what is true.

**Delay budgeting.** The loop is not just the delay line. The fractional allpass, four
dispersion allpasses and the damping one-pole each contribute delay — about ten samples
together, which detunes a high note by tens of cents if ignored. All of them are budgeted
at DC, which pins the fundamental while still letting dispersion stretch the upper
partials. That stretch *is* the inharmonicity a thick wound string is supposed to have.

**Frequency-dependent decay.** Highs die before the fundamental, as on a real string.
Measured over two seconds on an open A: **h1 falls 19.6 dB, h8 falls 24.3 dB, h20 falls
48.9 dB, h30 falls 83.1 dB.** Monotonic in partial number, and asserted as such.

**Pickup comb filtering.** A pickup at fraction *p* from the bridge cannot hear a
harmonic with a node there, so the response has nulls at `k·f0/(2p)`. At p = 0.25 that
erases every even harmonic — which is precisely why a P-Bass in that position sounds
hollow in the mids. This is where instrument character actually lives, more than the
string model. Two pickups, blendable, with switchable polarity for the out-of-phase
J-Bass sound.

**The fingering brain.** `chooseString` picks the way a player would: stay near the
last hand position, take an open string when offered, avoid stealing a ringing string,
lean slightly toward the lower strings. Then the physical rule a sample library cannot
honour — **one string cannot sound two notes.** Play a low E and then the F above it
and the E stops, because on a real bass it must.

**Also modelled:** triangular pluck excitation with the apex at the plucking point,
tension bloom (a hard pluck goes sharp then settles), sympathetic string coupling,
body resonance, five playing styles that fold onto real parameters rather than
branching the DSP.

---

## Interchange

PALLBEARER is standalone but speaks to the rest of the estate.

- **Out, as audio** — *Render .wav* writes 48 kHz stereo. Feed it straight to the
  Underworld, which chains AUTOPSY → RIGOR → CASKET.
- **Out, as a patch** — *Export patch* writes `{instrument, version, patch}`. The patch
  is the flat sanitised parameter object, which is also the unit `setPatch` accepts.
- **Patches, in and out (2026-12-12)** — the page keeps a person's own patches in
  `localStorage` (**Save as**, **Rename**, **Delete**) and writes and reads them as a
  library file (**Export library**, **Import**). The file is
  `{format: "pallbearer-patch-library", version: 1, patches: [{name, patch}]}`, each patch
  a delta from the defaults; *Import* also takes the single-patch file *Export patch*
  writes. Everything read from a file or from `localStorage` goes through `sanitize()`,
  and what it had to change is said on the status line in `describeReport`'s words. An
  import never overwrites: a name that is taken becomes "Name (2)", and a factory name
  cannot be taken at all. A library from a future version is refused, not half-read.
- **In** — `setAttackLayer({data, sr, root})` is the hybrid/sampled hook.
- **In, with its mouth open:** `sanitizeReport(patch)` returns what `sanitize()` returns plus what it had to do to get there: keys it has never heard of, numbers it clamped, choices that were not on the list, values that were not numbers. `sanitize()` is unchanged. The `#p=` link reader calls it and says on the status line what it changed (`describeReport`), seen once in a browser with a deliberately bad link. CORONER's link gate holds the other end: every slip it sends must come back clean.
- **Shared** — consumes `shared/necromath.js` (NM). Does **not** yet use ND; it has no
  dynamics stage of its own, deliberately, because RIGOR and CASKET exist.

---

## Estate laws

- **LAW 2** — every transcendental through NM. Asserted by the harness against the
  comment-stripped source, so a mention of the rule cannot pass for the rule.
- **LAW 3** — no literal closing script tag. Checked in the core, in NM, and by sync.
- **LAW 4** — `nm-src` precedes `core-src`, asserted by byte position.
- **LAW 5** — `isFinite(n) ? n : def`, never `+x || def`. Zero is legal for nearly
  every parameter here and the harness proves it survives.

Both law gates are proved to bite by feeding them a deliberately broken sample.

---

## Three bugs the harness caught, kept as gates

1. **The excitation was written to the wrong end of the ring buffer.** The triangle
   sat at `[0, D)` while the read pointer started at `(size − D)`. Every style rendered
   silence. Now `w` starts at `D` and the test asserts non-silent output per style.

2. **The loop delay ignored its own filters.** Ten samples of uncounted delay, worth
   tens of cents up high. Now budgeted; worst-case error 0.089 cents.

3. **The worklet-scope trap.** `addModule` loads the concatenated NM+core as a *module*,
   where top-level `var` never reaches `globalThis` and there is no `require`. A
   `var NM` in the core would have hoisted a local undefined, shadowed the real one and
   left the engine holding null — **passing every test under node and producing silence
   only in the browser.** Section XII runs the core inside a function body to reproduce
   module scope exactly, and mutation-tests the fix.

A fourth was a *test* fault worth recording: the original brightness check used a
sample-to-sample difference proxy that was measuring the noise floor, reported a 10%
change where the truth was 60 dB, and failed on roughly half of all runs. A flaky test
is usually a badly posed one.

---

## v0.3 — the third pass

Sympathetic coupling through a bridge bus · hand momentum in the fingering brain ·
pickup coil resonance · position-shift noise · a mean-reverting drift walk · dead notes ·
the JUCE plugin body · a plugin-parameter parity gate · a WAV sample loader for the
hybrid path · a CPU cost gate · `THE_CARRY.html`.

**Coupling was wrong the first time, instructively.** v0.2 nudged an envelope. v0.3 routes
each string's bridge output into every other string's delay line — and the first attempt
still measured nothing, because the render loop skips silent strings and **a skipped
string cannot receive anything**. An idle string on a real bass is not absent; it is tuned,
undamped and waiting. `prime()` sets one up at its open pitch without exciting it. That is
also why coupling is the expensive feature: **2.6× the single-string reference**, because
every string now computes every sample whether it was played or not.

**Measured v0.3:** 13,335 parity checks bit-exact at -O0, -O2 and -O3 · without LAW 1,
**8,693 fail, worst 14,301,684 ulp** · 188 assertions · 38 plugin-parity checks ·
94,241 fuzz cases · reference case runs **750× faster than realtime**, heaviest **109×**.

---

## v0.2 — what the second pass added

Attack-layer renderer (all three paths now make sound) · velocity brightness ·
deterministic humanization on a portable xorshift · fret buzz and release noise ·
a three-mode body (air + two wood modes at fixed ratios) · playable articulations
(harmonic / ghost / palm) · the C++ twin · the parity gate · regression baselines ·
the fuzz harness · the Underworld handoff.

**Measured:** worst tuning error **0.085 cents**. Humanize detune **±2.1 cents at full,
mean zero** across 14 notes. Body gain **3.17×** at the first wood ratio, **4.38×** at the
second, **1.01×** at the air mode. Harmonics land **within 40 cents of a true octave**.

**LAW 1, measured here rather than quoted:** without `-ffp-contract=off`, **6,379 of
9,095 parity checks fail, worst 825,202 ulp** — and the first mismatch is `midiToFreq`
at 1 ulp, so the error enters at the very first transcendental and compounds through
the feedback loop. With the flag it is bit-exact at **-O0, -O2 and -O3 alike**. The flag,
not the optimisation level, is what matters.

---

## The drive stage, oversampled (2026-11-23)

This file said for months that the drive stage aliases and wants oversampling. It did,
and it is. The curve is `x/(1+|x|)`, a soft clip, and a clip makes harmonics without
limit; at the sample rate, everything above half of it folds back as tones that belong
to no note.

**What changed.** The curve, and only the curve, runs at twice the sample rate, between
two polyphase IIR half-band filters (six allpass coefficients, flat to 0.45 of the
sample rate, about 80 dB of rejection past 0.55). The transfer curve itself is untouched:
same gain in, same `x/(1+|x|)`, same make-up out. The same arithmetic in the same order
is in `PallbearerCore.h`, and the parity gate holds the stage alone and a phrase that
turns drive on, off and on again mid-note.

**Measured, by section XXV of `pallbearer_test.js`, which prints these on every run.**
A high note driven hard: the top C of a six-string as a steady harmonic series, fifteen
partials to 7.9 kHz, peak 0.8, placed so that every harmonic the curve makes lands on a
multiple of one FFT bin and every alias lands somewhere else. Aliasing is the energy on
the non-harmonic bins, in dB under the harmonic energy.

| drive | below 20 kHz, before | after | to Nyquist, before | after |
|---|---|---|---|---|
| 1.00 | -44.4 dB | **-64.8 dB** | -41.9 dB | **-57.9 dB** |
| 0.50 | -50.9 dB | **-72.5 dB** | -48.1 dB | **-64.2 dB** |
| 0.12 (the default) | -61.1 dB | **-83.5 dB** | -58.1 dB | **-74.4 dB** |

"Before" is the bare curve at the sample rate, which is the stage as it stood. This
is the stage measured ALONE on a synthetic note, not the whole instrument: a real
string is inharmonic and decaying, so its aliases cannot be told from its partials
by bin. The to-Nyquist figure is the smaller one because what is left sits between
20 and 24 kHz, in the filter's transition band.

**Why 2x and not 4x.** 4x was measured in a prototype, not shipped: about -83 dB below
20 kHz at full drive against -65 dB for 2x, for roughly six times the cost of the
stage (a scratch prototype in JS, timed once; a ratio, not a benchmark). For a bass whose tone control defaults to 3.8 kHz, 2x was taken. If the ear
disagrees, 4x is a second pair of filters around this one.

**What it was not allowed to change, and the proof.**
- *A patch that does not use drive renders the same bytes.* At drive 0.001 and below the
  stage is not run at all, as before. Drive defaults to 0.12, so every one of the eleven
  regression phrases passes through the stage and none could show this; each now has a
  twin with drive at 0, blessed on the old core in a commit of its own, and none of the
  eleven twins moved when the stage changed. All eleven originals moved, as they must.
- *The curve.* A held input settles on exactly the old curve's value, to 7e-16.
- *The harmonics it is meant to make.* The same energy in total (0.0007 dB). Per harmonic,
  the strong ones hold to 0.25 dB and the rest to 0.56 dB. That residue is real: the up
  filter is not linear-phase, so the partials reach the curve with their phases turned a
  few degrees, and the curve answers a slightly different wave. It is probably inaudible.
  It is a change in the drive's voice all the same, and it is the thing to listen for.

**Latency.** None is reported, and the plugin has no latency hook in use. The filters
delay the driven signal by 2.4 samples at 100 Hz and 3.0 at 10 kHz (measured, same
section), which is about 0.05 to 0.06 ms at 48 kHz, and only while drive is on. A linear-phase FIR would have
kept the phases still and cost a fixed latency the plugin would then have to report to
the host, switching with the drive knob; that trade was judged worse for an instrument.

**Cost.** On this Mac, `tests/pallbearer_cpu.js`: the cases with drive off did not move;
`everything_on` went from 271x to 215x realtime and `six_string_full` from 189x to 163x.
The gate still passes, and that is not reassurance: its baseline was recorded on
2026-08-17 on a different machine, whose ratios sit far above this Mac's, so it has room
to hide exactly this. **`cpu_baseline.json` was NOT re-blessed**, because a bless from this Mac
would rewrite every ratio from the wrong machine. It wants re-blessing wherever it was
recorded, and it is not a step in `.github/workflows/pallbearer.yml` at all.

**Settled 2026-12-12: this Mac is not that machine, so the baseline stays.** The file
was recorded on 2026-08-17, four days before PALLBEARER was first committed, and its
ratios match no measurement ever taken on this Mac (an Apple M4: coupling_on 2.5x
against the file's 4.27x, on 2026-11-23 and again on 2026-12-12). It came from the
Linux aarch64 sandbox the plugin notes below describe, which cannot be reached, so
nobody can re-bless it where it was recorded. It was left alone on purpose: it is the
higher of the two machines on every heavy case, which is the safe side for a gate that
now also runs on CI runners nobody has measured. The file now says so in a `machine`
field, and `--bless` stamps one from now on.

**The gate is in CI as of 2026-12-12**, as its own job, in a form built for a shared
runner rather than for this Mac: a 1x realtime floor (the one absolute number with the
same meaning everywhere, which is where NECROPHONE ended up after its 2x bar cried wolf),
the existing ratios with 50% headroom, and, under `--ci` only, two fresh re-measurements
of any case over tolerance before it may fail. Both halves were shown to bite: a floor
raised to 1000x failed every case, and a per-sample allocation planted in the coupling
path failed the three cases that couple (over 15x their baseline ratios) and passed the three that do
not. What is still true: it will not catch a 20% regression, and the drive stage's 26%
on `everything_on` remains inside its headroom. Its first run on an x86 runner has not
happened yet; the job prints the machine and node version so the first log says what
the ratios are there.

---

## Still in the ground

- **The plugin is BUILT and installed, and nobody has heard it yet (corrected 2026-12-05).**
  The `macos-15` CI job builds the `.component`, and on 2026-12-05 it was also built on
  Ben's Mac, installed as AU and VST3, and passed `auval -v aumu Pbrr Basy`. What is still
  missing is a person playing it in a host. The older note follows for the record of what
  the sandbox could and could not prove. Both translation units compile to
  object code against JUCE 7.0.12 — the version CI pins — via `tools/compile_check.sh`.
  That rules out the whole class of first-build failure (missing includes, wrong
  signatures, API drift). What it does **not** do is produce a loadable plugin: Audio
  Unit is a macOS format requiring Apple frameworks, and this sandbox is Linux aarch64.
  The `.component` comes from the `macos-15` job in `.github/workflows/pallbearer.yml`,
  and only a host proves it actually runs.
- **The plugin can load an attack layer, and nobody has played one through it yet.**
  Since 2026-12-06 the editor has a strip under the neck: **Load attack layer...**, a
  **Clear** button, and a line saying what is loaded. A file can also be dropped anywhere
  on the plugin window. The file is trimmed to its attack and its root note is found from
  the audio, by `Source/LayerLoader.h`, which is a line for line port of the browser's
  `trimToAttack` and the core's `estimateF0`: the same file becomes the same layer in both.
  If Attack Layer Level is at zero when a file loads, it is raised to 0.8, as the browser
  does. A file that is silent, too short, missing or not audio is refused with a sentence
  for the player, and the layer already loaded is left alone. Proof: `tests/state_roundtrip.cpp`,
  built with `-DPALLBEARER_TESTS=ON` (instructions in its header), holds the trim and the
  pitch to the numbers the browser's own code produced for the same signals, loads real
  WAV files through the call the button makes, and still round-trips a layer through a
  session save bit-identical. It needs JUCE, so it runs in the macOS job of
  `.github/workflows/pallbearer.yml`. What is NOT proven: the window was seen once in the
  standalone build with nothing loaded; the file dialog, the drop, and the sound of a real
  bass recording in a DAW are untested by ear or hand. The loader reads what JUCE's basic
  formats read (WAV, AIFF, FLAC, Ogg, and MP3 or AAC through CoreAudio on a Mac).
  The JS job still runs the text-level half in `tests/pallbearer_plugin_test.js`.
  **That wiring, written on 2026-11-23, has run on a runner (checked 2026-12-12).** It
  first ran in run 47515588374 (2026-12-05, every step green; that log has since expired).
  The logs that remain show the test built from `tests/state_roundtrip.cpp`, found, and
  executed on the `macos-15-arm64` image: run 47917697194 (2026-12-07) and run
  48161989476 (2026-12-08, `main`) both print `67 passed, 0 failed` from the binary
  itself, not just a green step. No change to the workflow was needed.
- **A save during a note is inaudible, as of 2026-11-23.** It was not: the audio thread
  tries the layer lock, and a block rendered while a save held it got no layer, which
  ends a sampled attack for good. The layer is now an immutable shared store; a save
  copies a pointer, the audio thread keeps the reference it has when the try fails, and
  it never frees one. Sections V and VI of the same test hold the lock across real blocks
  and fail against the old behaviour. One limit is left and is asserted rather than
  hidden: a layer loaded WHILE audio is running reaches the audio thread at the first
  block whose try succeeds. Nothing loads a layer during playback today (see above).
- **No bespoke editor.** Generic sliders plus a neck diagram, deliberately — writing a
  rich JUCE editor without a compiler is how a session gets spent for nothing.
- **Mono out.** Both channels are identical.
- **The oversampled drive wants Ben's ear.** See "The drive stage, oversampled" above.
  The numbers say the aliasing fell by 20 dB; nobody has listened to it. The transfer
  curve was not touched and nothing was tuned by ear, because there was no ear.
- **The core still calls itself 0.3** although every patch that uses drive now renders
  different bytes. Whether that is 0.4 is a call for Ben, not for a gate.
- **The patch library exists (2026-12-12); the plugin's half has not been opened in a host.**
  The nine voices moved out of the HTML literal into `patches/factory.json`. The page reads
  it from an embed, and the plugin compiles it into `FactoryPatches.h` (both written by
  `pallbearer_sync.js`, held by `--check`) and offers it as host programs: **Init** (every
  parameter at its default, which is what a fresh instance is) and then the nine. Choosing
  one sets every parameter through the host, so automation sees it, and the session
  remembers which one it was on. The browser's nine patches were proved identical to the
  literal they replaced, value for value. `tests/state_roundtrip.cpp` section IX drives the
  programs through the real processor and holds every value to the JSON. NOT proven: a
  host's preset menu showing them (auval exercised the AU preset calls, nobody has opened
  Logic). Factory names cannot be renamed from a host, and user patches in the plugin are
  the host's own preset files; there is no shared user library between page and plugin.
