#pragma once

#include "Config.h"
#include "Scales.h"
#include "State.h"
#include <cmath>
#include <array>
#include <climits>
#include <cstdint>

namespace vc
{
    // Response bend used by routes and MSEG segments. b in [-1, 1].
    inline float bendCurve (float u, float b) noexcept
    {
        u = std::fmin (std::fmax (u, 0.0f), 1.0f);
        if (b > 0.0001f)  return std::pow (u, 1.0f + 4.0f * b);
        if (b < -0.0001f) return 1.0f - std::pow (1.0f - u, 1.0f - 4.0f * b);
        return u;
    }

    // Small fast RNG (xorshift32). Deterministic per instance.
    struct Rng
    {
        uint32_t s = 0x9E3779B9u;
        void seed (uint32_t v) noexcept { s = v ? v : 0x9E3779B9u; }
        uint32_t next() noexcept { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
        float uniform() noexcept { return float (next() >> 8) * (1.0f / 16777216.0f); }
    };

    // Shared clock helper: works out a cycle position for synced or free sources.
    struct PhaseClock
    {
        double freePhase = 0.0;   // cycles, used when free-running or transport stopped
        double syncShift = 0.0;   // cycles, set on retrigger while synced

        // Returns the absolute cycle position (integer part = cycle count).
        double advance (bool synced, double cyclesPerSecond, double beatsPerCycle,
                        const Transport& t, double ppqAtTick, double dtSeconds) noexcept
        {
            if (synced && t.isPlaying)
            {
                const double pos = ppqAtTick / beatsPerCycle + syncShift;
                freePhase = pos;    // keep continuity if transport stops
                return pos;
            }
            const double rate = synced ? (t.bpm / 60.0) / beatsPerCycle : cyclesPerSecond;
            freePhase += rate * dtSeconds;
            return freePhase;
        }

        void retrigger (bool synced, const Transport& t, double ppqAtTick, double beatsPerCycle) noexcept
        {
            if (synced && t.isPlaying)
            {
                // Shift the grid so that this moment becomes the start of a cycle.
                const double p = ppqAtTick / beatsPerCycle;
                syncShift = std::ceil (p) - p;   // pos = p + shift is now a whole number
            }
            freePhase = std::floor (freePhase) + 1.0;   // start of a fresh cycle
        }
    };

    // ---- LFO ---------------------------------------------------------------
    enum class LfoShape : int { Sine = 0, Triangle, SawUp, SawDown, Square, SampleHold, SmoothRandom, Count };

    struct LfoSettings
    {
        bool synced = true; float rateHz = 1.0f; int division = 7; int shape = 0; float phase = 0.0f;
        double beatsOverride = 0.0;   // > 0: cycle length in beats (gear-linked), instead of 'division'
    };

    class Lfo
    {
    public:
        void reset (uint32_t seed) noexcept
        {
            rng.seed (seed); clock = {}; lastCycle = -1; held = prevHeld = rng.uniform();
            currentShape = prevShape = 0; xfade = 1.0f; curBeats = 0.0; beatsFade = 1.0f;
        }

        float tick (const LfoSettings& s, const Transport& t, double ppq, double dt) noexcept
        {
            const double beats = s.beatsOverride > 0.0 ? s.beatsOverride : kDivisionBeats[clampDiv (s.division)];
            // A new cycle length while locked to the host would jump the phase:
            // crossfade from the old length (also host-locked) to the new one.
            if (curBeats > 0.0 && beats != curBeats && s.synced && t.isPlaying)
            {
                prevBeats = curBeats; beatsFade = 0.0f;
            }
            curBeats = beats;
            const double pos = clock.advance (s.synced, s.rateHz, beats, t, ppq, dt) + s.phase;
            const auto cycle = (int64_t) std::floor (pos);
            const float ph = float (pos - std::floor (pos));
            if (cycle != lastCycle) { prevHeld = held; held = rng.uniform(); lastCycle = cycle; }

            if (s.shape != currentShape)
            {
                prevShape = currentShape; currentShape = s.shape; xfade = 0.0f;
            }
            float v = shapeValue (currentShape, ph);
            if (xfade < 1.0f)
            {
                xfade = std::fmin (1.0f, xfade + float (dt / 0.03));   // 30 ms crossfade between shapes
                v = v * xfade + shapeValue (prevShape, ph) * (1.0f - xfade);
            }
            if (beatsFade < 1.0f)
            {
                beatsFade = std::fmin (1.0f, beatsFade + float (dt / 0.06));   // 60 ms between cycle lengths
                const double prevPos = ppq / prevBeats + clock.syncShift + s.phase;
                const float prevPh = float (prevPos - std::floor (prevPos));
                v = v * beatsFade + shapeValue (currentShape, prevPh) * (1.0f - beatsFade);
            }
            return v;
        }

        double cycleBeats() const noexcept { return curBeats; }

        void retrigger (const LfoSettings& s, const Transport& t, double ppq) noexcept
        {
            clock.retrigger (s.synced, t, ppq, s.beatsOverride > 0.0 ? s.beatsOverride : kDivisionBeats[clampDiv (s.division)]);
        }

    private:
        static int clampDiv (int d) noexcept { return d < 0 ? 0 : (d >= kNumDivisions ? kNumDivisions - 1 : d); }

        float shapeValue (int shape, float ph) const noexcept
        {
            constexpr float twoPi = 6.28318530718f;
            switch ((LfoShape) shape)
            {
                case LfoShape::Sine:         return 0.5f - 0.5f * std::cos (twoPi * ph);
                case LfoShape::Triangle:     return ph < 0.5f ? ph * 2.0f : 2.0f - ph * 2.0f;
                case LfoShape::SawUp:        return ph;
                case LfoShape::SawDown:      return 1.0f - ph;
                case LfoShape::Square:       return ph < 0.5f ? 1.0f : 0.0f;
                case LfoShape::SampleHold:   return held;
                case LfoShape::SmoothRandom: { const float k = 0.5f - 0.5f * std::cos (3.14159265f * ph);
                                               return prevHeld + (held - prevHeld) * k; }
                default: return 0.0f;
            }
        }

        PhaseClock clock;
        Rng rng;
        int64_t lastCycle = -1;
        float held = 0.5f, prevHeld = 0.5f;
        int currentShape = 0, prevShape = 0;
        float xfade = 1.0f;
        double curBeats = 0.0, prevBeats = 1.0;
        float beatsFade = 1.0f;
    };

    // ---- MSEG (multi-segment envelope / drawn LFO) ---------------------------
    struct MsegSettings { bool synced = true; float rateHz = 0.5f; int division = 2; bool oneShot = false; float humanize = 0.0f; };

    class Mseg
    {
    public:
        void reset (uint32_t seed = 0x5EEDu) noexcept { clock = {}; shotPos = 1.0; rng.seed (seed); lastCycle = INT64_MIN; jitter.fill (0.5f); }

        float tick (const MsegSettings& s, const MsegShape& shape, const Transport& t, double ppq, double dt) noexcept
        {
            const double beats = kDivisionBeats[s.division < 0 ? 0 : (s.division >= kNumDivisions ? kNumDivisions - 1 : s.division)];
            double ph;
            if (s.oneShot)
            {
                const double rate = s.synced ? (t.bpm / 60.0) / beats : s.rateHz;
                shotPos = std::fmin (1.0, shotPos + rate * dt);
                ph = shotPos;
            }
            else
            {
                const double pos = clock.advance (s.synced, s.rateHz, beats, t, ppq, dt);
                ph = pos - std::floor (pos);
                const auto cycle = (int64_t) std::floor (pos);
                if (cycle != lastCycle) { lastCycle = cycle; drawJitter(); }   // new variation every cycle
            }
            lastPhase = float (ph);
            if (s.humanize <= 0.0001f) return evaluate (shape, float (ph));
            return evaluateHumanized (shape, float (ph), s.humanize);
        }

        void retrigger (const MsegSettings& s, const Transport& t, double ppq) noexcept
        {
            shotPos = 0.0;
            drawJitter();
            clock.retrigger (s.synced, t, ppq, kDivisionBeats[s.division < 0 ? 0 : (s.division >= kNumDivisions ? kNumDivisions - 1 : s.division)]);
        }

        static float evaluate (const MsegShape& shape, float x) noexcept
        {
            const int n = shape.numPoints;
            if (n <= 0) return 0.0f;
            if (n == 1 || x <= shape.points[0].x) return shape.points[0].y;
            for (int i = 1; i < n; ++i)
            {
                const auto& a = shape.points[i - 1];
                const auto& b = shape.points[i];
                if (x <= b.x)
                {
                    const float w = b.x - a.x;
                    const float u = w > 1e-6f ? (x - a.x) / w : 1.0f;
                    return a.y + (b.y - a.y) * bendCurve (u, b.curve);
                }
            }
            return shape.points[n - 1].y;
        }

        // Humanize: each point's level moves by up to +/- amount/2, redrawn every cycle.
        float evaluateHumanized (const MsegShape& shape, float x, float amount) const noexcept
        {
            MsegShape varied = shape;   // small POD copy (32 points), no allocation
            for (int i = 0; i < varied.numPoints; ++i)
                varied.points[size_t (i)].y = std::fmin (1.0f, std::fmax (0.0f, varied.points[size_t (i)].y + (jitter[size_t (i)] - 0.5f) * amount));
            return evaluate (varied, x);
        }

        float phase() const noexcept { return lastPhase; }

    private:
        void drawJitter() noexcept { for (auto& j : jitter) j = rng.uniform(); }

        PhaseClock clock;
        double shotPos = 1.0;
        Rng rng;
        int64_t lastCycle = INT64_MIN;
        float lastPhase = 0.0f;
        std::array<float, kMaxMsegPoints> jitter {};
    };

    // Random shape: 'points' breakpoints from x=0 to x=1 with random levels and
    // curves. 'smooth' (0..1) limits how far neighbouring levels can jump.
    inline void generateRandomShape (MsegShape& shape, Rng& rng, int points, float smooth) noexcept
    {
        points = points < 2 ? 2 : (points > kMaxMsegPoints ? kMaxMsegPoints : points);
        shape.numPoints = points;
        float y = rng.uniform();
        for (int i = 0; i < points; ++i)
        {
            auto& p = shape.points[size_t (i)];
            if (i == 0) p.x = 0.0f;
            else if (i == points - 1) p.x = 1.0f;
            else p.x = (float (i) + (rng.uniform() - 0.5f) * 0.6f) / float (points - 1);
            const float jump = (rng.uniform() - 0.5f) * 2.0f * (1.0f - 0.85f * smooth);
            y = std::fmin (1.0f, std::fmax (0.0f, i == 0 ? y : y + jump));
            p.y = y;
            p.curve = (rng.uniform() - 0.5f) * 1.2f * smooth;
        }
        shape.points[size_t (points - 1)].y = shape.points[0].y;   // loops seamlessly
    }

    // ---- Step lane (per-step envelope, chance, ratchet; own length = polymeter) --
    struct StepSettings { int division = 13; int length = 16; float swing = 0.0f; };

    class StepLane
    {
    public:
        void reset (uint32_t seed) noexcept { rng.seed (seed); beatClock = 0.0; lastAbsStep = -1; stepOn = true; }

        float tick (const StepSettings& s, const StepLaneData& d, const Transport& t, double ppq, double dt) noexcept
        {
            const double stepBeats = kDivisionBeats[s.division < 0 ? 0 : (s.division >= kNumDivisions ? kNumDivisions - 1 : s.division)];
            double beatPos;
            if (t.isPlaying) beatPos = ppq; else { beatClock += dt * t.bpm / 60.0; beatPos = beatClock; }
            if (t.isPlaying) beatClock = ppq;

            // Swing: steps come in pairs; the first of each pair is lengthened.
            const double pairPos = beatPos / (2.0 * stepBeats);
            const auto pairIndex = (int64_t) std::floor (pairPos);
            const double inPair = (pairPos - double (pairIndex)) * 2.0;          // 0..2
            const double split = 1.0 + std::fmin (0.75, std::fmax (0.0, double (s.swing)));
            int64_t absStep; double local;
            if (inPair < split) { absStep = pairIndex * 2;     local = inPair / split; }
            else                { absStep = pairIndex * 2 + 1; local = (inPair - split) / (2.0 - split); }

            const int len = s.length < 1 ? 1 : (s.length > kMaxSteps ? kMaxSteps : s.length);
            const int idx = int (((absStep % len) + len) % len);
            const Step& st = d.steps[idx];

            if (absStep != lastAbsStep) { lastAbsStep = absStep; stepOn = rng.uniform() < st.chance; }
            if (! stepOn) return 0.0f;

            const int r = st.ratchet < 1 ? 1 : (st.ratchet > 4 ? 4 : st.ratchet);
            const double sub = local * r;
            const float u = float (sub - std::floor (sub));
            return st.level * envelope (u, st.attack, st.release);
        }

        int currentStep (const StepSettings& s) const noexcept
        {
            const int len = s.length < 1 ? 1 : s.length;
            return lastAbsStep < 0 ? 0 : int (lastAbsStep % len);
        }

    private:
        static float envelope (float u, float a, float r) noexcept
        {
            a = std::fmax (a, 0.0005f); r = std::fmax (r, 0.0005f);
            float e = 1.0f;
            if (u < a) e = u / a;
            if (u > 1.0f - r) e = std::fmin (e, (1.0f - u) / r);
            return std::fmax (0.0f, std::fmin (1.0f, e));
        }

        Rng rng;
        double beatClock = 0.0;
        int64_t lastAbsStep = -1;
        bool stepOn = true;
    };

    // ---- Envelope follower + transient detector ------------------------------
    struct FollowerSettings
    {
        float attackMs = 5.0f, releaseMs = 120.0f, gainDb = 0.0f;
        bool rms = false; float hpHz = 20.0f, lpHz = 20000.0f;
        float transientSensitivity = 0.5f;   // 0..1
    };

    class Follower
    {
    public:
        void prepare (double sampleRate) noexcept { sr = sampleRate; reset(); }
        void reset() noexcept { env = fast = slow = hpState = hpPrev = lpState = 0.0f; pulse = 0.0f; holdoff = 0; triggered = false; }

        // Process one control block of mono detector audio. Returns true if a transient fired.
        bool process (const FollowerSettings& s, const float* mono, int n) noexcept
        {
            const float aEnv = coef (s.attackMs), rEnv = coef (s.releaseMs);
            const float aFast = coef (0.5f), rFast = coef (25.0f);
            const float aSlow = coef (15.0f), rSlow = coef (250.0f);
            const float hpA = std::exp (-6.2831853f * s.hpHz / float (sr));
            const float lpA = std::exp (-6.2831853f * std::fmin (s.lpHz, float (sr) * 0.45f) / float (sr));
            const float gain = std::pow (10.0f, s.gainDb / 20.0f);
            const float ratio = 1.5f + (1.0f - s.transientSensitivity) * 3.0f;   // fast/slow needed to fire
            const int holdoffSamples = int (sr * 0.06);
            bool fired = false;

            for (int i = 0; i < n; ++i)
            {
                float x = mono ? mono[i] * gain : 0.0f;
                // One-pole high-pass then low-pass on the detector path.
                const float hp = hpA * (hpState + x - hpPrev); hpPrev = x; hpState = hp;
                lpState = hp + lpA * (lpState - hp);
                float d = std::fabs (lpState);
                if (s.rms) d = d * d;

                env  = d + (d > env  ? aEnv  : rEnv)  * (env  - d);
                fast = d + (d > fast ? aFast : rFast) * (fast - d);
                slow = d + (d > slow ? aSlow : rSlow) * (slow - d);

                if (holdoff > 0) --holdoff;
                else if (fast > 0.003f && fast > slow * ratio) { fired = true; holdoff = holdoffSamples; }
            }

            const float level = s.rms ? std::sqrt (std::fmax (env, 0.0f)) : env;
            const float db = 20.0f * std::log10 (std::fmax (level, 1e-6f));
            value = std::fmin (1.0f, std::fmax (0.0f, (db + 60.0f) / 60.0f));   // -60..0 dBFS -> 0..1

            const float dt = float (n / sr);
            pulse *= std::exp (-dt / 0.12f);
            if (fired) pulse = 1.0f;
            triggered = fired;
            return fired;
        }

        float level() const noexcept { return value; }
        float transientPulse() const noexcept { return pulse; }

    private:
        float coef (float ms) const noexcept { return std::exp (-1.0f / (std::fmax (ms, 0.05f) * 0.001f * float (sr))); }

        double sr = 48000.0;
        float env = 0, fast = 0, slow = 0, hpState = 0, hpPrev = 0, lpState = 0;
        float value = 0, pulse = 0;
        int holdoff = 0;
        bool triggered = false;
    };

    // ---- Random -------------------------------------------------------------
    enum class RandomMode : int { SampleHold = 0, Smooth, Drunk, Count };
    struct RandomSettings { float rateHz = 2.0f; int mode = 1; };

    class RandomSource
    {
    public:
        void reset (uint32_t seed) noexcept { rng.seed (seed); a = b = cur = rng.uniform(); phase = 0.0; }

        float tick (const RandomSettings& s, double dt) noexcept
        {
            phase += s.rateHz * dt;
            while (phase >= 1.0)
            {
                phase -= 1.0; a = b;
                if ((RandomMode) s.mode == RandomMode::Drunk)
                    b = std::fmin (1.0f, std::fmax (0.0f, b + (rng.uniform() - 0.5f) * 0.25f));
                else
                    b = rng.uniform();
            }
            const float p = float (phase);
            switch ((RandomMode) s.mode)
            {
                case RandomMode::SampleHold: cur = b; break;
                default: { const float k = 0.5f - 0.5f * std::cos (3.14159265f * p); cur = a + (b - a) * k; }
            }
            return cur;
        }

    private:
        Rng rng;
        float a = 0.5f, b = 0.5f, cur = 0.5f;
        double phase = 0.0;
    };
}
