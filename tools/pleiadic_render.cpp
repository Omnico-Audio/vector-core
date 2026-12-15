// Renders a synthetic loop through PLEIADIC's demo patch ("Corners") and writes a WAV.
// The puck tours Clean -> Stutter -> Dust -> Scatter -> Clean (moving it also
// fires motion events), then orbits with a ghost puck following.
// Usage: pleiadic_render [out.wav] [seconds]
#include "pleiadic/PleiadicEngine.h"
#include <memory>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

static void writeWav (const char* path, const std::vector<float>& L, const std::vector<float>& R, int sr)
{
    FILE* f = std::fopen (path, "wb");
    if (! f) { std::perror (path); std::exit (1); }
    const uint32_t n = uint32_t (L.size()), bytes = n * 4;
    auto u32 = [f] (uint32_t v) { std::fwrite (&v, 4, 1, f); };
    auto u16 = [f] (uint16_t v) { std::fwrite (&v, 2, 1, f); };
    std::fwrite ("RIFF", 1, 4, f); u32 (36 + bytes); std::fwrite ("WAVEfmt ", 1, 8, f);
    u32 (16); u16 (1); u16 (2); u32 (uint32_t (sr)); u32 (uint32_t (sr) * 4); u16 (4); u16 (16);
    std::fwrite ("data", 1, 4, f); u32 (bytes);
    for (uint32_t i = 0; i < n; ++i)
        for (float v : { L[i], R[i] }) u16 (uint16_t (int16_t (std::lround (std::fmax (-1.0f, std::fmin (1.0f, v)) * 32767.0f))));
    std::fclose (f);
}

int main (int argc, char** argv)
{
    const char* out = argc > 1 ? argv[1] : "pleiadic_demo.wav";
    const double seconds = argc > 2 ? std::atof (argv[2]) : 20.0;
    const int sr = 48000, block = 256;
    const double bpm = 110.0;
    const int total = int (seconds * sr);

    // A plucked minor-pentatonic line over a soft kick, so the gears have something to move.
    std::vector<float> L (static_cast<size_t> (total)), R (static_cast<size_t> (total));
    const double notes[8] = { 220.0, 261.63, 293.66, 329.63, 392.0, 329.63, 293.66, 261.63 };
    for (int i = 0; i < total; ++i)
    {
        const double beat = double (i) / sr * bpm / 60.0;
        const double eighth = beat * 2.0, tIn = (eighth - std::floor (eighth)) * 30.0 / bpm;
        const int idx = int (std::floor (eighth)) % 8;
        const double ph = 2.0 * 3.141592653589793 * notes[idx] * tIn;
        float pluck = float ((std::sin (ph) + 0.3 * std::sin (2.0 * ph)) * std::exp (-tIn * 7.0)) * 0.35f;
        if (int (std::floor (eighth)) % 2 == 1) pluck *= 0.6f;   // accent on the beat
        const double tb = (beat - std::floor (beat)) * 60.0 / bpm;
        const float kick = float (std::sin (2.0 * 3.141592653589793 * (50.0 * tb + 40.0 * (1.0 - std::exp (-tb * 25.0)) / 25.0)) * std::exp (-tb * 8.0)) * 0.4f;
        L[size_t (i)] = R[size_t (i)] = pluck + kick;
    }

    auto enginePtr = std::make_unique<pleiadic::PleiadicEngine>();
    auto& engine = *enginePtr;
    engine.loadDemoPatch();
    auto& v = engine.vector();
    engine.prepare (sr, block);

    double ppq = 0.0; float peak = 0.0f; bool finite = true, switched = false;
    for (int start = 0; start < total; start += block)
    {
        const int n = std::min (block, total - start);
        const double tt = double (start) / sr;
        if (tt < seconds * 0.6)
        {   // corner tour: Clean -> Stutter -> Dust -> Scatter -> Clean
            const double u = tt / (seconds * 0.6) * 4.0;
            const int seg = int (u) % 4; const float f = float (u - std::floor (u));
            const float cx[5] = { 0, 1, 1, 0, 0 }, cy[5] = { 0, 0, 1, 1, 0 };
            v.setHostPosition (cx[seg] + (cx[seg + 1] - cx[seg]) * f, cy[seg] + (cy[seg + 1] - cy[seg]) * f);
        }
        else if (! switched)
        {
            v.state().puck.motion = vc::PuckMotion::Orbit; v.state().puck.orbitRadiusX = v.state().puck.orbitRadiusY = 0.4f;
            v.state().puck.orbitDivision = 2; v.commit(); v.setHostPosition (0.5f, 0.5f); switched = true;
        }
        float* io[2] = { L.data() + start, R.data() + start };
        vc::Transport t; t.sampleRate = sr; t.bpm = bpm; t.ppqPosition = ppq; t.isPlaying = true;
        engine.process (io, 2, n, nullptr, 0, t);
        ppq += double (n) / sr * bpm / 60.0;
        for (int i = start; i < start + n; ++i)
        {
            finite &= std::isfinite (L[size_t (i)]) && std::isfinite (R[size_t (i)]);
            peak = std::fmax (peak, std::fmax (std::fabs (L[size_t (i)]), std::fabs (R[size_t (i)])));
        }
    }
    const float g = peak > 0 ? 0.89f / peak : 1.0f;
    for (int i = 0; i < total; ++i) { L[size_t (i)] *= g; R[size_t (i)] *= g; }
    writeWav (out, L, R, sr);
    std::printf ("wrote %s  (%.1f s, raw peak %.3f, finite=%s, %u events)\n", out, seconds, peak, finite ? "yes" : "NO", engine.eventsStarted());
    return finite ? 0 : 1;
}
