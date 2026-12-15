// PLEIADIC: glitch processor on Vector Core. Framework-free, so the JUCE plugin,
// the tests and the offline renderer all run this exact code.
//
// No timelines. The XY puck is the control: every glitch decision is a chance or
// an amount that morphs across the pad, so moving between corners blends *how
// likely* each kind of glitch is. A decision is made on every grid step:
//   repeat?  (the last slice, or with scramble, an older one)
//   reverse? pitch drift (scale steps)? speed ramp? grains?
// Moving the puck can also fire events directly (motion triggers). Ghost pucks
// replay the puck's own path a few beats later, each with its own decisions.
// Buffer-map mode turns the pad into a map of the recent past.
#pragma once

#include "vc/VectorCore.h"
#include "vc/Scales.h"
#include "vcdsp/TestDsp.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

namespace pleiadic
{
    constexpr float kPi = 3.14159265358979f;

    // Grid: how often a decision is made.
    constexpr int kNumGrids = 7;
    constexpr double kGridBeats[kNumGrids] = { 4.0, 2.0, 1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0 };
    constexpr const char* kGridNames[kNumGrids] = { "1 bar", "1/2", "1/4", "1/8", "1/8T", "1/16", "1/16T" };
    // Slice: how long the repeated piece is.
    constexpr int kNumSlices = 10;
    constexpr double kSliceBeats[kNumSlices] = { 1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125, 1.0 / 12.0, 0.0625, 1.0 / 24.0, 0.03125 };
    constexpr const char* kSliceNames[kNumSlices] = { "1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32", "1/32T", "1/64", "1/64T", "1/128" };
    // Ghost spacing.
    constexpr int kNumGhostDelays = 6;
    constexpr double kGhostDelayBeats[kNumGhostDelays] = { 0.25, 0.5, 1.0, 2.0, 4.0, 8.0 };
    constexpr const char* kGhostDelayNames[kNumGhostDelays] = { "1/16", "1/8", "1/4", "1/2", "1 bar", "2 bars" };
    constexpr int kNumPatterns = 5;
    constexpr int kPatternBars[kNumPatterns] = { 0, 1, 2, 4, 8 };
    constexpr const char* kPatternNames[kNumPatterns] = { "Free", "1 bar", "2 bars", "4 bars", "8 bars" };

    enum class TailMode : int { Always = 0, Events, Tails };
    constexpr const char* kTailNames[3] = { "Always", "Events only", "Tails" };

    constexpr int kMaxGhosts = 4;

    // Decision settings: these morph, and ghost pucks read their own copy.
    enum Decision : int
    {
        dGrid = 0, dRepeat, dSlice, dHold, dShrink, dDecay, dReverse, dScramble, dRange,
        dPitch, dPitchRange, dGate, dRelease, dRampChance, dRamp, dGrain, dGrainSize, dSpread, dEntropy,
        kNumDecisions
    };

    // Event flags for the GUI's decision log.
    enum : uint32_t
    {
        fEvent = 1u, fReverse = 2u, fScramble = 4u, fPitch = 8u, fRamp = 16u, fGrain = 32u, fMotion = 64u, fMap = 128u
    };

    // ---------------------------------------------------------------------
    // Small helpers
    // ---------------------------------------------------------------------
    inline uint32_t hash32 (uint32_t a, uint32_t b, uint32_t c) noexcept
    {
        uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u ^ (c + 0x165667B1u) * 0xC2B2AE3Du;
        h ^= h >> 16; h *= 0x7FEB352Du; h ^= h >> 15; h *= 0x846CA68Bu; h ^= h >> 16;
        return h;
    }

    struct Rng
    {
        uint32_t s = 0x12345678u;
        void seed (uint32_t v) noexcept { s = v ? v : 0x9E3779B9u; }
        float next() noexcept { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return float (s >> 8) * (1.0f / 16777216.0f); }
    };

    struct Svf
    {
        float ic1 = 0, ic2 = 0, a1 = 0, a2 = 0, a3 = 0, k = 1;
        void set (float hz, float res, float sr) noexcept
        {
            const float g = std::tan (kPi * std::clamp (hz, 10.0f, sr * 0.49f) / sr);
            k = 2.0f - 1.9f * std::clamp (res, 0.0f, 1.0f);
            a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2;
        }
        inline void tick (float x, float& lp, float& hp) noexcept
        {
            const float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0f * v1 - ic1; ic2 = 2.0f * v2 - ic2;
            lp = v2; hp = x - k * v1 - v2;
        }
        void reset() noexcept { ic1 = ic2 = 0.0f; }
    };

    // ---------------------------------------------------------------------
    // Capture: the write-ahead ring. Everything that comes in is recorded, so a
    // decision can always reach back into the recent past.
    // ---------------------------------------------------------------------
    class Capture
    {
    public:
        static constexpr int kBits = 21, kSize = 1 << kBits, kMask = kSize - 1;   // ~43 s at 48 kHz

        void reset() { l.assign (kSize, 0.0f); r.assign (kSize, 0.0f); written = 0; }
        inline void push (float a, float b) noexcept { l[size_t (written & kMask)] = a; r[size_t (written & kMask)] = b; ++written; }
        int64_t now() const noexcept { return written; }
        // How far back can be read safely.
        double history() const noexcept { return double (std::min<int64_t> (written, kSize - 8192)); }

        // 4-point Hermite read at an absolute (fractional) sample position.
        inline void read (double pos, float& a, float& b) const noexcept
        {
            const double fl = std::floor (pos);
            const auto i = int64_t (fl);
            const float f = float (pos - fl);
            if (i < written - kSize + 4 || i + 2 >= written) { a = b = 0.0f; return; }
            a = hermite (l, i, f); b = hermite (r, i, f);
        }

    private:
        static inline float hermite (const std::vector<float>& d, int64_t i, float f) noexcept
        {
            const float xm = d[size_t ((i - 1) & kMask)], x0 = d[size_t (i & kMask)], x1 = d[size_t ((i + 1) & kMask)], x2 = d[size_t ((i + 2) & kMask)];
            const float c1 = 0.5f * (x1 - xm), c2 = xm - 2.5f * x0 + 2.0f * x1 - 0.5f * x2, c3 = 0.5f * (x2 - xm) + 1.5f * (x0 - x1);
            return ((c3 * f + c2) * f + c1) * f + x0;
        }
        std::vector<float> l, r;
        int64_t written = 0;
    };

    // ---------------------------------------------------------------------
    // Voice: plays one glitch event (a slice, repeated, with its decisions).
    // ---------------------------------------------------------------------
    struct Voice
    {
        bool on = false, releasing = false, reverse = false;
        double start = 0, slice = 0, cur = 0, readOff = 0;   // source samples
        double evLen = 0, elapsed = 0;                        // output samples
        double rate = 1, rampTo = 1;
        float level = 1, decay = 1, shrink = 1, gate = 1, release = 0.1f, grain = 0, grainLen = 2000;
        float panL = 1, panR = 1, fade = 0;
        int repeats = 0;

        struct Grain { bool on = false; double pos = 0, rate = 1; float len = 1, t = 0, panL = 1, panR = 1; };
        std::array<Grain, 6> grains {};
        float grainClock = 0;

        void begin() noexcept
        {
            on = true; releasing = false; readOff = 0; elapsed = 0; cur = slice; repeats = 0; level = 1; fade = 0; grainClock = 0;
            for (auto& g : grains) g.on = false;
        }

        // Returns false when finished.
        inline void process (const Capture& cap, float declickSrc, float fadeIn, float fadeOut, Rng& rng, float& outL, float& outR) noexcept
        {
            outL = outR = 0.0f;
            if (! on) return;
            const double progress = evLen > 0 ? std::min (1.0, elapsed / evLen) : 1.0;
            const double r = rate * (1.0 + (rampTo - 1.0) * progress);

            // Repeat: source-driven, so pitched-up slices loop faster, like a sampler.
            float a = 0, b = 0;
            const double pos = reverse ? start + cur - 1.0 - readOff : start + readOff;
            cap.read (pos, a, b);
            const float frac = float (readOff / cur);
            float g = 1.0f;
            const float edge = float (std::min (double (declickSrc), cur * 0.25));
            g *= std::min (1.0f, float (readOff) / edge);                  // declick in
            g *= std::min (1.0f, float (cur - readOff) / edge);            // declick out
            if (frac > gate)                                               // gate with release tail
                g *= std::max (0.0f, 1.0f - (frac - gate) / std::max (0.002f, release * (1.0f - gate) + 0.002f));
            float yl = a * g, yr = b * g;

            if (grain > 0.001f)
            {
                // Grain cloud inside the current slice.
                grainClock -= 1.0f;
                if (grainClock <= 0.0f)
                {
                    grainClock = grainLen / 3.0f * (0.6f + 0.8f * rng.next());
                    for (auto& gr : grains)
                        if (! gr.on)
                        {
                            gr.on = true; gr.t = 0; gr.len = grainLen;
                            gr.rate = r * (1.0 + (double (rng.next()) - 0.5) * 0.04);
                            const double span = std::max (0.0, cur - double (grainLen) * gr.rate);
                            gr.pos = start + double (rng.next()) * span;
                            const float p = (rng.next() * 2.0f - 1.0f) * 0.7f;
                            gr.panL = std::min (1.0f, 1.0f - p); gr.panR = std::min (1.0f, 1.0f + p);
                            break;
                        }
                }
                float cl = 0, cr = 0;
                for (auto& gr : grains)
                {
                    if (! gr.on) continue;
                    const float w = std::sin (kPi * gr.t / gr.len);
                    float ga = 0, gb = 0;
                    cap.read (reverse ? gr.pos + double (gr.len) * gr.rate - double (gr.t) * gr.rate : gr.pos + double (gr.t) * gr.rate, ga, gb);
                    cl += ga * w * w * gr.panL; cr += gb * w * w * gr.panR;
                    if ((gr.t += 1.0f) >= gr.len) gr.on = false;
                }
                const float norm = 1.0f / 1.5f;
                yl += (cl * norm - yl) * grain; yr += (cr * norm - yr) * grain;
            }

            // Voice fade (start / end crossfade with the live signal).
            if (releasing) { fade -= fadeOut; if (fade <= 0.0f) { on = false; fade = 0.0f; } }
            else fade = std::min (1.0f, fade + fadeIn);
            const float k = level * fade;
            outL = yl * k * panL; outR = yr * k * panR;

            readOff += r;
            if (readOff >= cur)
            {
                readOff -= cur;
                ++repeats;
                level *= decay;
                cur = std::max (cur * double (shrink), double (declickSrc) * 4.0);
                if (readOff >= cur) readOff = 0;
            }
            elapsed += 1.0;
            if (! releasing && elapsed >= evLen) releasing = true;
        }
    };

    struct Context
    {
        double spb = 24000;       // samples per beat
        int scale = 0;
        bool map = false;
        float mapX = 0, mapY = 0; // puck, for buffer-map mode
        float mapRange = 4;       // beats
        uint32_t seed = 1;
        int patternSteps = 0;     // 0 = free
    };

    // ---------------------------------------------------------------------
    // Decider: makes the decisions on the grid and owns two voices, so a new
    // event can start while the previous one fades.
    // ---------------------------------------------------------------------
    class Decider
    {
    public:
        int id = 0;
        float d[kNumDecisions] {};   // plain values, refreshed each control tick
        uint32_t lastFlags = 0;
        int lastPitch = 0;

        void reset() noexcept { for (auto& v : voices) v.on = false; lastStep = INT64_MIN; rng.seed (0xC0FFEEu + uint32_t (id) * 7919u); }

        bool busy() const noexcept { for (auto& v : voices) if (v.on && ! v.releasing) return true; return false; }
        float occupancy() const noexcept { float m = 0; for (auto& v : voices) if (v.on) m = std::max (m, v.fade); return m; }
        const Voice* current() const noexcept { for (auto& v : voices) if (v.on && ! v.releasing) return &v; return nullptr; }

        // Grid check for one sample. Returns event flags when an event starts.
        uint32_t step (double ppq, const Capture& cap, const Context& ctx) noexcept
        {
            const double gb = kGridBeats[std::clamp (int (d[dGrid]), 0, kNumGrids - 1)];
            const auto s = int64_t (std::floor (ppq / gb + 1e-9));
            if (s == lastStep) return 0;
            const bool first = lastStep == INT64_MIN;
            lastStep = s;
            if (first || busy()) return 0;
            // Repeatable patterns: decisions come from the step number.
            if (ctx.patternSteps > 0)
            {
                const int64_t m = ((s % ctx.patternSteps) + ctx.patternSteps) % ctx.patternSteps;
                rng.seed (hash32 (ctx.seed, uint32_t (m), uint32_t (id) * 31u + uint32_t (gb * 960.0)));
            }
            return decide (cap, ctx, false, gb);
        }

        uint32_t trigger (const Capture& cap, const Context& ctx) noexcept
        {
            const double gb = kGridBeats[std::clamp (int (d[dGrid]), 0, kNumGrids - 1)];
            return decide (cap, ctx, true, gb) | fMotion;
        }

        inline void process (const Capture& cap, float declick, float fin, float fout, float& l, float& r) noexcept
        {
            l = r = 0.0f;
            for (auto& v : voices) { float a, b; v.process (cap, declick, fin, fout, rng, a, b); l += a; r += b; }
        }

    private:
        float chance (float c, float e) const noexcept
        {   // Entropy 0.5 = as set; 0 = never; 1 = always.
            return e <= 0.5f ? c * e * 2.0f : c + (1.0f - c) * (e - 0.5f) * 2.0f;
        }

        uint32_t decide (const Capture& cap, const Context& ctx, bool forced, double gridBeats) noexcept
        {
            const float e = d[dEntropy];
            const float spread = 0.5f + e;   // ranges widen with entropy
            const float u = rng.next();
            if (! forced && ! ctx.map && u >= chance (d[dRepeat], e)) return 0;

            uint32_t flags = fEvent;
            int sliceIdx = std::clamp (int (d[dSlice]), 0, kNumSlices - 1);
            if (e > 0.5f && rng.next() < (e - 0.5f)) sliceIdx = std::clamp (sliceIdx + (rng.next() < 0.5f ? -1 : 1), 0, kNumSlices - 1);
            double sliceBeats = kSliceBeats[sliceIdx];
            double back = 0;   // beats before the most recent slice
            if (ctx.map)
            {
                flags |= fMap;
                // Y picks the slice length (log), X how far back to read.
                sliceBeats = std::exp (std::log (1.0 / 32.0) + (std::log (1.0) - std::log (1.0 / 32.0)) * double (ctx.mapY));
                back = std::round (double (ctx.mapX) * ctx.mapRange * 4.0) / 4.0;
            }
            else if (rng.next() < chance (d[dScramble], e))
            {
                flags |= fScramble;
                const double range = double (d[dRange]) * spread;
                back = std::floor (double (rng.next()) * range / sliceBeats + 1.0) * sliceBeats;
            }
            const double slice = std::max (64.0, sliceBeats * ctx.spb);
            const double hist = cap.history();
            back = std::min (back * ctx.spb, std::max (0.0, hist - slice - 16.0));
            if (hist < slice + 16.0) return 0;   // nothing recorded yet

            Voice* v = &voices[0];
            if (voices[0].on && ! voices[1].on) v = &voices[1];
            else if (voices[0].on && voices[1].on) v = voices[0].fade < voices[1].fade ? &voices[0] : &voices[1];
            for (auto& o : voices) if (&o != v && o.on) o.releasing = true;

            v->slice = slice;
            v->start = double (cap.now()) - slice - back;
            v->reverse = rng.next() < chance (d[dReverse], e);
            if (v->reverse) flags |= fReverse;
            int steps = 0;
            if (rng.next() < chance (d[dPitch], e))
            {
                const float range = d[dPitchRange] * spread;
                steps = int (std::lround ((rng.next() * 2.0f - 1.0f) * range));
                if (steps == 0) steps = rng.next() < 0.5f ? -1 : 1;
                flags |= fPitch;
            }
            v->rate = std::pow (2.0, vc::scaleStepsToSemitones (ctx.scale, steps) / 12.0);
            v->rampTo = 1.0;
            if (rng.next() < chance (d[dRampChance], e))
            {
                const float rp = d[dRamp];
                v->rampTo = rp < 0.0f ? std::max (0.0, 1.0 + double (rp)) : 1.0 + double (rp);
                flags |= fRamp;
            }
            v->evLen = std::max (1.0, std::round (double (d[dHold]))) * gridBeats * ctx.spb;
            v->shrink = d[dShrink]; v->decay = d[dDecay]; v->gate = d[dGate]; v->release = d[dRelease];
            v->grain = d[dGrain]; v->grainLen = float (d[dGrainSize] * 0.001 * ctx.spb * 2.0);   // ms at 120 bpm scale
            if (v->grain > 0.3f) flags |= fGrain;
            const float p = d[dSpread] * (rng.next() * 2.0f - 1.0f);
            v->panL = std::min (1.0f, 1.0f - p); v->panR = std::min (1.0f, 1.0f + p);
            v->begin();
            lastFlags = flags; lastPitch = steps;
            return flags;
        }

        std::array<Voice, 2> voices {};
        int64_t lastStep = INT64_MIN;
        Rng rng;
    };

    // ---------------------------------------------------------------------
    // FX chain modules (after the glitch).
    // ---------------------------------------------------------------------
    class FdnDiffuser
    {
    public:
        void prepare (float sampleRate)
        {
            sr = sampleRate;
            const float base[4] = { 0.0297f, 0.0371f, 0.0411f, 0.0437f };
            for (int i = 0; i < 4; ++i) { lines[size_t (i)].assign (size_t (sr * 0.2f) + 8, 0.0f); baseLen[i] = base[i]; }
            for (int i = 0; i < 2; ++i) ap[size_t (i)].assign (size_t (sr * 0.02f), 0.0f);
            reset();
        }
        void reset() { for (auto& l : lines) std::fill (l.begin(), l.end(), 0.0f); for (auto& a : ap) std::fill (a.begin(), a.end(), 0.0f); w = 0; apw[0] = apw[1] = 0; for (auto& s : damp) s = 0; }
        void set (float size, float decay) noexcept
        {
            for (int i = 0; i < 4; ++i) len[i] = std::clamp (int (baseLen[i] * sr * (0.4f + 2.6f * size)), 16, int (lines[size_t (i)].size()) - 2);
            fb = std::min (0.97f, decay);   // loop-gain guard
        }
        inline void process (float inL, float inR, float& outL, float& outR) noexcept
        {
            float x[4];
            for (int i = 0; i < 4; ++i) { const auto& l = lines[size_t (i)]; x[i] = l[size_t ((w - len[i] + int (l.size())) % int (l.size()))]; }
            outL = x[0] + x[2]; outR = x[1] + x[3];
            // Householder mix.
            const float s = 0.5f * (x[0] + x[1] + x[2] + x[3]);
            const float in[4] = { inL, inR, inL, inR };
            for (int i = 0; i < 4; ++i)
            {
                damp[i] += 0.45f * ((x[i] - s) - damp[i]);
                auto& l = lines[size_t (i)];
                l[size_t (w % int (l.size()))] = std::tanh (in[i] * 0.5f + damp[i] * fb);
            }
            ++w; if (w >= 1 << 30) w = 0;
            outL = allpass (0, outL * 0.5f); outR = allpass (1, outR * 0.5f);
        }
    private:
        inline float allpass (int i, float x) noexcept
        {
            auto& b = ap[size_t (i)];
            const int n = int (b.size()) - (i == 0 ? 3 : 11);
            const float d = b[size_t ((apw[i] - n + int (b.size())) % int (b.size()))];
            const float y = d - 0.6f * x;
            b[size_t (apw[i] % int (b.size()))] = x + 0.6f * y;
            apw[i] = (apw[i] + 1) % int (b.size());
            return y;
        }
        std::array<std::vector<float>, 4> lines;
        std::array<std::vector<float>, 2> ap;
        float baseLen[4] {}, damp[4] {}, sr = 48000.0f, fb = 0.5f;
        int len[4] { 100, 100, 100, 100 }, w = 0, apw[2] {};
    };

    class PingPong
    {
    public:
        void prepare (float sampleRate) { sr = sampleRate; l.assign (size_t (sr * 4.0f) + 8, 0.0f); r = l; reset(); }
        void reset() { std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f); w = 0; lpL = lpR = 0; }
        void set (double samples, float feedback) noexcept { target = std::clamp (samples, 16.0, double (l.size()) - 8.0); fb = std::min (0.95f, feedback); }
        inline void process (float inL, float inR, float& outL, float& outR) noexcept
        {
            time += (target - time) * 0.0005;   // tape-style glide
            const auto n = int (l.size());
            const double rp = double (w) - time + double (n);
            const auto i = int (rp); const float f = float (rp - double (i));
            const float a = l[size_t (i % n)] + (l[size_t ((i + 1) % n)] - l[size_t (i % n)]) * f;
            const float b = r[size_t (i % n)] + (r[size_t ((i + 1) % n)] - r[size_t (i % n)]) * f;
            lpL += 0.35f * (a - lpL); lpR += 0.35f * (b - lpR);
            // Ping-pong: the left echo feeds the right line and the other way round.
            l[size_t (w)] = std::tanh (inL + lpR * fb);
            r[size_t (w)] = std::tanh (inR + lpL * fb);
            w = (w + 1) % n;
            outL = a; outR = b;
        }
    private:
        std::vector<float> l, r;
        float sr = 48000.0f, fb = 0.4f, lpL = 0, lpR = 0;
        double time = 12000.0, target = 12000.0;
        int w = 0;
    };

    struct Activity
    {
        std::array<std::atomic<uint32_t>, 32> log {};       // newest decisions (flags | pitch<<16 | ghost<<12)
        std::atomic<uint32_t> logCount { 0 };
        std::atomic<float> occupancy { 0.0f };
        std::array<std::atomic<float>, kMaxGhosts> ghostOcc {};
        std::array<std::atomic<float>, kMaxGhosts> ghostX {}, ghostY {};
        std::atomic<float> sliceBack { 0.0f }, sliceLen { 0.0f };   // beats, for the buffer map
    };

    // ---------------------------------------------------------------------
    // Engine
    // ---------------------------------------------------------------------
    class PleiadicEngine
    {
    public:
        struct Ids
        {
            int d[kNumDecisions];
            int scale, seed, pattern, motion, map, mapRange;
            int ghosts, ghostDelay, ghostLevel;
            int recursion;
            int fltTone, fltRes, fltBlend, fltMode;
            int crush, crushBlend, crushMode;
            int dlyTime, dlyFb, dlyBlend, dlyMode;
            int difSize, difDecay, difBlend, difMode;
            int mix, inGain, outGain;
        };

        PleiadicEngine() : core (std::make_unique<vc::VectorCore>())
        {
            using vc::ParamSpec;
            auto& c = *core;
            auto add = [&c] (ParamSpec s, const char* help) { const int i = c.addParam (s); c.setHelp (i, help); return i; };
            auto global = [] (ParamSpec s) { s.defaultLocked = true; return s; };
            auto& d = ids.d;

            d[dGrid]       = add (ParamSpec::make ("grid", "Grid", 0, kNumGrids - 1, 5, 1, kNumGrids),
                                  "How often a decision is made. Each grid step asks: glitch now, and how?");
            d[dRepeat]     = add (ParamSpec::make ("repeat", "Repeat chance", 0, 1, 0.0f),
                                  "Chance that a grid step starts a glitch event. 0 passes the input through untouched.");
            d[dSlice]      = add (ParamSpec::make ("slice", "Slice", 0, kNumSlices - 1, 3, 1, kNumSlices),
                                  "Length of the piece that repeats, snapped to the tempo.");
            d[dHold]       = add (ParamSpec::make ("hold", "Hold", 1, 8, 1, 1, 8),
                                  "How many grid steps an event lasts before the input comes back.");
            d[dShrink]     = add (ParamSpec::make ("shrink", "Shrink", 0.5f, 1.0f, 1.0f),
                                  "Each repeat is this much shorter than the last. Below 1 the repeats roll faster, like a build-up.");
            d[dDecay]      = add (ParamSpec::make ("decay", "Repeat decay", 0.3f, 1.0f, 1.0f),
                                  "Each repeat is this much quieter than the last.");
            d[dReverse]    = add (ParamSpec::make ("reverse", "Reverse chance", 0, 1, 0.0f), "Chance that an event plays its slice backwards.");
            d[dScramble]   = add (ParamSpec::make ("scramble", "Scramble chance", 0, 1, 0.0f),
                                  "Chance that an event reaches back into the past for its slice instead of repeating the latest one.");
            d[dRange]      = add (ParamSpec::make ("range", "Scramble range", 0.25f, 16.0f, 4.0f, ParamSpec::skewForMidpoint (0.25f, 16.0f, 2.0f)),
                                  "How far back, in beats, scramble can reach.");
            d[dPitch]      = add (ParamSpec::make ("pitch", "Pitch chance", 0, 1, 0.0f), "Chance that an event is pitched up or down.");
            d[dPitchRange] = add (ParamSpec::make ("pitch.range", "Pitch range", 1, 12, 3), "Largest pitch change, in scale steps.");
            d[dGate]       = add (ParamSpec::make ("gate", "Gate", 0.05f, 1.0f, 1.0f), "How much of each repeat sounds. Short gates chop.");
            d[dRelease]    = add (ParamSpec::make ("release", "Gate tail", 0.0f, 1.0f, 0.1f), "How softly each gated repeat closes.");
            d[dRampChance] = add (ParamSpec::make ("ramp.chance", "Ramp chance", 0, 1, 0.0f), "Chance that an event speeds up or slows down as it plays.");
            d[dRamp]       = add (ParamSpec::make ("ramp", "Ramp", -1.0f, 1.0f, -1.0f),
                                  "Where the ramp ends: -1 stops like tape, +1 doubles the speed.");
            d[dGrain]      = add (ParamSpec::make ("grain", "Grains", 0, 1, 0.0f), "Blend from repeats to a grain cloud drawn from the same slice.");
            d[dGrainSize]  = add (ParamSpec::make ("grain.size", "Grain size", 5.0f, 150.0f, 40.0f, ParamSpec::skewForMidpoint (5.0f, 150.0f, 40.0f)),
                                  "Grain length (ms at 120 BPM; grains follow the tempo).");
            d[dSpread]     = add (ParamSpec::make ("spread", "Spread", 0, 1, 0.3f), "How far each event (and each grain) may be panned.");
            d[dEntropy]    = add (ParamSpec::make ("entropy", "Entropy", 0, 1, 0.5f),
                                  "The macro for chaos. 0.5 plays the chances as set; lower makes every glitch rarer, higher makes them likelier and widens every range.");

            ids.scale    = add (ParamSpec::make ("scale", "Scale", 0, vc::kNumScales - 1, int (vc::Scale::MinorPentatonic), 1, vc::kNumScales),
                                "Scale for pitch changes. In a chord, 1 step is the next chord note.");
            ids.seed     = add (global (ParamSpec::make ("seed", "Seed", 1, 64, 1, 1, 64)), "Picks a different set of decisions for the same settings.");
            ids.pattern  = add (global (ParamSpec::make ("pattern", "Pattern", 0, kNumPatterns - 1, 0, 1, kNumPatterns)),
                                "Free: every pass is new. Otherwise the decisions repeat every so many bars (while the host plays).");
            ids.motion   = add (ParamSpec::make ("motion", "Motion trigger", 0, 1, 0.0f),
                                "Moving the puck fires events. Higher fires after less movement.");
            ids.map      = add (global (ParamSpec::make ("map", "Buffer map", 0, 1, 0, 1, 2)),
                                "The pad becomes a map of the recent past: X reaches back, Y sets the slice length. Every grid step plays.");
            ids.mapRange = add (global (ParamSpec::make ("map.range", "Map range", 1.0f, 16.0f, 4.0f)), "How many beats the buffer map covers.");
            ids.ghosts   = add (ParamSpec::make ("ghosts", "Ghost pucks", 0, kMaxGhosts, 0, 1, kMaxGhosts + 1),
                                "Ghosts replay your puck's path later, each making its own decisions.");
            ids.ghostDelay = add (ParamSpec::make ("ghost.delay", "Ghost spacing", 0, kNumGhostDelays - 1, 3, 1, kNumGhostDelays),
                                  "How far behind each ghost follows the one before.");
            ids.ghostLevel = add (ParamSpec::make ("ghost.level", "Ghost level", -24.0f, 0.0f, -6.0f), "Level of the ghosts' events.");
            ids.recursion  = add (ParamSpec::make ("recursion", "Recursion", 0, 0.9f, 0.0f),
                                  "Feeds the output back into the recording, so glitches are made of glitches. Guarded against runaway.");
            ids.fltTone  = add (ParamSpec::make ("flt.tone", "Filter", -1.0f, 1.0f, 0.0f), "Below 0: low-pass closing. Above 0: high-pass opening.");
            ids.fltRes   = add (ParamSpec::make ("flt.res", "Filter resonance", 0, 1, 0.2f), "Filter resonance.");
            ids.fltBlend = add (ParamSpec::make ("flt.blend", "Filter blend", 0, 1, 0.0f), "How much of the filter is heard.");
            ids.fltMode  = add (ParamSpec::make ("flt.mode", "Filter mode", 0, 2, 1, 1, 3), "Always, only during events, or tails (events only; same for inserts).");
            ids.crush    = add (ParamSpec::make ("crush", "Crush", 0, 1, 0.5f), "Bit depth and sample-rate reduction together.");
            ids.crushBlend = add (ParamSpec::make ("crush.blend", "Crush blend", 0, 1, 0.0f), "How much of the crusher is heard.");
            ids.crushMode  = add (ParamSpec::make ("crush.mode", "Crush mode", 0, 2, 1, 1, 3), "Always, only during events, or tails.");
            ids.dlyTime  = add (ParamSpec::make ("dly.time", "Echo time", 7, vc::kNumDivisions - 1, 10, 1, vc::kNumDivisions - 7), "Echo time, in note values.");
            ids.dlyFb    = add (ParamSpec::make ("dly.fb", "Echo feedback", 0, 0.95f, 0.45f), "Echo feedback (guarded below runaway).");
            ids.dlyBlend = add (ParamSpec::make ("dly.blend", "Echo blend", 0, 1, 0.0f), "Echo send level.");
            ids.dlyMode  = add (ParamSpec::make ("dly.mode", "Echo mode", 0, 2, 2, 1, 3),
                                "Always: echoes everything. Events only: echoes only sound during events. Tails: only events are sent, but echoes ring on.");
            ids.difSize  = add (ParamSpec::make ("dif.size", "Diffuse size", 0, 1, 0.5f), "Size of the diffuser space.");
            ids.difDecay = add (ParamSpec::make ("dif.decay", "Diffuse decay", 0, 0.97f, 0.7f), "How long the diffuser rings.");
            ids.difBlend = add (ParamSpec::make ("dif.blend", "Diffuse blend", 0, 1, 0.0f), "Diffuser send level.");
            ids.difMode  = add (ParamSpec::make ("dif.mode", "Diffuse mode", 0, 2, 2, 1, 3), "Always, only during events, or tails.");
            ids.mix      = add (global (ParamSpec::make ("mix", "Dry/wet", 0, 1, 1.0f)),
                                "Balance of the processed and the original signal. Between events the input already passes through.");
            ids.inGain   = add (global (ParamSpec::make ("ingain", "Input gain", -24.0f, 24.0f, 0.0f)), "Level into PLEIADIC.");
            ids.outGain  = add (global (ParamSpec::make ("outgain", "Output gain", -24.0f, 24.0f, 0.0f)), "Level out, before the safety limiter.");
            c.initState();

            main.id = 0;
            for (int g = 0; g < kMaxGhosts; ++g) ghosts[size_t (g)].id = g + 1;
        }

        vc::VectorCore& vector() noexcept { return *core; }
        const Ids& paramIds() const noexcept { return ids; }
        vcdsp::Meters& meters() noexcept { return meterState; }
        Activity& activity() noexcept { return act; }

        void prepare (double sampleRate, int maxBlock)
        {
            sr = float (sampleRate);
            core->prepare (sampleRate, maxBlock);
            cap.reset();
            main.reset(); for (auto& g : ghosts) g.reset();
            for (auto& f : flt) f.reset();
            delay.prepare (sr); diffuser.prepare (sr);
            limiter.prepare (sampleRate);
            crushHold[0] = crushHold[1] = 0; crushPhase = 0;
            prevWetL = prevWetR = 0; motionAccum = 0; freePpq = 0; envSmooth = 0;
            inEnv = recEnv = 0; recGain = 1; envIn = 1.0f / (0.5f * sr); envRec = 1.0f / (0.05f * sr);
            inR.reset (gainOf (ids.inGain)); outR.reset (gainOf (ids.outGain)); mixR.reset (core->plain (ids.mix));
        }

        void process (float* const* io, int numChannels, int numSamples, const float* const* sidechain, int sidechainChannels,
                      const vc::Transport& t) noexcept
        {
            auto& c = *core;
            float inPeak = 0.0f, outPeak = 0.0f; bool inClip = false, limiting = false;
            inR.setTarget (gainOf (ids.inGain), numSamples);
            for (int i = 0; i < numSamples; ++i)
            {
                const float g = inR.next();
                for (int ch = 0; ch < numChannels; ++ch)
                {
                    inClip |= std::fabs (io[ch][i]) > 1.0f;
                    io[ch][i] *= g;
                    inPeak = std::max (inPeak, std::fabs (io[ch][i]));
                }
            }

            c.beginBlock (t);
            const float* const* det = (sidechain && sidechainChannels > 0) ? sidechain : io;
            const int detCh = (sidechain && sidechainChannels > 0) ? sidechainChannels : numChannels;
            const double bpm = std::max (20.0, t.bpm);
            const double beatsPerSample = bpm / 60.0 / double (sr);
            double ppq = t.isPlaying ? t.ppqPosition : freePpq;
            const float declick = 0.0015f * sr, fadeIn = 1.0f / (0.002f * sr), fadeOut = 1.0f / (0.004f * sr);

            for (int start = 0; start < numSamples; start += vc::kControlBlock)
            {
                const int n = std::min (vc::kControlBlock, numSamples - start);
                c.tick (det, detCh, start, n);
                const float dt = float (n) / sr;

                // Context and decisions for this tick.
                Context ctx;
                ctx.spb = 60.0 / bpm * double (sr);
                ctx.scale = c.index (ids.scale);
                ctx.map = c.index (ids.map) == 1;
                ctx.mapX = c.puckX(); ctx.mapY = c.puckY();
                ctx.mapRange = c.plain (ids.mapRange);
                ctx.seed = uint32_t (c.index (ids.seed) + 1);
                const int pat = kPatternBars[std::clamp (c.index (ids.pattern), 0, kNumPatterns - 1)];
                readDecisions (main);
                ctx.patternSteps = (pat > 0 && t.isPlaying) ? std::max (1, int (std::lround (pat * 4.0 / kGridBeats[std::clamp (int (main.d[dGrid]), 0, kNumGrids - 1)]))) : 0;

                const int numGhosts = c.index (ids.ghosts);
                const double ghostBeats = kGhostDelayBeats[std::clamp (c.index (ids.ghostDelay), 0, kNumGhostDelays - 1)];
                for (int g = 0; g < numGhosts; ++g)
                {
                    float gx, gy;
                    c.puckEngine().positionBeatsAgo (ghostBeats * double (g + 1), bpm, gx, gy);
                    float norm[kNumDecisions];
                    c.valuesAt (gx, gy, ids.d, kNumDecisions, norm);
                    for (int k = 0; k < kNumDecisions; ++k) ghosts[size_t (g)].d[k] = specPlain (ids.d[k], norm[k]);
                    act.ghostX[size_t (g)].store (gx, std::memory_order_relaxed); act.ghostY[size_t (g)].store (gy, std::memory_order_relaxed);
                }

                // Motion trigger: distance travelled by the puck fires events.
                const float motion = c.plain (ids.motion);
                bool motionFire = false;
                if (motion > 0.001f)
                {
                    motionAccum += c.puckEngine().speedNormalized() * 4.0f * dt;
                    const float threshold = 0.5f + (0.03f - 0.5f) * motion;
                    if (motionAccum > threshold) { motionAccum = 0.0f; motionFire = true; }
                }
                else motionAccum = 0.0f;

                // FX settings.
                const float tone = c.plain (ids.fltTone), res = c.plain (ids.fltRes);
                const float cutoff = tone <= 0.0f ? 20000.0f * std::pow (2.0f, tone * 9.0f) : 20.0f * std::pow (2.0f, tone * 9.0f);
                for (auto& f : flt) f.set (cutoff, res, sr);
                const float crush = c.plain (ids.crush);
                const float bits = 16.0f - 13.0f * crush, crushStep = 1.0f + 31.0f * crush * crush;
                const float quant = std::pow (2.0f, bits - 1.0f);
                delay.set (vc::kDivisionBeats[std::clamp (c.index (ids.dlyTime) + 7, 0, vc::kNumDivisions - 1)] * ctx.spb, c.plain (ids.dlyFb));
                diffuser.set (c.plain (ids.difSize), c.plain (ids.difDecay));
                const float bFlt = c.plain (ids.fltBlend), bCr = c.plain (ids.crushBlend), bDly = c.plain (ids.dlyBlend), bDif = c.plain (ids.difBlend);
                const int mFlt = c.index (ids.fltMode), mCr = c.index (ids.crushMode), mDly = c.index (ids.dlyMode), mDif = c.index (ids.difMode);
                const float recursion = std::min (0.9f, c.plain (ids.recursion));
                const float ghostGain = std::pow (10.0f, c.plain (ids.ghostLevel) / 20.0f);
                mixR.setTarget (c.plain (ids.mix), n);
                outR.setTarget (gainOf (ids.outGain), n);

                for (int i = start; i < start + n; ++i)
                {
                    const float inL = io[0][i], inRt = io[std::min (1, numChannels - 1)][i];
                    // Record first (with recursion), so 'now' includes this sample.
                    cap.push (inL + recursion * prevWetL, inRt + recursion * prevWetR);

                    if (motionFire && i == start) log (main.trigger (cap, ctx), main.lastPitch, 0);
                    log (main.step (ppq, cap, ctx), main.lastPitch, 0);
                    for (int g = 0; g < numGhosts; ++g)
                    {
                        Context gctx = ctx; gctx.map = false; gctx.patternSteps = ctx.patternSteps;
                        log (ghosts[size_t (g)].step (ppq, cap, gctx), ghosts[size_t (g)].lastPitch, g + 1);
                    }

                    // Main: live input between events, the event while one plays.
                    float el, er;
                    main.process (cap, declick, fadeIn, fadeOut, el, er);
                    const float occ = main.occupancy();
                    float wl = inL * (1.0f - occ) + el, wr = inRt * (1.0f - occ) + er;
                    float evEnv = occ;
                    for (int g = 0; g < kMaxGhosts; ++g)
                    {
                        auto& gh = ghosts[size_t (g)];
                        float gl, gr;
                        gh.process (cap, declick, fadeIn, fadeOut, gl, gr);
                        // Ghosts sit to alternate sides.
                        const float side = (g & 1) ? 0.6f : -0.6f;
                        wl += gl * ghostGain * std::min (1.0f, 1.0f - side); wr += gr * ghostGain * std::min (1.0f, 1.0f + side);
                        evEnv = std::max (evEnv, gh.occupancy());
                    }
                    envSmooth += (evEnv - envSmooth) * 0.002f;
                    const float env = std::max (evEnv, envSmooth);

                    // FX chain: filter -> crush (inserts), echo -> diffuse (sends).
                    auto insertGain = [env] (int mode, float blend) { return blend * (mode == int (TailMode::Always) ? 1.0f : env); };
                    if (bFlt > 0.001f)
                    {
                        float lpl, hpl, lpr, hpr;
                        flt[0].tick (wl, lpl, hpl); flt[1].tick (wr, lpr, hpr);
                        const float fl = tone <= 0.0f ? lpl : hpl, fr = tone <= 0.0f ? lpr : hpr;
                        const float k = insertGain (mFlt, bFlt);
                        wl += (fl - wl) * k; wr += (fr - wr) * k;
                    }
                    if (bCr > 0.001f)
                    {
                        if ((crushPhase += 1.0f) >= crushStep) { crushPhase -= crushStep; crushHold[0] = std::round (wl * quant) / quant; crushHold[1] = std::round (wr * quant) / quant; }
                        const float k = insertGain (mCr, bCr);
                        wl += (crushHold[0] - wl) * k; wr += (crushHold[1] - wr) * k;
                    }
                    auto send = [env] (int mode, float in) { return mode == int (TailMode::Always) ? in : in * env; };
                    auto ret  = [env] (int mode, float out) { return mode == int (TailMode::Events) ? out * env : out; };
                    if (bDly > 0.001f)
                    {
                        float dl, dr;
                        delay.process (send (mDly, wl), send (mDly, wr), dl, dr);
                        wl += ret (mDly, dl) * bDly; wr += ret (mDly, dr) * bDly;
                    }
                    if (bDif > 0.001f)
                    {
                        float fl, fr;
                        diffuser.process (send (mDif, wl), send (mDif, wr), fl, fr);
                        wl += ret (mDif, fl) * bDif; wr += ret (mDif, fr) * bDif;
                    }
                    if (! std::isfinite (wl) || ! std::isfinite (wr)) { wl = wr = 0.0f; }
                    // Recursion path: soft-limited, and guarded so the loop can never
                    // sustain itself louder than the recent input (it fades in silence).
                    if (recursion > 0.0f)
                    {
                        inEnv  += (0.5f * (inL * inL + inRt * inRt) - inEnv) * envIn;
                        recEnv += (0.5f * (wl * wl + wr * wr) * recursion * recursion - recEnv) * envRec;
                        const float capG = recEnv > 1e-12f ? std::min (1.0f, std::sqrt ((inEnv + 1e-8f) * 2.0f / recEnv)) : 1.0f;
                        recGain += (capG - recGain) * (capG < recGain ? envRec : envIn);
                    }
                    prevWetL = std::tanh (wl) * recGain; prevWetR = std::tanh (wr) * recGain;

                    const float mx = mixR.next(), og = outR.next();
                    float out[2] = { (inL + (wl - inL) * mx) * og, (inRt + (wr - inRt) * mx) * og };
                    limiting |= std::max (std::fabs (out[0]), std::fabs (out[1])) > 0.977f;
                    limiter.process (out[0], out[1], 0.977f);
                    outPeak = std::max (outPeak, std::max (std::fabs (out[0]), std::fabs (out[1])));
                    for (int ch = 0; ch < numChannels; ++ch) io[ch][i] = out[std::min (ch, 1)];
                    ppq += beatsPerSample;
                }
            }
            if (! t.isPlaying) freePpq = ppq;
            c.endBlock();

            // GUI state.
            act.occupancy.store (main.occupancy(), std::memory_order_relaxed);
            for (int g = 0; g < kMaxGhosts; ++g) act.ghostOcc[size_t (g)].store (ghosts[size_t (g)].occupancy(), std::memory_order_relaxed);
            if (const auto* v = main.current())
            {
                const double spb = 60.0 / bpm * double (sr);
                act.sliceBack.store (float ((double (cap.now()) - v->start) / spb), std::memory_order_relaxed);
                act.sliceLen.store (float (v->slice / spb), std::memory_order_relaxed);
            }
            else act.sliceLen.store (0.0f, std::memory_order_relaxed);
            auto raise = [] (std::atomic<float>& a, float v) { float cur = a.load (std::memory_order_relaxed);
                while (v > cur && ! a.compare_exchange_weak (cur, v, std::memory_order_relaxed)) {} };
            raise (meterState.inPeak, inPeak); raise (meterState.outPeak, outPeak);
            if (inClip) meterState.inputClipped.store (true, std::memory_order_relaxed);
            if (limiting) meterState.limiting.store (true, std::memory_order_relaxed);
        }

        // Plain value of one decision setting for the main puck (tests and GUI).
        const Decider& mainDecider() const noexcept { return main; }
        uint32_t eventsStarted() const noexcept { return eventCount; }
        uint32_t motionEvents() const noexcept { return motionCount; }
        uint32_t ghostEvents() const noexcept { return ghostCount; }

        // "Corners": Clean (bottom left), Stutter (bottom right), Scatter (top left), Dust (top right).
        void loadDemoPatch()
        {
            auto& v = *core;
            auto set = [&v] (int node, int p, float plain) { v.setValue (node, p, v.spec (p).toNormalized (plain)); };
            auto setAll = [&] (int p, float plain) { for (int n = 0; n < 4; ++n) set (n, p, plain); };
            const auto& d = ids.d;
            enum { Clean = 0, Stutter = 1, Scatter = 2, Dust = 3 };

            setAll (d[dGrid], 5.0f);   // 1/16
            // Clean: nothing happens.
            set (Clean, d[dRepeat], 0.0f);
            // Stutter: dense repeats that roll shorter, gated tight.
            set (Stutter, d[dRepeat], 0.55f); set (Stutter, d[dSlice], 5.0f); set (Stutter, d[dHold], 2.0f);
            set (Stutter, d[dShrink], 0.82f); set (Stutter, d[dDecay], 0.92f); set (Stutter, d[dGate], 0.7f);
            set (Stutter, d[dSpread], 0.2f);
            // Scatter: older slices, reversed and re-pitched along the scale.
            set (Scatter, d[dRepeat], 0.45f); set (Scatter, d[dSlice], 3.0f); set (Scatter, d[dScramble], 0.8f); set (Scatter, d[dRange], 4.0f);
            set (Scatter, d[dReverse], 0.45f); set (Scatter, d[dPitch], 0.5f); set (Scatter, d[dPitchRange], 4.0f);
            set (Scatter, d[dRampChance], 0.2f); set (Scatter, d[dRamp], -1.0f); set (Scatter, d[dSpread], 0.6f);
            // Dust: long grains, crushed and diffused.
            set (Dust, d[dRepeat], 0.6f); set (Dust, d[dSlice], 1.0f); set (Dust, d[dHold], 4.0f); set (Dust, d[dGrain], 0.9f);
            set (Dust, d[dGrainSize], 70.0f); set (Dust, d[dScramble], 0.4f); set (Dust, d[dPitch], 0.25f); set (Dust, d[dSpread], 0.8f);
            set (Dust, ids.crushBlend, 0.45f); set (Dust, ids.crush, 0.55f); set (Dust, ids.difBlend, 0.6f);
            set (Dust, ids.fltBlend, 0.6f); set (Dust, ids.fltTone, -0.25f);
            setAll (ids.dlyBlend, 0.0f);
            set (Scatter, ids.dlyBlend, 0.3f);
            setAll (ids.motion, 0.35f);
            setAll (ids.ghosts, 1.0f); setAll (ids.ghostDelay, 3.0f);

            // Macro 1 drives Entropy; the random source wobbles the grain size.
            const int r1 = v.addRoute (vc::SrcMacro1, vc::RouteTarget::Param, d[dEntropy], 0.5f, true);
            (void) r1;
            v.addRoute (vc::SrcRandom, vc::RouteTarget::Param, d[dGrainSize], 0.15f, true);
            v.state().puck.motion = vc::PuckMotion::Manual;
            v.commit();
            v.setMacro (0, 0.5f);
        }

    private:
        float gainOf (int p) const noexcept { return std::pow (10.0f, core->plain (p) / 20.0f); }
        float specPlain (int p, float norm) const noexcept { return core->spec (p).toPlain (norm); }
        void readDecisions (Decider& dec) noexcept
        {
            for (int k = 0; k < kNumDecisions; ++k) dec.d[k] = core->plain (ids.d[k]);
            dec.d[dGrid] = float (core->index (ids.d[dGrid]));
            dec.d[dSlice] = float (core->index (ids.d[dSlice]));
        }
        void log (uint32_t flags, int pitch, int ghost) noexcept
        {
            if (flags == 0) return;
            ++eventCount;
            if (flags & fMotion) ++motionCount;
            if (ghost > 0) ++ghostCount;
            const uint32_t entry = flags | (uint32_t (ghost & 15) << 12) | (uint32_t (pitch + 128) << 16);
            const uint32_t n = act.logCount.load (std::memory_order_relaxed);
            act.log[n % act.log.size()].store (entry, std::memory_order_relaxed);
            act.logCount.store (n + 1, std::memory_order_release);
        }

        std::unique_ptr<vc::VectorCore> core;
        Ids ids {};
        Capture cap;
        Decider main;
        std::array<Decider, kMaxGhosts> ghosts {};
        std::array<Svf, 2> flt {};
        PingPong delay;
        FdnDiffuser diffuser;
        vcdsp::SafetyLimiter limiter;
        vcdsp::Ramp inR, outR, mixR;
        vcdsp::Meters meterState;
        Activity act;
        float sr = 48000.0f, prevWetL = 0, prevWetR = 0, motionAccum = 0, envSmooth = 0;
        float inEnv = 0, recEnv = 0, recGain = 1, envIn = 1e-4f, envRec = 1e-3f;
        float crushHold[2] {}, crushPhase = 0;
        double freePpq = 0;
        uint32_t eventCount = 0, motionCount = 0, ghostCount = 0;
    };
}
