// ORRERY effect modules. Each module reads six normalized (0..1) settings once
// per control tick (setParams) and processes stereo audio sample by sample.
#pragma once

#include "vc/Config.h"
#include "vc/Scales.h"
#include "vc/Sources.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace orrery
{
    constexpr float kPi = 3.14159265358979f;
    constexpr float kTwoPi = 6.28318530717959f;

    inline float expMap (float n, float lo, float hi) noexcept { return lo * std::pow (hi / lo, std::clamp (n, 0.0f, 1.0f)); }
    inline int   stepMap (float n, int count) noexcept { return std::clamp (int (std::lround (n * float (count - 1))), 0, count - 1); }
    inline float bipolar (float n) noexcept { return std::clamp (n, 0.0f, 1.0f) * 2.0f - 1.0f; }

    // ---- Module catalogue ------------------------------------------------------
    enum class ModuleType : int { None = 0, Chorus, Phaser, Shifter, Filter, Tremolo, Width, Ensemble, BbdDelay, Count };
    constexpr int kNumModuleTypes = int (ModuleType::Count);
    constexpr int kSlotParams = 6;

    struct ModuleInfo { const char* name; int numParams; const char* params[kSlotParams]; const char* help[kSlotParams]; };

    constexpr ModuleInfo kModuleInfo[kNumModuleTypes] = {
        { "Empty", 0, {}, {} },
        { "Chorus / flanger", 6, { "Rate", "Depth", "Delay", "Feedback", "Voices", "Spread" },
          { "Sweep speed, 0.02 Hz to 1 kHz. Above about 20 Hz it becomes an audio-rate (FM-like) effect.",
            "How far the delay sweeps.", "Base delay: short is flanger, long is chorus.",
            "Positive is bright and resonant, negative is hollow. Centre is none.",
            "Number of voices, 1 to 4.", "Stereo offset between left and right sweeps." } },
        { "Phaser", 6, { "Rate", "Depth", "Centre", "Feedback", "Stages", "Spread" },
          { "Sweep speed, 0.02 Hz to 1 kHz.", "How far the notches sweep.", "Centre frequency of the sweep.",
            "Positive sharpens the peaks, negative deepens the notches.", "Number of all-pass stages: 2 to 32.",
            "Stereo offset between left and right sweeps." } },
        { "Frequency shifter", 5, { "Shift", "Feedback", "Delay", "Stereo", "Tone" },
          { "Shift in Hz, up to +/-2 kHz. Centre is none. Small amounts beat and swirl; large amounts turn metallic.",
            "Feeds the shifted sound back through, so each pass shifts again: a rising or falling spiral.",
            "Time of each spiral pass.", "Shifts left and right in opposite directions.",
            "Low-pass in the feedback path." } },
        { "Filter", 4, { "Type", "Cutoff", "Resonance", "Drive" },
          { "Low-pass, band-pass, high-pass, comb or vowel. Switching crossfades.",
            "Cutoff, comb pitch, or vowel (A-E-I-O-U) depending on type.", "Emphasis. Tamed so it cannot run away.",
            "Saturation before the filter." } },
        { "Tremolo / pan", 5, { "Rate", "Depth", "Shape", "Pan", "Spread" },
          { "Speed, 0.05 Hz to 1 kHz. Audio rates give ring-mod tones.", "How deep the volume or pan moves.",
            "Sine to square.", "0 moves volume (tremolo), 1 moves position (auto-pan).",
            "Phase offset between left and right." } },
        { "Width", 3, { "Haas", "Width", "Mono below" },
          { "Delays one side up to 30 ms for width without modulation.", "Side level: 0 is mono, 1 unchanged, 2 extra wide.",
            "Keeps everything below this frequency in mono." } },
        { "Ensemble", 3, { "Rate", "Depth", "Tone" },
          { "Speed of the six-voice string-ensemble shimmer.", "Amount of pitch movement.", "Darker to brighter voices." } },
        { "BBD delay", 6, { "Time", "Offset", "Feedback", "Chips", "Clock tone", "Echo pitch" },
          { "Echo time in musical divisions.",
            "Bends the time away from the grid by up to +/-50%. Modulating it swoops the pitch like a real BBD.",
            "Repeats. Past 100% it blooms; a loop-gain guard and soft clipper keep it from running away.",
            "1 to 4 stacked chips. More chips smear and detune the echoes.",
            "How much the BBD clock darkens and roughens long delays, as real chips do.",
            "On: each echo steps through ORRERY's pitch sequence, in the chosen scale." } },
    };

    // ---- Building blocks ---------------------------------------------------------
    // Fractional delay line (linear interpolation), sized at prepare time.
    class DelayLine
    {
    public:
        void prepare (int maxSamples) { buf.assign (size_t (maxSamples + 4), 0.0f); size = int (buf.size()); w = 0; }
        void reset() noexcept { std::fill (buf.begin(), buf.end(), 0.0f); w = 0; }
        inline void push (float x) noexcept { buf[size_t (w)] = x; w = (w + 1 == size) ? 0 : w + 1; }
        inline float read (float delay) const noexcept   // delay in samples, >= 1
        {
            delay = std::clamp (delay, 1.0f, float (size - 3));
            float pos = float (w) - delay;
            if (pos < 0.0f) pos += float (size);
            if (pos >= float (size)) pos -= float (size);   // float rounding can land exactly on 'size'
            int i0 = int (pos);
            if (i0 >= size) i0 = 0;
            const int i1 = (i0 + 1 == size) ? 0 : i0 + 1;
            const float f = pos - float (i0);
            return buf[size_t (i0)] + (buf[size_t (i1)] - buf[size_t (i0)]) * f;
        }
        int capacity() const noexcept { return size - 3; }
    private:
        std::vector<float> buf { 0.0f, 0.0f, 0.0f, 0.0f };
        int size = 4, w = 0;
    };

    struct OnePole   // simple low-pass, cutoff set per control tick
    {
        float a = 0.0f, z = 0.0f;
        void set (float hz, float sr) noexcept { a = std::exp (-kTwoPi * std::min (hz, sr * 0.45f) / sr); }
        inline float lp (float x) noexcept { z = x + a * (z - x); return z; }
    };

    struct Svf   // TPT state-variable filter (same topology as the test plugin)
    {
        float ic1 = 0, ic2 = 0, g = 0.1f, k = 1.0f, a1 = 0, a2 = 0, a3 = 0;
        void set (float hz, float res, float sr) noexcept
        {
            g = std::tan (kPi * std::clamp (hz, 10.0f, sr * 0.49f) / sr);
            k = 2.0f - 1.9f * std::clamp (res, 0.0f, 1.0f);
            a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2;
        }
        inline void tick (float x, float& lp, float& bp, float& hp) noexcept
        {
            const float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0f * v1 - ic1; ic2 = 2.0f * v2 - ic2;
            lp = v2; bp = k * v1; hp = x - k * v1 - v2;
        }
        void reset() noexcept { ic1 = ic2 = 0.0f; }
    };

    // Quadrature oscillator phase helper.
    struct Phasor
    {
        double ph = 0.0;
        inline float next (float hz, float sr) noexcept { ph += double (hz) / sr; ph -= std::floor (ph); return float (ph); }
    };

    // ---- Modules ----------------------------------------------------------------------
    class Module
    {
    public:
        virtual ~Module() = default;
        virtual void prepare (float sampleRate, double bpm) { sr = sampleRate; (void) bpm; }
        virtual void reset() {}
        virtual void setParams (const float* p, double bpm) = 0;
        virtual void process (float& l, float& r) noexcept = 0;
    protected:
        float sr = 48000.0f;
    };

    class Chorus : public Module
    {
    public:
        void prepare (float s, double bpm) override { Module::prepare (s, bpm); for (auto& d : dl) d.prepare (int (s * 0.08f)); }
        void reset() override { for (auto& d : dl) d.reset(); fbL = fbR = 0.0f; }
        void setParams (const float* p, double) override
        {
            rate = expMap (p[0], 0.02f, 1000.0f);
            baseMs = expMap (p[2], 0.3f, 30.0f);
            depthMs = std::clamp (p[1], 0.0f, 1.0f) * std::min (baseMs * 0.9f, 8.0f) + p[1] * 0.2f;
            fb = bipolar (p[3]) * 0.95f;
            voices = 1 + stepMap (p[4], 4);
            spread = std::clamp (p[5], 0.0f, 1.0f) * 0.5f;
        }
        void process (float& l, float& r) noexcept override
        {
            const float ph = osc.next (rate, sr);
            const float inL = l + fbL * fb, inR = r + fbR * fb;
            dl[0].push (inL); dl[1].push (inR);
            float outL = 0, outR = 0;
            for (int v = 0; v < voices; ++v)
            {
                const float off = float (v) / float (voices);
                const float mL = 0.5f + 0.5f * std::sin (kTwoPi * (ph + off));
                const float mR = 0.5f + 0.5f * std::sin (kTwoPi * (ph + off + spread));
                outL += dl[0].read ((baseMs + depthMs * mL) * 0.001f * sr);
                outR += dl[1].read ((baseMs + depthMs * mR) * 0.001f * sr);
            }
            const float norm = 1.0f / float (voices);
            fbL = std::tanh (outL * norm); fbR = std::tanh (outR * norm);
            l = outL * norm; r = outR * norm;
        }
    private:
        DelayLine dl[2]; Phasor osc;
        float rate = 1, baseMs = 5, depthMs = 2, fb = 0, spread = 0, fbL = 0, fbR = 0; int voices = 2;
    };

    class Phaser : public Module
    {
    public:
        void reset() override { for (auto& c : state) c.fill (0.0f); fbL = fbR = 0.0f; }
        void setParams (const float* p, double) override
        {
            rate = expMap (p[0], 0.02f, 1000.0f);
            depth = std::clamp (p[1], 0.0f, 1.0f);
            centre = expMap (p[2], 60.0f, 8000.0f);
            fb = bipolar (p[3]) * 0.9f;
            static constexpr int stageTable[7] = { 2, 4, 8, 12, 16, 24, 32 };
            stages = stageTable[stepMap (p[4], 7)];
            spread = std::clamp (p[5], 0.0f, 1.0f) * 0.5f;
        }
        void process (float& l, float& r) noexcept override
        {
            const float ph = osc.next (rate, sr);
            l = chain (0, l + fbL * fb, ph); fbL = l;
            r = chain (1, r + fbR * fb, ph + spread); fbR = r;
            fbL = std::tanh (fbL); fbR = std::tanh (fbR);
        }
    private:
        inline float chain (int ch, float x, float ph) noexcept
        {
            // Sweep in octaves around the centre: up to +/-3 octaves at full depth.
            const float f = std::clamp (centre * std::exp2 (3.0f * depth * std::sin (kTwoPi * ph)), 20.0f, sr * 0.45f);
            const float t = std::tan (kPi * f / sr);
            const float a = (t - 1.0f) / (t + 1.0f);
            float y = x;
            for (int s = 0; s < stages; ++s)
            {
                const float out = a * y + state[size_t (ch)][size_t (s)];
                state[size_t (ch)][size_t (s)] = y - a * out;
                y = out;
            }
            return 0.5f * (x + y);   // mixing with the input makes the notches
        }
        std::array<std::array<float, 32>, 2> state {};
        Phasor osc;
        float rate = 0.5f, depth = 0.5f, centre = 800, fb = 0, spread = 0, fbL = 0, fbR = 0; int stages = 8;
    };

    // Hilbert-transform frequency shifter (two 4th-order all-pass chains, 90-degree pair).
    class Shifter : public Module
    {
    public:
        void prepare (float s, double bpm) override { Module::prepare (s, bpm); fbDelay[0].prepare (int (s * 0.6f)); fbDelay[1].prepare (int (s * 0.6f)); }
        void reset() override { for (auto& h : hil) h = {}; for (auto& d : fbDelay) d.reset(); tone[0].z = tone[1].z = 0; }
        void setParams (const float* p, double) override
        {
            const float b = bipolar (p[0]);
            shiftHz = std::copysign (2000.0f * b * b * std::fabs (b), b);   // fine near zero, wide at the ends
            fb = std::clamp (p[1], 0.0f, 1.0f) * 0.9f;
            delayMs = expMap (p[2], 1.0f, 500.0f);
            stereo = std::clamp (p[3], 0.0f, 1.0f);
            const float toneHz = expMap (p[4], 500.0f, 18000.0f);
            tone[0].set (toneHz, sr); tone[1].set (toneHz, sr);
        }
        void process (float& l, float& r) noexcept override
        {
            const float d = delayMs * 0.001f * sr;
            const float inL = l + tone[0].lp (fbDelay[0].read (d)) * fb;
            const float inR = r + tone[1].lp (fbDelay[1].read (d)) * fb;
            const float phL = oscL.next (shiftHz, sr);
            const float phR = oscR.next (shiftHz * (1.0f - 2.0f * stereo), sr);
            l = shift (0, inL, phL); r = shift (1, inR, phR);
            fbDelay[0].push (std::tanh (l)); fbDelay[1].push (std::tanh (r));
        }
    private:
        struct Hilbert
        {
            // 90-degree all-pass pair after Olli Niemitalo: each stage is
            // y[n] = c^2 * (x[n] + y[n-2]) - x[n-2]. Valid ~20 Hz..20 kHz at 44.1-96 kHz.
            static constexpr float ca[4] = { 0.6923878f, 0.9360654322959f, 0.9882295226860f, 0.9987488452737f };
            static constexpr float cb[4] = { 0.4021921162426f, 0.8561710882420f, 0.9722909545651f, 0.9952884791278f };
            float ax1[4] {}, ax2[4] {}, ay1[4] {}, ay2[4] {};
            float bx1[4] {}, bx2[4] {}, by1[4] {}, by2[4] {};
            float delayed = 0.0f;
            inline void process (float x, float& re, float& im) noexcept
            {
                float a = x, b = x;
                for (int i = 0; i < 4; ++i)
                {
                    const float ya = ca[i] * ca[i] * (a + ay2[i]) - ax2[i];
                    ax2[i] = ax1[i]; ax1[i] = a; ay2[i] = ay1[i]; ay1[i] = ya; a = ya;
                    const float yb = cb[i] * cb[i] * (b + by2[i]) - bx2[i];
                    bx2[i] = bx1[i]; bx1[i] = b; by2[i] = by1[i]; by1[i] = yb; b = yb;
                }
                re = delayed; delayed = a;   // one-sample delay on path A aligns the pair
                im = b;
            }
        };
        inline float shift (int ch, float x, float ph) noexcept
        {
            float re, im; hil[size_t (ch)].process (x, re, im);
            return re * std::cos (kTwoPi * ph) + im * std::sin (kTwoPi * ph);   // positive shift moves up
        }
        std::array<Hilbert, 2> hil {};
        DelayLine fbDelay[2]; OnePole tone[2]; Phasor oscL, oscR;
        float shiftHz = 0, fb = 0, delayMs = 100, stereo = 0;
    };

    class Filter : public Module
    {
    public:
        void prepare (float s, double bpm) override { Module::prepare (s, bpm); comb[0].prepare (int (s / 20.0f)); comb[1].prepare (int (s / 20.0f)); }
        void reset() override { for (auto& f : svf) f.reset(); for (auto& f : vowel) f.reset(); comb[0].reset(); comb[1].reset(); }
        void setParams (const float* p, double) override
        {
            type = stepMap (p[0], 5);
            for (int k = 0; k < 5; ++k) target[size_t (k)] = k == type ? 1.0f : 0.0f;
            cutoff = expMap (p[1], 20.0f, 20000.0f);
            res = std::clamp (p[2], 0.0f, 1.0f);
            drive = std::clamp (p[3], 0.0f, 1.0f);
            for (auto& f : svf) f.set (cutoff, res, sr);
            combDelay = sr / std::clamp (cutoff, 20.0f, 4000.0f);
            combFb = 0.5f + 0.48f * res;
            // Vowel: blend formant pairs A-E-I-O-U along the cutoff control.
            static constexpr float f1[5] = { 800, 400, 300, 450, 325 }, f2[5] = { 1150, 2000, 2300, 800, 700 };
            const float pos = std::clamp (p[1], 0.0f, 1.0f) * 4.0f;
            const int i0 = std::min (3, int (pos)); const float u = pos - float (i0);
            const float F1 = f1[i0] + (f1[i0 + 1] - f1[i0]) * u, F2 = f2[i0] + (f2[i0 + 1] - f2[i0]) * u;
            for (int c = 0; c < 2; ++c) { vowel[size_t (c)].set (F1, 0.85f, sr); vowel[size_t (c + 2)].set (F2, 0.85f, sr); }
        }
        void process (float& l, float& r) noexcept override
        {
            for (int k = 0; k < 5; ++k) w[size_t (k)] += std::clamp (target[size_t (k)] - w[size_t (k)], -0.0015f, 0.0015f);   // ~15 ms type crossfade
            l = one (0, l); r = one (1, r);
        }
    private:
        inline float one (int c, float x) noexcept
        {
            if (drive > 0.001f) { const float k = 1.0f + drive * 10.0f; x = std::tanh (x * k) / std::tanh (k); }
            float lp, bp, hp; svf[size_t (c)].tick (x, lp, bp, hp);
            float y = w[0] * lp + w[1] * bp + w[2] * hp;
            if (w[3] > 0.0001f)
            {
                const float cmb = x + comb[c].read (combDelay) * combFb;
                comb[c].push (std::tanh (cmb));
                y += w[3] * cmb * (1.0f - combFb * 0.5f);
            }
            if (w[4] > 0.0001f)
            {
                float a, b1, c1, d, e, f;
                vowel[size_t (c)].tick (x, a, b1, c1); vowel[size_t (c + 2)].tick (x, d, e, f);
                y += w[4] * (b1 + 0.7f * e) * 1.4f;
            }
            return y;
        }
        std::array<Svf, 2> svf {}; std::array<Svf, 4> vowel {}; DelayLine comb[2];
        std::array<float, 5> w { 1, 0, 0, 0, 0 }, target { 1, 0, 0, 0, 0 };
        float cutoff = 1000, res = 0.2f, drive = 0, combDelay = 100, combFb = 0.5f; int type = 0;
    };

    class Tremolo : public Module
    {
    public:
        void setParams (const float* p, double) override
        {
            rate = expMap (p[0], 0.05f, 1000.0f); depth = std::clamp (p[1], 0.0f, 1.0f);
            shape = std::clamp (p[2], 0.0f, 1.0f); pan = std::clamp (p[3], 0.0f, 1.0f);
            spread = std::clamp (p[4], 0.0f, 1.0f) * 0.5f;
        }
        void process (float& l, float& r) noexcept override
        {
            const float ph = osc.next (rate, sr);
            const float mL = wave (ph), mR = wave (ph + spread);
            // Tremolo: both sides dip together. Pan: one side dips as the other rises.
            const float gL = 1.0f - depth * mL;
            const float gR = 1.0f - depth * ((1.0f - pan) * mR + pan * (1.0f - mL));
            l *= gL; r *= gR;
        }
    private:
        inline float wave (float ph) const noexcept
        {
            const float s = 0.5f - 0.5f * std::cos (kTwoPi * ph);
            const float sq = std::clamp ((s - 0.5f) * 8.0f + 0.5f, 0.0f, 1.0f);
            return s + (sq - s) * shape;
        }
        Phasor osc; float rate = 4, depth = 0.5f, shape = 0, pan = 0, spread = 0;
    };

    class Width : public Module
    {
    public:
        void prepare (float s, double bpm) override { Module::prepare (s, bpm); haas.prepare (int (s * 0.035f)); }
        void reset() override { haas.reset(); lowM = lowS = 0.0f; }
        void setParams (const float* p, double) override
        {
            haasMs = std::clamp (p[0], 0.0f, 1.0f) * 30.0f;
            width = std::clamp (p[1], 0.0f, 1.0f) * 2.0f;
            monoA = std::exp (-kTwoPi * expMap (p[2], 20.0f, 500.0f) / sr);
        }
        void process (float& l, float& r) noexcept override
        {
            haas.push (r);
            if (haasMs > 0.05f) r = haas.read (haasMs * 0.001f * sr);
            float m = 0.5f * (l + r), s = 0.5f * (l - r);
            lowS = s + monoA * (lowS - s);   // side content below the crossover is removed
            s = (s - lowS) * width;
            l = m + s; r = m - s;
        }
    private:
        DelayLine haas; float haasMs = 0, width = 1, monoA = 0.99f, lowM = 0, lowS = 0;
    };

    class Ensemble : public Module
    {
    public:
        void prepare (float s, double bpm) override { Module::prepare (s, bpm); dl[0].prepare (int (s * 0.05f)); dl[1].prepare (int (s * 0.05f)); }
        void reset() override { dl[0].reset(); dl[1].reset(); }
        void setParams (const float* p, double) override
        {
            rate = expMap (p[0], 0.1f, 10.0f); depth = std::clamp (p[1], 0.0f, 1.0f);
            toneL.set (expMap (p[2], 1500.0f, 16000.0f), sr); toneR.set (expMap (p[2], 1500.0f, 16000.0f), sr);
        }
        void process (float& l, float& r) noexcept override
        {
            // Two LFOs (slow + fast, like string ensembles) at three phases per side.
            const float slow = osc1.next (rate * 0.12f, sr), fast = osc2.next (rate, sr);
            dl[0].push (l); dl[1].push (r);
            float oL = 0, oR = 0;
            for (int v = 0; v < 3; ++v)
            {
                const float off = float (v) / 3.0f;
                const float m = 0.7f * std::sin (kTwoPi * (slow + off)) + 0.3f * std::sin (kTwoPi * (fast + off));
                oL += dl[0].read ((12.0f + 5.0f * depth * m) * 0.001f * sr);
                oR += dl[1].read ((12.0f - 5.0f * depth * m) * 0.001f * sr);
            }
            l = toneL.lp (oL / 3.0f); r = toneR.lp (oR / 3.0f);
        }
    private:
        DelayLine dl[2]; Phasor osc1, osc2; OnePole toneL, toneR; float rate = 0.6f, depth = 0.6f;
    };

    // Bucket-brigade delay model. Delay = stages / (2 x clock), so the clock also
    // sets the bandwidth: long delays get darker. Chips are stacked as slightly
    // detuned taps. The feedback path holds a per-echo pitch shifter, a soft
    // clipper and a loop-gain guard.
    struct EchoPitch { int scale = 0; int length = 4; std::array<int, 8> steps {}; };

    class BbdDelay : public Module
    {
    public:
        void prepare (float s, double bpm) override
        {
            Module::prepare (s, bpm);
            for (auto& d : line) d.prepare (int (s * 2.2f));
            for (auto& d : shiftBuf) d.prepare (int (s * 0.1f));
            reset();
        }
        void reset() override
        {
            for (auto& d : line) d.reset();
            for (auto& d : shiftBuf) d.reset();
            for (auto& f : aa) f.reset();
            loopRms = 0.0f; sinceEcho = 0; echoIndex = 0; shiftPhase = 0.0; currentShift = 1.0f; smoothedDelay = -1.0f;
        }
        void setPitch (const EchoPitch* p) noexcept { pitch = p; }
        void setParams (const float* p, double bpm) override
        {
            const int div = stepMap (p[0], vc::kNumDivisions);
            const float offset = bipolar (p[1]) * 0.5f;
            targetDelay = float (vc::kDivisionBeats[div] * 60.0 / std::max (bpm, 20.0)) * (1.0f + offset) * sr;
            targetDelay = std::clamp (targetDelay, 1.0f, float (line[0].capacity() - 8));
            feedback = std::clamp (p[2], 0.0f, 1.0f) * 1.1f;
            chips = 1 + stepMap (p[3], 4);
            clockTone = std::clamp (p[4], 0.0f, 1.0f);
            pitchOn = p[5] >= 0.5f;
            // Clock-derived bandwidth: 4096 stages per chip, bandwidth ~ 0.45 x clock / 2.
            const float delaySec = std::max (targetDelay / sr, 0.001f);
            const float bw = std::clamp (0.45f * (4096.0f * float (chips)) / (2.0f * delaySec) * 0.5f, 600.0f, sr * 0.45f);
            const float cutoff = bw + (sr * 0.45f - bw) * (1.0f - clockTone);
            for (auto& f : aa) f.set (cutoff, 0.15f, sr);
            noise = clockTone * (1.0f - cutoff / (sr * 0.45f)) * 0.002f;
        }
        void process (float& l, float& r) noexcept override
        {
            if (smoothedDelay < 0.0f) smoothedDelay = targetDelay;
            smoothedDelay += (targetDelay - smoothedDelay) * 0.0006f;   // tape/BBD-style glide

            // Echo counter: each full delay period is one echo.
            if (++sinceEcho >= int (smoothedDelay)) { sinceEcho = 0; ++echoIndex; updateShift(); }

            float wet[2];
            for (int c = 0; c < 2; ++c)
            {
                float y = 0.0f;
                for (int k = 0; k < chips; ++k)   // stacked chips: slightly detuned taps
                    y += line[c].read (smoothedDelay * (1.0f + 0.0035f * float (k) * (c == 0 ? 1.0f : -1.0f)));
                y /= float (chips);
                float lp, bp, hp; aa[size_t (c)].tick (y, lp, bp, hp);
                wet[c] = lp + (rng.uniform() - 0.5f) * noise;
            }

            // Loop-gain guard: track the loop level and pull feedback back before it overloads.
            const float level = 0.5f * (wet[0] * wet[0] + wet[1] * wet[1]);
            loopRms += (level - loopRms) * 0.0005f;
            const float rms = std::sqrt (loopRms);
            const float guard = rms > 0.5f ? 0.5f / rms : 1.0f;
            const float fb = feedback * guard;

            float back[2] = { wet[0], wet[1] };
            if (pitchOn && std::fabs (currentShift - 1.0f) > 1e-4f) pitchShift (back);
            const float in[2] = { l, r };
            for (int c = 0; c < 2; ++c) line[c].push (in[c] + std::tanh (back[c] * fb));
            l = wet[0]; r = wet[1];
        }
        int echoCount() const noexcept { return echoIndex; }
        float loopLevel() const noexcept { return std::sqrt (loopRms); }

    private:
        void updateShift() noexcept
        {
            if (! pitch || ! pitchOn) { currentShift = 1.0f; return; }
            const int len = std::clamp (pitch->length, 1, 8);
            const int cur = pitch->steps[size_t (echoIndex % len)], prev = pitch->steps[size_t ((echoIndex + len - 1) % len)];
            // Shift applied in the loop moves each echo from the previous step to the current one.
            const int semis = vc::scaleStepsToSemitones (pitch->scale, cur) - vc::scaleStepsToSemitones (pitch->scale, prev);
            currentShift = std::exp2 (float (semis) / 12.0f);
        }
        // Two crossfaded read heads (classic delay-line pitch shifter), 40 ms window.
        void pitchShift (float* x) noexcept
        {
            const float window = 0.04f * sr;
            shiftPhase += double ((1.0f - currentShift) / window);
            shiftPhase -= std::floor (shiftPhase);
            for (int c = 0; c < 2; ++c)
            {
                shiftBuf[c].push (x[c]);
                const float p1 = float (shiftPhase), p2 = float (std::fmod (shiftPhase + 0.5, 1.0));
                const float a = shiftBuf[c].read (1.0f + p1 * window), b = shiftBuf[c].read (1.0f + p2 * window);
                const float g1 = std::sin (kPi * p1), g2 = std::sin (kPi * p2);
                x[c] = a * g1 + b * g2;
            }
        }

        DelayLine line[2], shiftBuf[2];
        std::array<Svf, 2> aa {};
        vc::Rng rng;
        const EchoPitch* pitch = nullptr;
        float targetDelay = 24000.0f, smoothedDelay = -1.0f, feedback = 0.4f, clockTone = 0.5f, noise = 0, loopRms = 0, currentShift = 1.0f;
        double shiftPhase = 0.0;
        int chips = 1, sinceEcho = 0, echoIndex = 0;
        bool pitchOn = false;
    };
}
