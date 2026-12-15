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
    // Minimum-phase IIR oversampling (Zero and Lookahead modes): group delay at
    // low frequencies, up + down, in base-rate samples (measured).
    constexpr double kOversamplerDelay[5] = { 0.0, 2.50, 2.73, 2.71, 2.68 };

    // Linear-phase mode: a cascade of halfband FIR stages (2x each). The first
    // stage is steep (passband to 0.45 fs, ~100 dB stopband); later stages only
    // need to clear images far above the audio band, so they are short. Tap
    // counts are chosen so the round trip through two oversampled stages (cells,
    // then clipper) is a whole number of samples.
    constexpr int kHalfbandTaps[4] = { 131, 27, 21, 17 };
    constexpr int kMaxHalfbandTaps = 131;
    // Up + down delay of the cascade for 1x, 2x, 4x, 8x, 16x: sum of (N_s - 1) / 2^s.
    constexpr double kLinearDelay[5] = { 0.0, 65.0, 71.5, 74.0, 75.0 };

    inline double shaperDelay (int factorIndex, int factor, bool linear = false) noexcept
    {
        return (linear ? kLinearDelay[factorIndex] : kOversamplerDelay[factorIndex]) + 0.5 / double (factor);
    }

    struct HalfbandTables
    {
        std::array<std::array<double, kMaxHalfbandTaps>, 4> h {};
        HalfbandTables()
        {
            auto i0 = [] (double x) { double sum = 1.0, term = 1.0; for (int k = 1; k < 50; ++k) { term *= (x / (2.0 * k)) * (x / (2.0 * k)); sum += term; } return sum; };
            const double beta = 0.1102 * (100.0 - 8.7);   // Kaiser, ~100 dB
            for (int s = 0; s < 4; ++s)
            {
                const int n = kHalfbandTaps[s];
                const double c = 0.5 * double (n - 1);
                double sum = 0.0;
                for (int k = 0; k < n; ++k)
                {
                    const double t = double (k) - c;
                    const double sinc = std::fabs (t) < 1e-12 ? 0.5 : std::sin (0.5 * 3.141592653589793 * t) / (3.141592653589793 * t);
                    const double r = t / c;
                    const double w = i0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / i0 (beta);
                    h[size_t (s)][size_t (k)] = sinc * w;
                    sum += sinc * w;
                }
                for (int k = 0; k < n; ++k) h[size_t (s)][size_t (k)] /= sum;   // unity gain at DC
            }
        }
        static const HalfbandTables& get() { static const HalfbandTables t; return t; }
    };

    // One 2x halfband stage: polyphase interpolation up, FIR + decimation down.
    class HalfbandStage
    {
    public:
        void setup (int stage) noexcept { h = HalfbandTables::get().h[size_t (stage)].data(); n = kHalfbandTaps[stage]; m = (n + 1) / 2; reset(); }
        void reset() noexcept { upHist.fill (0.0); dnHist.fill (0.0); upPos = dnPos = 0; }

        inline void up (double x, double& y0, double& y1) noexcept
        {
            upPos = (upPos == 0 ? m : upPos) - 1;
            upHist[size_t (upPos)] = upHist[size_t (upPos + m)] = x;   // doubled buffer: contiguous reads
            const double* xp = upHist.data() + upPos;                 // xp[j] = x[n - j]
            double a = 0.0, b = 0.0;
            for (int j = 0; j < m; ++j)
            {
                a += h[2 * j] * xp[j];
                if (2 * j + 1 < n) b += h[2 * j + 1] * xp[j];
            }
            y0 = 2.0 * a; y1 = 2.0 * b;
        }
        inline double down (double a, double b) noexcept
        {
            // The output belongs to the pair's first sample (a), so the stage
            // delays by exactly (N - 1) / 2 high-rate samples each way.
            push (a);
            const double* xp = dnHist.data() + dnPos;                 // xp[k] = a, then older
            double y = 0.0;
            for (int k = 0; k < n; ++k) y += h[k] * xp[k];
            push (b);
            return y;
        }
    private:
        inline void push (double v) noexcept { dnPos = (dnPos == 0 ? n : dnPos) - 1; dnHist[size_t (dnPos)] = dnHist[size_t (dnPos + n)] = v; }
        const double* h = nullptr;
        int n = 1, m = 1, upPos = 0, dnPos = 0;
        std::array<double, 2 * ((kMaxHalfbandTaps + 1) / 2)> upHist {};
        std::array<double, 2 * kMaxHalfbandTaps> dnHist {};
    };

    class Oversampler
    {
    public:
        static constexpr int kMaxFactor = 16;
        Oversampler() { (void) HalfbandTables::get(); for (int s = 0; s < 4; ++s) stages[size_t (s)].setup (s); }   // tables built off the audio thread

        void setup (int factor, double baseRate, bool linearPhase = false) noexcept
        {
            factor = factor < 1 ? 1 : (factor > kMaxFactor ? kMaxFactor : factor);
            if (factor == n && std::fabs (baseRate - fs) < 1e-6 && linearPhase == linear) return;
            n = factor; fs = baseRate; linear = linearPhase;
            levels = n >= 16 ? 4 : (n >= 8 ? 3 : (n >= 4 ? 2 : (n >= 2 ? 1 : 0)));
            static constexpr double q[4] = { 0.50979558, 0.60134489, 0.89997622, 2.56291545 };
            for (int i = 0; i < 4; ++i)
            {
                up[i].lowpass (0.45 * fs, fs * n, q[i]);
                down[i] = up[i];
            }
            reset();
        }
        void reset() noexcept { for (auto& b : up) b.reset(); for (auto& b : down) b.reset(); for (auto& s : stages) s.reset(); }
        int factor() const noexcept { return n; }
        bool linearPhase() const noexcept { return linear; }

        // Upsamples x into out[0..n-1].
        inline void upsample (double x, double* out) noexcept
        {
            if (n == 1) { out[0] = x; return; }
            if (linear)
            {
                out[0] = x;
                int count = 1;
                for (int s = 0; s < levels; ++s)
                {
                    // Oldest first: each stage keeps its own history.
                    for (int k = 0; k < count; ++k) stages[size_t (s)].up (out[k], tmp[2 * k], tmp[2 * k + 1]);
                    count *= 2;
                    for (int k = 0; k < count; ++k) out[k] = tmp[k];
                }
                return;
            }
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
            if (linear)
            {
                int count = n;
                for (int k = 0; k < count; ++k) tmp[k] = in[k];
                for (int s = levels - 1; s >= 0; --s)
                {
                    count /= 2;
                    for (int k = 0; k < count; ++k) tmp[k] = stages[size_t (s)].down (tmp[2 * k], tmp[2 * k + 1]);
                }
                return tmp[0];
            }
            double v = 0.0;
            for (int k = 0; k < n; ++k) { v = in[k]; for (auto& b : down) v = b.tick (v); }
            return v;
        }
    private:
        int n = 0, levels = 0; double fs = 0.0; bool linear = false;
        Biquad up[4], down[4];
        std::array<HalfbandStage, 4> stages {};
        double tmp[kMaxFactor] {};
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
        void setFactor (int f, bool linear = false) noexcept { for (auto& o : os) o.setup (f, base, linear); }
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
    // 8x band-limited interpolation for true-peak detection (12-tap Kaiser-windowed
    // sinc per phase, phases 1/8 .. 7/8). Used when lookahead is on.
    struct TruePeakTables
    {
        static constexpr int kTaps = 12, kPhases = 7;
        std::array<std::array<double, kTaps>, kPhases> h {};
        TruePeakTables()
        {
            auto i0 = [] (double x) { double sum = 1.0, term = 1.0; for (int k = 1; k < 40; ++k) { term *= (x / (2.0 * k)) * (x / (2.0 * k)); sum += term; } return sum; };
            const double beta = 6.0, half = 6.5;
            for (int p = 0; p < kPhases; ++p)
            {
                const double t = double (p + 1) / 8.0;
                for (int j = 0; j < kTaps; ++j)
                {
                    const double d = double (j - 5) - t;   // taps at -5 .. +6 around the interval start
                    const double sinc = std::sin (3.141592653589793 * d) / (3.141592653589793 * d);
                    const double r = d / half;
                    h[size_t (p)][size_t (j)] = sinc * i0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / i0 (beta);
                }
            }
        }
        static const TruePeakTables& get() { static const TruePeakTables t; return t; }
    };

    class TruePeakLimiter
    {
    public:
        static constexpr int kMaxLookahead = 256;
        static constexpr int kFirOffset = 6;   // the FIR estimate is for the interval 6 samples back
        TruePeakLimiter() { (void) TruePeakTables::get(); }
        void prepare (double fs, int lookaheadSamples) noexcept
        {
            look = std::clamp (lookaheadSamples, 0, kMaxLookahead - 1);
            release = std::exp (-1.0 / (fs * 0.08));
            reset();
        }
        void reset() noexcept
        {
            for (auto& h : hist) h.fill (0.0);
            for (auto& f : fir) f.fill (0.0);
            for (auto& d : delay) d.fill (0.0);
            need.fill (1.0);
            pos = 0; gain = 1.0;
        }
        int latency() const noexcept { return look; }

        inline void process (double& l, double& r, double ceiling) noexcept
        {
            double peak = std::max (std::fabs (l), std::fabs (r));
            const double in[2] = { l, r };
            if (look >= kFirOffset)
            {
                // Lookahead: accurate 8x estimate. It covers the interval kFirOffset
                // samples back, which the lookahead window still reaches.
                const auto& t = TruePeakTables::get();
                for (int c = 0; c < 2; ++c)
                {
                    auto& f = fir[size_t (c)];
                    for (int j = 0; j < TruePeakTables::kTaps - 1; ++j) f[size_t (j)] = f[size_t (j + 1)];
                    f[TruePeakTables::kTaps - 1] = in[c];
                    for (const auto& ph : t.h)
                    {
                        double y = 0.0;
                        for (int j = 0; j < TruePeakTables::kTaps; ++j) y += ph[size_t (j)] * f[size_t (j)];
                        peak = std::max (peak, std::fabs (y));
                    }
                }
            }
            else
            for (int c = 0; c < 2; ++c)
            {
                // Zero latency: cubic estimate for the newest interval.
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
        std::array<std::array<double, TruePeakTables::kTaps>, 2> fir {};
        std::array<std::array<double, kMaxLookahead>, 2> delay {};
        std::array<double, kMaxLookahead> need {};
        int look = 0, pos = 0;
        double gain = 1.0, release = 0.999;
    };
}
