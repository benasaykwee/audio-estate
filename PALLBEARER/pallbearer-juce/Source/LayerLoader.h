/* PALLBEARER — LayerLoader.h
   Turning a recording into an attack layer: trim it to the transient and
   find the note it was played at.

   A PORT, NOT A DESIGN. Both functions are the browser instrument's, line
   for line: `trimToAttack` from pallbearer.html and `estimateF0` from
   pallbearer_core.js. The plugin had a seam for a layer (setAttackLayer) and
   no way to fill it; the rule for filling it is that a file dropped on the
   plugin becomes the same layer the same file becomes in the browser. Change
   one and the other must follow, and tests/state_roundtrip.cpp holds the
   numbers the JS produced for the same signal.

   No JUCE in here on purpose, so it compiles anywhere the core does. None of
   this runs on the audio thread: a load happens on the message thread and the
   finished layer is handed over by setAttackLayer. */
#pragma once
#include <cmath>
#include <utility>
#include <vector>

namespace pallbearer {

/* The browser's window: 0.6 s of attack. The waveguide supplies the tail. */
constexpr double kLayerSeconds = 0.6;
/* The root used when the file will not say what note it is: A1, the open A
   string, the same default the core assumes for a layer with no root. */
constexpr int kLayerDefaultRoot = 33;

/* Trim to the transient. A recorded note has silence, then an attack, then a
   long tail we do not want. Find the first sample that crosses a fraction of
   the peak, back up a hair so the very front of the transient survives, and
   take a fixed window. False (and `out` untouched) for a file that is silent
   or too short to use. */
inline bool trimToAttack(const std::vector<double>& mono, double sr, double seconds,
                         std::vector<double>& out)
{
    const long len = (long)mono.size();
    double pk = 0.0;
    for (long i = 0; i < len; ++i) { const double a = std::fabs(mono[(size_t)i]); if (a > pk) pk = a; }
    if (!(pk >= 1e-6)) return false;                 // silent, or not a number
    const double thresh = pk * 0.04;
    long start = 0;
    for (long i = 0; i < len; ++i) if (std::fabs(mono[(size_t)i]) > thresh) { start = i; break; }
    start -= (long)std::floor(sr * 0.003);
    if (start < 0) start = 0;
    long n = (long)std::floor(seconds * sr);
    if (n > len - start) n = len - start;
    if (n < 32) return false;
    std::vector<double> o((size_t)n);
    for (long i = 0; i < n; ++i) o[(size_t)i] = mono[(size_t)(start + i)];
    // gentle fade-out so the layer never ends on a step
    long fade = (long)std::floor((double)n * 0.25);
    const long fadeCap = (long)std::floor(sr * 0.05);
    if (fade > fadeCap) fade = fadeCap;
    for (long i = 0; i < fade; ++i) o[(size_t)(n - 1 - i)] *= (double)i / (double)fade;
    out.swap(o);
    return true;
}

/* The core's pitch estimator: the lag of the largest autocorrelation between
   the two bounds, refined by a parabola through its neighbours. 0 when there
   is nothing to find. */
inline double estimateF0(const double* buf, long n, double sr, double loHz, double hiHz)
{
    const long lo = (long)std::floor(sr / hiHz);
    long hi = (long)std::floor(sr / loHz);
    if (hi > n - 2) hi = n - 2;
    auto corr = [buf, n](long lag) {
        double s = 0.0;
        for (long i = 0; i + lag < n; ++i) s += buf[i] * buf[i + lag];
        return s;
    };
    double best = -1.0; long bestLag = -1;
    for (long lag = lo; lag <= hi; ++lag) {
        const double s = corr(lag);
        if (s > best) { best = s; bestLag = lag; }
    }
    if (bestLag < 1) return 0.0;
    const double y0 = corr(bestLag - 1), y1 = best, y2 = corr(bestLag + 1);
    const double denom = y0 - 2.0 * y1 + y2;
    const double d = denom != 0.0 ? 0.5 * (y0 - y2) / denom : 0.0;
    return sr / ((double)bestLag + d);
}

struct LayerFromAudio {
    std::vector<double> data;               // mono, trimmed, at the file's own rate
    int root = kLayerDefaultRoot;           // MIDI note the recording was played at
    bool confident = false;                 // false: the root is the default, not a finding
};

/* A whole mono recording in, a playable layer out. The root is detected from
   the file rather than asked for: it is the one question a sampler always
   asks that the player should not have to answer. False for a file that is
   silent or too short. */
inline bool layerFromMono(const std::vector<double>& mono, double sr, LayerFromAudio& out)
{
    LayerFromAudio r;
    if (!trimToAttack(mono, sr, kLayerSeconds, r.data)) return false;
    const long len = (long)r.data.size();
    long anaStart = (long)std::floor(sr * 0.06);
    if (anaStart > len - 1) anaStart = len - 1;
    long anaEnd = anaStart + 16384;
    if (anaEnd > len) anaEnd = len;
    const long win = anaEnd - anaStart;
    const double hz = win > 2048 ? estimateF0(r.data.data() + anaStart, win, sr, 28.0, 400.0) : 0.0;
    if (hz > 20.0 && std::isfinite(hz)) {
        const int root = (int)std::lround(69.0 + 12.0 * std::log(hz / 440.0) / 0.69314718055994531);
        r.confident = root >= 12 && root <= 96;
        r.root = r.confident ? root : kLayerDefaultRoot;
    }
    out = std::move(r);
    return true;
}

} // namespace pallbearer
