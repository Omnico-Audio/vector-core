// ORRERY engine tests: modules, routing, echo pitch, loop-gain guard, safety.
#include "orrery/OrreryEngine.h"

#include <atomic>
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
#define CHECK_NEAR(a, b, tol) do { ++gChecks; const double _a = (a), _b = (b); if (! (std::fabs (_a - _b) <= (tol))) { ++gFailures; \
    std::printf ("  FAIL %s:%d  %s = %.6f, expected %.6f (tol %.6f)\n", __FILE__, __LINE__, #a, _a, _b, double (tol)); } } while (0)

using namespace orrery;
constexpr double kSr = 48000.0;

static vc::Transport playing (double ppq, double bpm = 120.0)
{
    vc::Transport t; t.sampleRate = kSr; t.bpm = bpm; t.ppqPosition = ppq; t.isPlaying = true; return t;
}

// Goertzel magnitude of one frequency.
static double tone (const std::vector<float>& x, size_t from, size_t to, double hz)
{
    const double w = 2.0 * 3.141592653589793 * hz / kSr, c = 2.0 * std::cos (w);
    double s1 = 0, s2 = 0;
    for (size_t i = from; i < to; ++i) { const double s0 = x[i] + c * s1 - s2; s2 = s1; s1 = s0; }
    return std::sqrt (s1 * s1 + s2 * s2 - c * s1 * s2) / double (to - from);
}

// Runs a mono signal through the engine; returns the left output.
static std::vector<float> run (OrreryEngine& e, const std::vector<float>& in, double bpm = 120.0)
{
    std::vector<float> L (in), R (in);
    double ppq = 0.0;
    for (size_t start = 0; start < in.size(); start += 512)
    {
        const int n = int (std::min<size_t> (512, in.size() - start));
        float* io[2] = { L.data() + start, R.data() + start };
        e.process (io, 2, n, nullptr, 0, playing (ppq, bpm));
        ppq += n / kSr * bpm / 60.0;
    }
    return L;
}

// Sets a plugin parameter's plain value in every corner snapshot.
static void setAll (OrreryEngine& e, int p, float plain)
{
    auto& v = e.vector();
    for (int n = 0; n < 4; ++n) v.setValue (n, p, v.spec (p).toNormalized (plain));
}

static std::vector<float> sine (double hz, double seconds, float amp = 0.5f)
{
    std::vector<float> x (size_t (seconds * kSr));
    for (size_t i = 0; i < x.size(); ++i) x[i] = amp * float (std::sin (2.0 * 3.141592653589793 * hz * double (i) / kSr));
    return x;
}

static void testShifter()
{
    std::printf ("frequency shifter\n");
    OrreryEngine e;
    auto& s = e.slot (0, 0);
    setAll (e, s.typeParam, float (ModuleType::Shifter));
    // Shift +100 Hz: b = 2n-1, Hz = 2000 * |b|^3 -> b = (100/2000)^(1/3)
    const float b = std::cbrt (100.0f / 2000.0f);
    setAll (e, s.params[0], (b + 1.0f) * 0.5f);
    setAll (e, s.params[1], 0.0f);   // no feedback
    setAll (e, e.paramIds().comp, 0.0f);
    e.prepare (kSr, 512);
    const auto out = run (e, sine (1000.0, 1.0));
    const double up = tone (out, 24000, 48000, 1100.0), image = tone (out, 24000, 48000, 900.0), orig = tone (out, 24000, 48000, 1000.0);
    CHECK (up > 0.1);
    CHECK (up > 20.0 * image);    // unwanted sideband at least 26 dB down
    CHECK (up > 20.0 * orig);
}

static void testEchoPitch()
{
    std::printf ("BBD echo pitch in scale steps\n");
    OrreryEngine e;
    auto& s = e.slot (0, 0);
    const auto& ids = e.paramIds();
    setAll (e, s.typeParam, float (ModuleType::BbdDelay));
    setAll (e, s.params[0], 7.0f / float (vc::kNumDivisions - 1));   // 1/4 note = 0.5 s at 120 bpm
    setAll (e, s.params[1], 0.5f); setAll (e, s.params[2], 0.6f); setAll (e, s.params[3], 0.0f);
    setAll (e, s.params[4], 0.0f); setAll (e, s.params[5], 1.0f);    // echo pitch on
    setAll (e, s.mixParam, 1.0f);
    setAll (e, ids.scale, float (vc::Scale::MajorChord));
    setAll (e, ids.seqLength, 2.0f);
    setAll (e, ids.seq[0], 0.0f); setAll (e, ids.seq[1], 2.0f);      // 2 chord steps = a fifth
    setAll (e, ids.comp, 0.0f);
    e.prepare (kSr, 512);

    // 100 ms burst of 400 Hz, then silence. Echoes land every 0.5 s.
    auto in = sine (400.0, 3.0);
    for (size_t i = size_t (0.1 * kSr); i < in.size(); ++i) in[i] = 0.0f;
    const auto out = run (e, in);
    // Some echo between 0.5 and 2.5 s must sit a fifth up (600 Hz) or two fifths (900 Hz).
    double fifth = 0, two = 0, plain = 0;
    for (int k = 1; k <= 4; ++k)
    {
        const size_t a = size_t ((0.5 * k + 0.02) * kSr), b2 = size_t ((0.5 * k + 0.08) * kSr);
        fifth = std::max (fifth, tone (out, a, b2, 600.0));
        two = std::max (two, tone (out, a, b2, 900.0));
        plain = std::max (plain, tone (out, a, b2, 400.0));
    }
    CHECK (fifth > 0.01);
    std::printf ("    echo energy: 400 Hz %.4f, 600 Hz %.4f, 900 Hz %.4f\n", plain, fifth, two);
}

static void testLoopGuard()
{
    std::printf ("loop-gain guard at maximum feedback\n");
    OrreryEngine e;
    auto& s = e.slot (0, 0);
    setAll (e, s.typeParam, float (ModuleType::BbdDelay));
    setAll (e, s.params[0], 13.0f / float (vc::kNumDivisions - 1));  // 1/16: many passes per second
    setAll (e, s.params[2], 1.0f);                                    // 110% feedback
    setAll (e, s.params[4], 0.0f);
    e.prepare (kSr, 512);
    std::vector<float> noise (size_t (8 * kSr));
    vc::Rng rng; rng.seed (3);
    for (auto& x : noise) x = (rng.uniform() - 0.5f) * 1.6f;
    gAllocs = 0; gCounting = true;
    const auto out = run (e, noise);
    gCounting = false;
    bool finite = true; float peak = 0;
    for (float x : out) { finite &= std::isfinite (x); peak = std::max (peak, std::fabs (x)); }
    CHECK (finite);
    CHECK (peak <= 0.9771f);
    CHECK (e.slot (0, 0).bbd()->loopLevel() < 0.9f);   // the guard held the loop below overload
    CHECK (gAllocs.load() <= 2);                        // run() allocates its own two buffers only
}

static void testRouting()
{
    std::printf ("routing: parallel vs series\n");
    auto make = [] (float routing)
    {
        auto e = std::make_unique<OrreryEngine>();
        setAll (*e, e->slot (0, 0).typeParam, float (ModuleType::Filter));
        setAll (*e, e->slot (0, 0).params[0], 0.0f);                       // low-pass
        setAll (*e, e->slot (0, 0).params[1], e->vector().spec (e->slot (0, 0).params[1]).toNormalized (0.3f));
        setAll (*e, e->slot (1, 0).typeParam, float (ModuleType::Filter));
        setAll (*e, e->slot (1, 0).params[0], 0.5f);                       // band-pass... index 2 = high-pass
        setAll (*e, e->slot (1, 0).params[0], 2.0f / 4.0f);
        setAll (*e, e->slot (1, 0).params[1], 0.7f);
        setAll (*e, e->paramIds().routing, routing);
        setAll (*e, e->paramIds().comp, 0.0f);
        e->prepare (kSr, 512);
        return e;
    };
    // Low-pass at ~150 Hz, high-pass at ~2 kHz. In series they cancel a 600 Hz tone;
    // in parallel each lane passes some of it.
    auto par = make (0.0f), ser = make (1.0f);
    const auto in = sine (600.0, 1.0);
    const auto a = run (*par, in), b = run (*ser, in);
    const double pa = tone (a, 24000, 48000, 600.0), sb = tone (b, 24000, 48000, 600.0);
    CHECK (sb < pa * 0.5);
}

static void testTypeCrossfade()
{
    std::printf ("module type changes crossfade\n");
    OrreryEngine e;
    auto& s = e.slot (0, 0);
    setAll (e, s.typeParam, float (ModuleType::Tremolo));
    setAll (e, s.params[1], 0.0f);   // tremolo with no depth: passes the tone unchanged
    setAll (e, e.paramIds().comp, 0.0f);
    e.prepare (kSr, 512);
    const auto in = sine (200.0, 1.0, 0.3f);
    std::vector<float> L (in), R (in);
    double ppq = 0; float worst = 0, prev = 0;
    for (size_t start = 0; start < in.size(); start += 512)
    {
        if (start == 24064) setAll (e, s.typeParam, float (ModuleType::Width));   // mid-signal switch
        const int n = int (std::min<size_t> (512, in.size() - start));
        float* io[2] = { L.data() + start, R.data() + start };
        e.process (io, 2, n, nullptr, 0, playing (ppq)); ppq += n / kSr * 2.0;
        for (size_t i = start; i < start + size_t (n); ++i)
        {
            if (i > 2000) worst = std::max (worst, std::fabs (L[i] - prev));
            prev = L[i];
        }
    }
    // A 200 Hz sine at 0.3 changes by at most ~0.008 per sample; a click would be far larger.
    CHECK (worst < 0.03f);
}

static void testDemoAndState()
{
    std::printf ("demo patch: finite, under ceiling, every module, save/load, help text\n");
    OrreryEngine e;
    e.loadDemoPatch();
    // Fill the empty slots with every other module so all of them run once.
    const ModuleType extra[] = { ModuleType::Filter, ModuleType::Width, ModuleType::Ensemble, ModuleType::Chorus };
    for (int i = 0; i < 4; ++i) setAll (e, e.slot (1, 1 + (i % 3)).typeParam, float (extra[i]));
    e.prepare (kSr, 512);
    vc::Rng rng; rng.seed (5);
    std::vector<float> in (size_t (6 * kSr));
    for (size_t i = 0; i < in.size(); ++i) in[i] = (i % 12000 < 200 ? 0.8f : 0.0f) + (rng.uniform() - 0.5f) * 0.2f;
    for (int m = 0; m < vc::kNumMacros; ++m) e.vector().setMacro (m, 1.0f);
    const auto out = run (e, in);
    bool finite = true; float peak = 0; double energy = 0;
    for (float x : out) { finite &= std::isfinite (x); peak = std::max (peak, std::fabs (x)); energy += double (x) * x; }
    CHECK (finite);
    CHECK (peak <= 0.9771f);
    CHECK (energy > 1.0);

    OrreryEngine e2;
    CHECK (e2.vector().deserialize (e.vector().serialize()));
    CHECK (e2.vector().serialize() == e.vector().serialize());

    int missing = 0;
    for (int p = 0; p < e.vector().numParams(); ++p) missing += e.vector().spec (p).help[0] == 0 ? 1 : 0;
    CHECK (missing == 0);
    CHECK (e.vector().numParams() <= vc::kMaxParams);
    std::printf ("    %d parameters in use of %d\n", e.vector().numParams(), vc::kMaxParams);
}

int main()
{
    testShifter();
    testEchoPitch();
    testLoopGuard();
    testRouting();
    testTypeCrossfade();
    testDemoAndState();
    std::printf ("\n%d checks, %d failures\n", gChecks, gFailures);
    return gFailures == 0 ? 0 : 1;
}
