// DSP blocks for the Vector Core test plugin: gain, state-variable filter, delay.
// Plain C++17, shared by the JUCE plugin and the offline render tool.
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <vector>

namespace vcdsp
{
    // Live metering for GUIs: written by the audio thread, read and reset by the GUI.
    struct Meters
    {
        std::atomic<float> inPeak { 0.0f }, outPeak { 0.0f };
        std::atomic<bool> inputClipped { false }, limiting { false };
    };

    // Ramps linearly from the previous control value to the new one across a control block.
    struct Ramp
    {
        float current = 0.0f, step = 0.0f;
        void reset (float v) noexcept { current = v; step = 0.0f; }
        void setTarget (float target, int samples) noexcept { step = samples > 0 ? (target - current) / float (samples) : 0.0f; if (samples <= 0) current = target; }
        float next() noexcept { current += step; return current; }
    };

    // Topology-preserving-transform SVF (Zavalishin / Simper). Stable under fast modulation.
    class Svf
    {
    public:
        enum Type { LowPass = 0, BandPass, HighPass };

        void prepare (double sr) noexcept { sampleRate = sr; reset(); }
        void reset() noexcept { ic1[0] = ic1[1] = ic2[0] = ic2[1] = 0.0f; }

        // Returns all three outputs for one sample of one channel.
        inline void process (int ch, float x, float cutoffHz, float resonance, float& lp, float& bp, float& hp) noexcept
        {
            cutoffHz = std::clamp (cutoffHz, 10.0f, float (sampleRate) * 0.49f);
            const float g = std::tan (3.14159265f * cutoffHz / float (sampleRate));
            const float k = 2.0f - 1.9f * std::clamp (resonance, 0.0f, 1.0f);    // k = 1/Q, Q up to 10
            const float a1 = 1.0f / (1.0f + g * (g + k));
            const float a2 = g * a1, a3 = g * a2;
            const float v3 = x - ic2[ch];
            const float v1 = a1 * ic1[ch] + a2 * v3;
            const float v2 = ic2[ch] + a2 * ic1[ch] + a3 * v3;
            ic1[ch] = 2.0f * v1 - ic1[ch];
            ic2[ch] = 2.0f * v2 - ic2[ch];
            lp = v2; bp = k * v1; hp = x - k * v1 - v2;   // band-pass normalised to unity peak gain
        }

    private:
        double sampleRate = 48000.0;
        float ic1[2] {}, ic2[2] {};
    };

    // Output safety: a stereo-linked peak limiter with a soft knee, so extreme
    // morph and modulation settings can never send overs to the host.
    class SafetyLimiter
    {
    public:
        void prepare (double sr) noexcept { release = std::exp (-1.0f / float (sr * 0.12)); env = 0.0f; }
        inline void process (float& l, float& r, float ceiling) noexcept
        {
            const float peak = std::fmax (std::fabs (l), std::fabs (r));
            env = peak > env ? peak : peak + release * (env - peak);   // instant attack, 120 ms release
            if (env > ceiling) { const float g = ceiling / env; l *= g; r *= g; }
            // Catch anything the envelope let through within the sample.
            l = softClip (l, ceiling); r = softClip (r, ceiling);
        }
        float gainReduction() const noexcept { return env; }
    private:
        static inline float softClip (float x, float c) noexcept { const float a = std::fabs (x); return a <= c ? x : std::copysign (c, x); }
        float release = 0.999f, env = 0.0f;
    };

    // Stereo delay with smoothed (tape-style) time changes and a soft-clipped,
    // damped feedback path so high feedback blooms instead of exploding.
    class Delay
    {
    public:
        void prepare (double sr, double maxSeconds)
        {
            sampleRate = sr;
            size = int (sr * maxSeconds) + 4;
            for (auto& b : buf) b.assign (size_t (size), 0.0f);
            reset();
        }
        void reset() noexcept { for (auto& b : buf) std::fill (b.begin(), b.end(), 0.0f); write = 0; damp[0] = damp[1] = 0.0f; timeSmoothed = -1.0f; }

        inline void process (float& l, float& r, float timeMs, float feedback, float mix) noexcept
        {
            float target = std::clamp (timeMs, 1.0f, float ((size - 4) * 1000.0 / sampleRate));
            if (timeSmoothed < 0.0f) timeSmoothed = target;
            timeSmoothed += (target - timeSmoothed) * 0.0005f;   // ~40 ms glide at 48 kHz
            const float d = timeSmoothed * 0.001f * float (sampleRate);
            float in[2] = { l, r }, out[2];
            for (int c = 0; c < 2; ++c)
            {
                out[c] = readFrac (c, d);
                damp[c] += 0.35f * (out[c] - damp[c]);           // gentle high cut in the loop
                const float fb = std::tanh (damp[c] * std::clamp (feedback, 0.0f, 0.98f) * 1.2f) / 1.2f;
                buf[c][size_t (write)] = in[c] + fb;
            }
            write = (write + 1) % size;
            l = l + (out[0] - l) * mix;
            r = r + (out[1] - r) * mix;
        }

    private:
        inline float readFrac (int c, float delaySamples) const noexcept
        {
            float pos = float (write) - delaySamples;
            while (pos < 0.0f) pos += float (size);
            const int i0 = int (pos) % size, i1 = (i0 + 1) % size;
            const float f = pos - std::floor (pos);
            return buf[c][size_t (i0)] + (buf[c][size_t (i1)] - buf[c][size_t (i0)]) * f;
        }

        std::vector<float> buf[2];
        double sampleRate = 48000.0;
        int size = 1, write = 0;
        float damp[2] {}, timeSmoothed = -1.0f;
    };
}
