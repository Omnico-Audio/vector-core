// APEP building blocks: transfer curves with antiderivatives (for first-order
// antiderivative anti-aliasing, ADAA), an oversampler, DC blocker, mastering
// clipper and a true-peak limiter.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace apep
{
    constexpr float kPi = 3.14159265358979f;

    // ---- Transfer curves ------------------------------------------------------
    enum class Curve : int { Tube = 0, Tape, Diode, HardClip, SineFold, TriangleFold, Chebyshev, Rectifier, Bitcrush, Count };
    constexpr int kNumCurves = int (Curve::Count);
    constexpr const char* kCurveNames[kNumCurves] = {
        "Tube", "Tape", "Diode", "Hard clip", "Sine fold", "Triangle fold", "Chebyshev", "Rectifier", "Bitcrush"
    };

    inline double logCosh (double x) noexcept
    {
        const double a = std::fabs (x);
        return a + std::log1p (std::exp (-2.0 * a)) - 0.6931471805599453;
    }

    // f(x): the curve. All are bounded and pass through 0 with slope ~1.
    inline double curveF (int c, double x) noexcept
    {
        constexpr double tubeBias = 0.3;
        switch (c)
        {
            case int (Curve::Tube):      return (std::tanh (x + tubeBias) - std::tanh (tubeBias)) / (1.0 + std::tanh (tubeBias));
            case int (Curve::Tape):      return x / (1.0 + std::fabs (x));
            case int (Curve::Diode):     return x >= 0.0 ? 1.0 - std::exp (-x) : 0.5 * (std::exp (2.0 * x) - 1.0);
            case int (Curve::HardClip):  return std::clamp (x, -1.0, 1.0);
            case int (Curve::SineFold):  return std::sin (x);
            case int (Curve::TriangleFold):
            {
                const double t = x + 1.0, m = t - 4.0 * std::floor (t / 4.0);
                return m < 2.0 ? m - 1.0 : 3.0 - m;
            }
            case int (Curve::Chebyshev):
            {
                const double u = std::clamp (x, -1.0, 1.0);
                return (0.25 * u + 0.6 * u * u + u * u * u) / 1.85;   // odd + even harmonics
            }
            case int (Curve::Rectifier): return x > 0.0 ? std::tanh (x) : 0.2 * std::tanh (x);
            case int (Curve::Bitcrush):
            {
                const double y = std::tanh (x);
                return std::round (y * 6.0) / 6.0;   // 13 levels
            }
            default: return x;
        }
    }

    // F(x): antiderivative of f (any constant offset is fine; ADAA uses differences).
    // Returns false for curves with no usable antiderivative (Bitcrush).
    inline bool curveAD (int c, double x, double& out) noexcept
    {
        constexpr double tubeBias = 0.3;
        switch (c)
        {
            case int (Curve::Tube):      out = (logCosh (x + tubeBias) - x * std::tanh (tubeBias)) / (1.0 + std::tanh (tubeBias)); return true;
            case int (Curve::Tape):      { const double a = std::fabs (x); out = a - std::log1p (a); return true; }
            case int (Curve::Diode):     out = x >= 0.0 ? x + std::exp (-x) - 1.0 : 0.5 * (0.5 * std::exp (2.0 * x) - x) - 0.25; return true;
            case int (Curve::HardClip):  { const double a = std::fabs (x); out = a <= 1.0 ? 0.5 * x * x : a - 0.5; return true; }
            case int (Curve::SineFold):  out = 1.0 - std::cos (x); return true;
            case int (Curve::TriangleFold):
            {
                const double t = x + 1.0, m = t - 4.0 * std::floor (t / 4.0);
                out = m < 2.0 ? 0.5 * m * m - m : 3.0 * (m - 2.0) - 0.5 * (m * m - 4.0);
                return true;
            }
            case int (Curve::Chebyshev):
            {
                auto inside = [] (double u) { return (0.125 * u * u + 0.2 * u * u * u + 0.25 * u * u * u * u) / 1.85; };
                if (x > 1.0)  { out = inside (1.0)  + curveF (int (Curve::Chebyshev), 1.0)  * (x - 1.0); return true; }
                if (x < -1.0) { out = inside (-1.0) + curveF (int (Curve::Chebyshev), -1.0) * (x + 1.0); return true; }
                out = inside (x); return true;
            }
            case int (Curve::Rectifier): out = x > 0.0 ? logCosh (x) : 0.2 * logCosh (x); return true;
            default: return false;
        }
    }

    // Morph position 0..1 walks A -> B -> C -> D; returns per-curve weights.
    inline void morphWeights (float pos, float w[4]) noexcept
    {
        pos = std::clamp (pos, 0.0f, 1.0f) * 3.0f;
        const int i = std::min (2, int (pos));
        const float f = pos - float (i);
        w[0] = w[1] = w[2] = w[3] = 0.0f;
        w[i] = 1.0f - f; w[i + 1] = f;
    }

    // First-order ADAA over a weighted blend of curves. One instance per signal path.
    struct AdaaShaper
    {
        double x1 = 0.0, F1[4] {};
        void reset() noexcept { x1 = 0.0; for (auto& f : F1) f = 0.0; primed = false; }

        inline double process (double x, const int curves[4], const float w[4]) noexcept
        {
            double F[4] {};
            bool has[4] {};
            for (int k = 0; k < 4; ++k) if (w[k] > 0.0f) has[k] = curveAD (curves[k], x, F[k]);
            const double dx = x - x1;
            double y = 0.0;
            for (int k = 0; k < 4; ++k)
            {
                if (w[k] <= 0.0f) continue;
                double yk;
                if (has[k] && primed && std::fabs (dx) > 1.0e-6)
                    yk = (F[k] - F1[k]) / dx;
                else
                    yk = curveF (curves[k], has[k] ? 0.5 * (x + x1) : x);   // ill-conditioned or no antiderivative
                y += double (w[k]) * yk;
            }
            for (int k = 0; k < 4; ++k) F1[k] = has[k] ? F[k] : 0.0;
            x1 = x; primed = true;
            return y;
        }
        bool primed = false;
    };

    // ---- Oversampler: 8th-order Butterworth around zero-stuffing / decimation ----
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        inline double tick (double x) noexcept { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
        void reset() noexcept { z1 = z2 = 0.0; }
        void lowpass (double fc, double fs, double q) noexcept
        {
            const double w = 2.0 * 3.141592653589793 * fc / fs, c = std::cos (w), s = std::sin (w), alpha = s / (2.0 * q);
            const double a0 = 1.0 + alpha;
            b0 = (1.0 - c) / 2.0 / a0; b1 = (1.0 - c) / a0; b2 = b0;
            a1 = -2.0 * c / a0; a2 = (1.0 - alpha) / a0;
        }
    };

    // Low-frequency group delay of the oversampler (up + down), in base-rate samples,
    // for factors 1, 2, 4, 8, 16 (measured; independent of sample rate). ADAA adds
    // half an oversampled sample on top.
    constexpr double kOversamplerDelay[5] = { 0.0, 2.50, 2.73, 2.71, 2.68 };
    inline double shaperDelay (int factorIndex, int factor) noexcept { return kOversamplerDelay[factorIndex] + 0.5 / double (factor); }

    class Oversampler
    {
    public:
        static constexpr int kMaxFactor = 16;
        void setup (int factor, double baseRate) noexcept
        {
            factor = factor < 1 ? 1 : (factor > kMaxFactor ? kMaxFactor : factor);
            if (factor == n && std::fabs (baseRate - fs) < 1e-6) return;
            n = factor; fs = baseRate;
            static constexpr double q[4] = { 0.50979558, 0.60134489, 0.89997622, 2.56291545 };
            for (int i = 0; i < 4; ++i)
            {
                up[i].lowpass (0.45 * fs, fs * n, q[i]);
                down[i] = up[i];
            }
            reset();
        }
        void reset() noexcept { for (auto& b : up) b.reset(); for (auto& b : down) b.reset(); }
        int factor() const noexcept { return n; }

        // Upsamples x into out[0..n-1].
        inline void upsample (double x, double* out) noexcept
        {
            if (n == 1) { out[0] = x; return; }
            for (int k = 0; k < n; ++k)
            {
                double v = k == 0 ? x * n : 0.0;
                for (auto& b : up) v = b.tick (v);
                out[k] = v;
            }
        }
        // Filters in[0..n-1] and returns one base-rate sample.
        inline double downsample (const double* in) noexcept
        {
            if (n == 1) return in[0];
            double v = 0.0;
            for (int k = 0; k < n; ++k) { v = in[k]; for (auto& b : down) v = b.tick (v); }
            return v;
        }
    private:
        int n = 0; double fs = 0.0;
        Biquad up[4], down[4];
    };

    struct DcBlocker
    {
        double x1 = 0, y1 = 0, r = 0.995;
        void setup (double fs) noexcept { r = std::exp (-2.0 * 3.141592653589793 * 10.0 / fs); }   // ~10 Hz
        inline double tick (double x) noexcept { const double y = x - x1 + r * y1; x1 = x; y1 = y; return y; }
        void reset() noexcept { x1 = y1 = 0.0; }
    };

    // ---- Mastering clipper -----------------------------------------------------
    // Shape morphs from a hard ceiling (knee 0) to a smooth tanh knee (knee 1),
    // scaled so it never exceeds the ceiling. ADAA, inside the oversampler.
    struct ClipperCurve
    {
        static inline double f (double x, double k) noexcept { return (1.0 - k) * std::clamp (x, -1.0, 1.0) + k * std::tanh (x); }
        static inline double F (double x, double k) noexcept
        {
            const double a = std::fabs (x);
            const double hard = a <= 1.0 ? 0.5 * x * x : a - 0.5;
            return (1.0 - k) * hard + k * logCosh (x);
        }
    };

    class Clipper
    {
    public:
        void prepare (double fs) noexcept { base = fs; for (auto& o : os) o.setup (2, fs); reset(); }
        void reset() noexcept { for (auto& o : os) o.reset(); x1[0] = x1[1] = 0.0; }
        void setFactor (int f) noexcept { for (auto& o : os) o.setup (f, base); }
        // ceiling: linear. Returns the clipped sample.
        inline double process (int ch, double x, double knee, double ceiling) noexcept
        {
            double buf[Oversampler::kMaxFactor];
            os[ch].upsample (x / ceiling, buf);
            for (int k = 0; k < os[ch].factor(); ++k)
            {
                const double v = buf[k], dx = v - x1[ch];
                buf[k] = std::fabs (dx) > 1.0e-6 ? (ClipperCurve::F (v, knee) - ClipperCurve::F (x1[ch], knee)) / dx
                                                  : ClipperCurve::f (0.5 * (v + x1[ch]), knee);
                x1[ch] = v;
            }
            return os[ch].downsample (buf) * ceiling;
        }
    private:
        double base = 48000.0, x1[2] {};
        Oversampler os[2];
    };

    // ---- True-peak limiter -------------------------------------------------------
    // Estimates inter-sample peaks with cubic interpolation at 1/4, 1/2 and 3/4 of
    // each sample interval, then holds gain under the ceiling. With lookahead it
    // reduces gain before the peak arrives (latency = lookahead samples).
    class TruePeakLimiter
    {
    public:
        static constexpr int kMaxLookahead = 256;
        void prepare (double fs, int lookaheadSamples) noexcept
        {
            look = std::clamp (lookaheadSamples, 0, kMaxLookahead - 1);
            release = std::exp (-1.0 / (fs * 0.08));
            reset();
        }
        void reset() noexcept
        {
            for (auto& h : hist) h.fill (0.0);
            for (auto& d : delay) d.fill (0.0);
            need.fill (1.0);
            pos = 0; gain = 1.0;
        }
        int latency() const noexcept { return look; }

        inline void process (double& l, double& r, double ceiling) noexcept
        {
            // Inter-sample estimate for the newest interval, per channel.
            double peak = std::max (std::fabs (l), std::fabs (r));
            const double in[2] = { l, r };
            for (int c = 0; c < 2; ++c)
            {
                auto& h = hist[size_t (c)];
                h[0] = h[1]; h[1] = h[2]; h[2] = h[3]; h[3] = in[c];
                for (double t : { 0.25, 0.5, 0.75 })   // between h[1] and h[2]
                {
                    const double a = -0.5 * h[0] + 1.5 * h[1] - 1.5 * h[2] + 0.5 * h[3];
                    const double b = h[0] - 2.5 * h[1] + 2.0 * h[2] - 0.5 * h[3];
                    const double cc = -0.5 * h[0] + 0.5 * h[2];
                    peak = std::max (peak, std::fabs (((a * t + b) * t + cc) * t + h[1]));
                }
            }
            const double required = peak > ceiling ? ceiling / peak : 1.0;
            need[size_t (pos)] = required;
            double target = 1.0;   // the lowest gain needed anywhere in the lookahead window
            for (int k = 0; k <= look; ++k) target = std::min (target, need[size_t ((pos - k + kMaxLookahead) % kMaxLookahead)]);
            gain = target < gain ? target : target + release * (gain - target);

            delay[0][size_t (pos)] = l; delay[1][size_t (pos)] = r;
            const int rd = (pos - look + kMaxLookahead) % kMaxLookahead;
            l = delay[0][size_t (rd)] * gain;
            r = delay[1][size_t (rd)] * gain;
            pos = (pos + 1) % kMaxLookahead;
        }
    private:
        std::array<std::array<double, 4>, 2> hist {};
        std::array<std::array<double, kMaxLookahead>, 2> delay {};
        std::array<double, kMaxLookahead> need {};
        int look = 0, pos = 0;
        double gain = 1.0, release = 0.999;
    };
}
