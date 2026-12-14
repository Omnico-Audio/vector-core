// Offline renderer: runs a synthetic drum + pad loop through the test engine
// with the demo patch, moving the puck, and writes a 16-bit stereo WAV.
// Usage: vector_render [out.wav] [seconds]
#include "vcdsp/TestEngine.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

static void writeWav (const char* path, const std::vector<float>& L, const std::vector<float>& R, int sr)
{
    FILE* f = std::fopen (path, "wb");
    if (! f) { std::perror (path); std::exit (1); }
    const uint32_t n = uint32_t (L.size()), dataBytes = n * 4;
    auto u32 = [f] (uint32_t v) { std::fwrite (&v, 4, 1, f); };
    auto u16 = [f] (uint16_t v) { std::fwrite (&v, 2, 1, f); };
    std::fwrite ("RIFF", 1, 4, f); u32 (36 + dataBytes); std::fwrite ("WAVEfmt ", 1, 8, f);
    u32 (16); u16 (1); u16 (2); u32 (uint32_t (sr)); u32 (uint32_t (sr) * 4); u16 (4); u16 (16);
    std::fwrite ("data", 1, 4, f); u32 (dataBytes);
    for (uint32_t i = 0; i < n; ++i)
        for (float v : { L[i], R[i] })
        {
            const auto s = int16_t (std::lround (std::fmax (-1.0f, std::fmin (1.0f, v)) * 32767.0f));
            u16 (uint16_t (s));
        }
    std::fclose (f);
}

int main (int argc, char** argv)
{
    const char* out = argc > 1 ? argv[1] : "vector_demo.wav";
    const double seconds = argc > 2 ? std::atof (argv[2]) : 16.0;
    const int sr = 48000, block = 256;
    const double bpm = 120.0;
    const int total = int (seconds * sr);

    // Source material: kick on beats, noise snare on 2 and 4, hats on 8ths, saw pad.
    std::vector<float> L (static_cast<size_t> (total)), R (static_cast<size_t> (total));
    vc::Rng rng; rng.seed (11);
    double padPhase[3] = { 0, 0, 0 };
    const double padHz[3] = { 110.0, 164.81, 220.0 * 1.1892 };
    for (int i = 0; i < total; ++i)
    {
        const double beat = double (i) / sr * bpm / 60.0;
        const double inBeat = beat - std::floor (beat);
        const double inEighth = beat * 2.0 - std::floor (beat * 2.0);
        const int beatNum = int (std::floor (beat)) % 4;
        const double tk = inBeat * 60.0 / bpm;
        float kick = float (std::sin (6.2831853 * (45.0 * tk + 60.0 * (1.0 - std::exp (-tk * 30.0)) / 30.0)) * std::exp (-tk * 9.0)) * 0.7f;
        float snare = (beatNum == 1 || beatNum == 3) ? (rng.uniform() * 2.0f - 1.0f) * float (std::exp (-tk * 18.0)) * 0.35f : 0.0f;
        const double th = inEighth * 30.0 / bpm;
        float hat = (rng.uniform() * 2.0f - 1.0f) * float (std::exp (-th * 120.0)) * 0.12f;
        float pad = 0.0f;
        for (int k = 0; k < 3; ++k) { padPhase[k] += padHz[k] / sr; padPhase[k] -= std::floor (padPhase[k]); pad += float (padPhase[k] * 2.0 - 1.0) * 0.06f; }
        L[size_t (i)] = kick + snare + hat + pad;
        R[size_t (i)] = kick + snare * 0.9f + hat * 1.1f + pad;
    }

    vcdsp::TestEngine engine;
    engine.loadDemoPatch();
    auto& v = engine.vector();
    engine.prepare (sr, block);

    double ppq = 0.0;
    float peak = 0.0f; bool finite = true;
    for (int start = 0; start < total; start += block)
    {
        const int n = std::min (block, total - start);
        const double t = double (start) / sr;
        // First half: drag the puck slowly around the four corners.
        // Second half: switch to synced orbit with the macro opening the LFO route.
        if (t < seconds * 0.5)
        {
            const double u = t / (seconds * 0.5) * 4.0;
            const int seg = int (u) % 4; const float f = float (u - std::floor (u));
            const float cx[5] = { 0, 1, 1, 0, 0 }, cy[5] = { 0, 0, 1, 1, 0 };
            v.setHostPosition (cx[seg] + (cx[seg + 1] - cx[seg]) * f, cy[seg] + (cy[seg + 1] - cy[seg]) * f);
        }
        else
        {
            if (v.state().puck.motion != vc::PuckMotion::Orbit)
            {
                v.state().puck.motion = vc::PuckMotion::Orbit;
                v.state().puck.orbitRadiusX = v.state().puck.orbitRadiusY = 0.45f;
                v.state().puck.orbitDivision = 2;   // one bar per lap
                v.commit();
            }
            v.setHostPosition (0.5f, 0.5f);
            v.setMacro (0, 1.0f);
        }
        float* io[2] = { L.data() + start, R.data() + start };
        vc::Transport tr; tr.sampleRate = sr; tr.bpm = bpm; tr.ppqPosition = ppq; tr.isPlaying = true;
        engine.process (io, 2, n, nullptr, 0, tr);
        ppq += double (n) / sr * bpm / 60.0;
        for (int i = start; i < start + n; ++i)
        {
            finite &= std::isfinite (L[size_t (i)]) && std::isfinite (R[size_t (i)]);
            peak = std::fmax (peak, std::fmax (std::fabs (L[size_t (i)]), std::fabs (R[size_t (i)])));
        }
    }
    // Normalize to -1 dBFS so the file is comfortable to audition.
    const float g = peak > 0 ? 0.89f / peak : 1.0f;
    for (int i = 0; i < total; ++i) { L[size_t (i)] *= g; R[size_t (i)] *= g; }
    writeWav (out, L, R, sr);
    std::printf ("wrote %s  (%.1f s, raw peak %.3f, finite=%s)\n", out, seconds, peak, finite ? "yes" : "NO");
    return finite ? 0 : 1;
}
