// APEP tests: antiderivatives, aliasing, clipper ceiling and true peak,
// latency, feedback guard, grid modes, demo safety.
#include "apep/ApepEngine.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <vector>

static std::atomic<long> gAllocs { 0 };
static std::atomic<bool> gCounting { false };
void* operator new (std::size_t n)
{
    if (gCounting.load()) ++gAllocs;
    if (void* p = std::malloc (n ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }

static int gFailures = 0, gChecks = 0;
#define CHECK(cond) do { ++gChecks; if (! (cond)) { ++gFailures; std::printf ("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)

using namespace apep;
constexpr double kSr = 48000.0;
constexpr double kTau = 6.283185307179586;

static vc::Transport playing (double ppq) { vc::Transport t; t.sampleRate = kSr; t.bpm = 120; t.ppqPosition = ppq; t.isPlaying = true; return t; }

static double tone (const std::vector<float>& x, size_t from, size_t to, double hz)
{
    const double w = kTau * hz / kSr, c = 2.0 * std::cos (w);
    double s1 = 0, s2 = 0;
    for (size_t i = from; i < to; ++i) { const double s0 = x[i] + c * s1 - s2; s2 = s1; s1 = s0; }
    return std::sqrt (std::max (0.0, s1 * s1 + s2 * s2 - c * s1 * s2)) / double (to - from);
}

static std::vector<float> run (ApepEngine& e, const std::vector<float>& in)
{
    std::vector<float> L (in), R (in);
    double ppq = 0;
    for (size_t st = 0; st < in.size(); st += 512)
    {
        const int n = int (std::min<size_t> (512, in.size() - st));
        float* io[2] = { L.data() + st, R.data() + st };
        e.process (io, 2, n, nullptr, 0, playing (ppq)); ppq += n / kSr * 2.0;
    }
    return L;
}

static void setAll (ApepEngine& e, int p, float plain)
{
    auto& v = e.vector();
    for (int n = 0; n < 4; ++n) v.setValue (n, p, v.spec (p).toNormalized (plain));
}

static std::vector<float> sine (double hz, double secs, float amp)
{
    std::vector<float> x (size_t (secs * kSr));
    for (size_t i = 0; i < x.size(); ++i) x[i] = amp * float (std::sin (kTau * hz * double (i) / kSr));
    return x;
}

static void testAntiderivatives()
{
    std::printf ("antiderivatives match their curves\n");
    int bad = 0;
    for (int c = 0; c < kNumCurves; ++c)
    {
        double F0, F1;
        if (! curveAD (c, 0.0, F0)) continue;   // Bitcrush has none
        for (double x = -6.0; x <= 6.0; x += 0.0137)
        {
            const double h = 1e-5;
            curveAD (c, x - h, F0); curveAD (c, x + h, F1);
            const double d = (F1 - F0) / (2.0 * h);
            if (std::fabs (d - curveF (c, x)) > 2e-4) { if (bad < 5) std::printf ("    curve %s at %.3f: F' %.5f f %.5f\n", kCurveNames[c], x, d, curveF (c, x)); ++bad; }
        }
    }
    CHECK (bad == 0);
    for (int c = 0; c < kNumCurves; ++c)
    {
        bool bounded = true;
        for (double x = -40.0; x <= 40.0; x += 0.37) bounded &= std::fabs (curveF (c, x)) <= 1.0001;
        CHECK (bounded);
    }
}

static void testAliasing()
{
    std::printf ("ADAA + oversampling vs naive clipping (alias at 3 kHz from a 5 kHz tone)\n");
    // A hot 5 kHz sine through a hard clip: the 9th harmonic (45 kHz) folds to 3 kHz.
    auto in = sine (5000.0, 0.5, 0.9f);
    std::vector<float> naive (in.size()), good (in.size());
    for (size_t i = 0; i < in.size(); ++i) naive[i] = float (curveF (int (Curve::HardClip), in[i] * 8.0));
    AdaaShaper sh; Oversampler os; os.setup (2, kSr);
    const int curves[4] = { int (Curve::HardClip), 0, 0, 0 }; const float w[4] = { 1, 0, 0, 0 };
    for (size_t i = 0; i < in.size(); ++i)
    {
        double buf[Oversampler::kMaxFactor];
        os.upsample (in[i] * 8.0, buf);
        for (int k = 0; k < os.factor(); ++k) buf[k] = sh.process (buf[k], curves, w);
        good[i] = float (os.downsample (buf));
    }
    const double aliasNaive = tone (naive, 4800, 24000, 3000.0), aliasGood = tone (good, 4800, 24000, 3000.0);
    const double fundGood = tone (good, 4800, 24000, 5000.0);
    std::printf ("    alias: naive %.2e, ADAA+2x %.2e (%.1f dB lower); fundamental %.3f\n",
                 aliasNaive, aliasGood, 20.0 * std::log10 (aliasNaive / std::max (aliasGood, 1e-12)), fundGood);
    CHECK (aliasGood < aliasNaive * 0.1);   // at least 20 dB less aliasing
    CHECK (fundGood > 0.2);
}

static double truePeak (const std::vector<float>& x, size_t from)
{
    // 8x band-limited (windowed-sinc) reconstruction.
    double peak = 0;
    for (size_t i = from + 32; i + 32 < x.size(); ++i)
        for (int k = 0; k < 8; ++k)
        {
            const double t = double (k) / 8.0;
            double s = 0;
            for (int j = -31; j <= 32; ++j)
            {
                const double d = double (j) - t;
                const double sinc = std::fabs (d) < 1e-9 ? 1.0 : std::sin (3.141592653589793 * d) / (3.141592653589793 * d);
                const double win = 0.5 + 0.5 * std::cos (3.141592653589793 * d / 33.0);
                s += x[size_t (int64_t (i) + j)] * sinc * win;
            }
            peak = std::max (peak, std::fabs (s));
        }
    return peak;
}

static void testClipperAndTruePeak()
{
    std::printf ("mastering clipper: ceiling and true peak\n");
    for (int mode = 0; mode < 3; ++mode)
    {
        ApepEngine e;
        const auto& ids = e.paramIds();
        setAll (e, ids.mix, 0.0f);                  // dry into the clipper: isolates the master stage
        setAll (e, ids.clipDrive, 12.0f);
        setAll (e, ids.ceiling, -1.0f);
        setAll (e, ids.latencyMode, float (mode));
        e.prepare (kSr, 512);
        // Worst case for inter-sample peaks: a tone near fs/4 with a phase offset.
        auto in = sine (11025.0 * 0.999, 0.4, 0.9f);
        const auto out = run (e, in);
        float sp = 0; for (size_t i = 2000; i < out.size(); ++i) sp = std::max (sp, std::fabs (out[i]));
        const double tp = truePeak (out, 4000);
        const double ceil = std::pow (10.0, -1.0 / 20.0);
        std::printf ("    %s: sample peak %.2f dBFS, true peak %.2f dBFS (ceiling -1.00)\n", mode == 2 ? "linear phase" : (mode ? "lookahead" : "zero latency"),
                     20 * std::log10 (sp), 20 * std::log10 (tp));
        CHECK (sp <= ceil * 1.0001);
        CHECK (tp <= ceil * std::pow (10.0, (mode ? 0.15 : 0.5) / 20.0));   // within 0.15 dB with lookahead, 0.5 dB without
    }
}

// Linear-phase oversampling: the round trip is a pure delay (same at every frequency).
static void testLinearPhase()
{
    std::printf ("linear-phase oversampling is a pure delay\n");
    auto delayAt = [] (int factor, bool linear, double hz, double& gain)
    {
        Oversampler os; os.setup (factor, kSr, linear);
        const int n = 56000;   // 48000 measured samples: whole cycles of both tones
        double re = 0, im = 0, rin = 0, iin = 0;
        double buf[Oversampler::kMaxFactor];
        for (int i = 0; i < n; ++i)
        {
            const double x = 0.5 * std::sin (kTau * hz * i / kSr);
            os.upsample (x, buf);
            const double y = os.downsample (buf);
            if (i >= 8000)
            {
                const double c = std::cos (kTau * hz * i / kSr), sn = std::sin (kTau * hz * i / kSr);
                re += y * c; im += y * sn; rin += x * c; iin += x * sn;
            }
        }
        gain = std::hypot (re, im) / std::hypot (rin, iin);
        double ph = std::atan2 (im, re) - std::atan2 (iin, rin);   // y lags x by w * delay
        while (ph < 0) ph += kTau;
        double d = ph / (kTau * hz / kSr);
        const double period = kSr / hz;
        while (d < 0) d += period;
        return d;
    };
    const int factors[4] = { 2, 4, 8, 16 };
    for (int k = 0; k < 4; ++k)
    {
        double g1, g2;
        // Use frequencies whose period exceeds the delay, so the phase is unambiguous.
        const double d1 = delayAt (factors[k], true, 125.0, g1), d2 = delayAt (factors[k], true, 4000.0, g2);
        const double period2 = kSr / 4000.0;
        const double d2u = d2 + period2 * std::round ((d1 - d2) / period2);   // unwrap against the low tone
        std::printf ("    %2dx: delay %.3f samples at 125 Hz, %.3f at 4 kHz (table %.1f); gain %.4f / %.4f\n",
                     factors[k], d1, d2u, kLinearDelay[k + 1], g1, g2);
        CHECK (std::fabs (d1 - kLinearDelay[k + 1]) < 0.02);
        CHECK (std::fabs (d2u - kLinearDelay[k + 1]) < 0.02);
        CHECK (std::fabs (g1 - 1.0) < 0.002 && std::fabs (g2 - 1.0) < 0.002);
    }
    double gi1, gi2;
    const double i1 = delayAt (2, false, 125.0, gi1), i2 = delayAt (2, false, 12000.0, gi2);
    std::printf ("    IIR 2x for comparison: %.3f samples at 125 Hz, %.3f at 12 kHz (not linear phase)\n", i1, i2);
    CHECK (std::fabs (i1 - i2) > 0.1);
}

static void testLatency()
{
    std::printf ("latency modes report and match the real delay\n");
    for (int mode = 0; mode < 3; ++mode)
    for (int osi = 1; osi < (mode == 2 ? 5 : 2); ++osi)
    {
        ApepEngine e;
        const auto& ids = e.paramIds();
        setAll (e, ids.oversample, float (osi));
        setAll (e, ids.mix, 0.0f); setAll (e, ids.truePeak, 1.0f); setAll (e, ids.ceiling, 0.0f);
        setAll (e, ids.latencyMode, float (mode));
        e.prepare (kSr, 512);
        std::vector<float> in (8192, 0.0f); in[1000] = 0.5f;
        // Half dry: the wet and dry halves must line up into one clean peak.
        setAll (e, ids.mix, 0.5f);
        const auto out = run (e, in);
        size_t at = 0; float best = 0;
        for (size_t i = 0; i < out.size(); ++i) if (std::fabs (out[i]) > best) { best = std::fabs (out[i]); at = i; }
        const int reported = e.latencySamples();
        const char* names[3] = { "zero", "lookahead", "linear phase" };
        std::printf ("    %s, %dx: reported %d samples, measured %d\n", names[mode], 1 << osi, reported, int (at) - 1000);
        CHECK (std::abs ((int (at) - 1000) - reported) <= 1);
        CHECK (mode == 0 ? reported <= 6 : reported >= 96 + 48);
    }
}

static void testFeedbackGuardAndGrid()
{
    std::printf ("tuned feedback stays bounded; full grid splits transients from body\n");
    ApepEngine e;
    const auto& ids = e.paramIds();
    setAll (e, ids.gridMode, 2.0f);
    for (int k = 0; k < kCells; ++k)
    {
        setAll (e, e.cellParams (k).id[cFeedback], 0.95f);
        setAll (e, e.cellParams (k).id[cTone], 18000.0f);
        setAll (e, e.cellParams (k).id[cDrive], 30.0f);
    }
    e.prepare (kSr, 512);
    std::vector<float> in (size_t (4 * kSr));
    vc::Rng rng; rng.seed (9);
    for (size_t i = 0; i < in.size(); ++i) in[i] = (i % 24000 < 300 ? 0.9f : 0.05f) * (rng.uniform() - 0.5f) * 2.0f;
    gAllocs = 0; gCounting = true;
    const auto out = run (e, in);
    gCounting = false;
    bool finite = true; float peak = 0;
    for (float x : out) { finite &= std::isfinite (x); peak = std::max (peak, std::fabs (x)); }
    CHECK (finite);
    CHECK (peak <= 0.9771f);
    CHECK (gAllocs.load() <= 2);

    // Grid: clicks reach the transient cell far more than the body cell does.
    ApepEngine g;
    setAll (g, g.paramIds().gridMode, 2.0f);
    for (int k = 0; k < kCells; ++k) setAll (g, g.cellParams (k).id[cLevel], -48.0f);   // all off...
    setAll (g, g.cellParams (cellIndex (1, 0)).id[cLevel], 0.0f);                      // ...except mid transient
    setAll (g, g.paramIds().clipDrive, 0.0f);
    g.prepare (kSr, 512);
    std::vector<float> clicks (size_t (kSr), 0.0f);
    for (size_t i = 0; i < clicks.size(); ++i) clicks[i] = (i % 12000 < 400) ? 0.6f * float (std::sin (kTau * 1000.0 * double (i % 12000) / kSr)) * float (std::exp (-double (i % 12000) / 150.0)) : 0.0f;
    auto sustained = sine (1000.0, 1.0, 0.3f);
    const auto a = run (g, clicks);
    ApepEngine g2;
    setAll (g2, g2.paramIds().gridMode, 2.0f);
    for (int k = 0; k < kCells; ++k) setAll (g2, g2.cellParams (k).id[cLevel], -48.0f);
    setAll (g2, g2.cellParams (cellIndex (1, 0)).id[cLevel], 0.0f);
    setAll (g2, g2.paramIds().clipDrive, 0.0f);
    g2.prepare (kSr, 512);
    const auto b = run (g2, sustained);
    double ea = 0, eb = 0;
    for (size_t i = 24000; i < a.size(); ++i) { ea += double (a[i]) * a[i]; }
    for (size_t i = 24000; i < b.size(); ++i) { eb += double (b[i]) * b[i]; }
    double ina = 0, inb = 0;
    for (size_t i = 24000; i < clicks.size(); ++i) { ina += double (clicks[i]) * clicks[i]; inb += double (sustained[i]) * sustained[i]; }
    std::printf ("    transient cell passes %.0f%% of click energy, %.1f%% of a steady tone\n", 100 * ea / ina, 100 * eb / inb);
    CHECK (ea / ina > 5.0 * (eb / inb));
}

static void testDemo()
{
    std::printf ("demo patch: every corner and curve, finite, under ceiling, CPU\n");
    ApepEngine e;
    e.loadDemoPatch();
    const auto& ids = e.paramIds();
    // Use every curve somewhere.
    for (int k = 0; k < 4; ++k) setAll (e, e.cellParams (cellIndex (k % 3, 1)).id[cCurveA + k], float ((k * 2 + 1) % kNumCurves));
    setAll (e, e.cellParams (cellIndex (0, 1)).id[cCurveC], float (Curve::Diode));
    setAll (e, e.cellParams (cellIndex (1, 1)).id[cCurveD], float (Curve::Chebyshev));
    setAll (e, e.cellParams (cellIndex (2, 1)).id[cCurveB], float (Curve::Rectifier));
    e.prepare (kSr, 512);
    auto in = sine (110.0, 6.0, 0.5f);
    for (size_t i = 0; i < in.size(); ++i) in[i] += 0.3f * float (std::sin (kTau * 330.0 * double (i) / kSr));
    float peak = 0; bool finite = true;
    const auto t0 = std::chrono::steady_clock::now();
    for (int corner = 0; corner < 4; ++corner)
    {
        e.vector().setHostPosition (corner & 1 ? 1.0f : 0.0f, corner & 2 ? 1.0f : 0.0f);
        const auto out = run (e, in);
        for (float x : out) { finite &= std::isfinite (x); peak = std::max (peak, std::fabs (x)); }
    }
    const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    std::printf ("    24 s of audio in %.2f s (%.1f%% of one core at 2x oversampling)\n", secs, 100.0 * secs / 24.0);
    CHECK (finite);
    CHECK (peak <= 0.9771f);

    ApepEngine e2;
    CHECK (e2.vector().deserialize (e.vector().serialize()));
    CHECK (e2.vector().serialize() == e.vector().serialize());
    int missing = 0;
    for (int p = 0; p < e.vector().numParams(); ++p) missing += e.vector().spec (p).help[0] == 0 ? 1 : 0;
    CHECK (missing == 0);
    std::printf ("    %d parameters in use of %d\n", e.vector().numParams(), vc::kMaxParams);
    CHECK (e.vector().numParams() <= vc::kMaxParams);
    (void) ids;
}

int main()
{
    testAntiderivatives();
    testAliasing();
    testClipperAndTruePeak();
    testLinearPhase();
    testLatency();
    testFeedbackGuardAndGrid();
    testDemo();
    std::printf ("\n%d checks, %d failures\n", gChecks, gFailures);
    return gFailures == 0 ? 0 : 1;
}
