// PLEIADIC tests: transparency, slice accuracy, reverse, pitch, blended chances,
// entropy, repeatable patterns, motion triggers, ghost pucks, buffer map,
// FX tail modes, recursion guard, real-time safety, demo.
#include "pleiadic/PleiadicEngine.h"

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

using namespace pleiadic;
constexpr double kSr = 48000.0;
constexpr double kTau = 6.283185307179586;
constexpr int kStep = 6000;   // 1/16 at 120 BPM

struct Rig
{
    std::unique_ptr<PleiadicEngine> e = std::make_unique<PleiadicEngine>();
    double ppq = 0;
    bool play = true;
    PleiadicEngine& operator* () { return *e; }
    PleiadicEngine* operator-> () { return e.get(); }

    void set (int p, float plain) { auto& v = e->vector(); for (int n = 0; n < 4; ++n) v.setValue (n, p, v.spec (p).toNormalized (plain)); }
    void setNode (int node, int p, float plain) { auto& v = e->vector(); v.setValue (node, p, v.spec (p).toNormalized (plain)); }
    void prepare() { e->prepare (kSr, 512); }

    void run (std::vector<float>& L, std::vector<float>& R, int block = 500)
    {
        for (size_t st = 0; st < L.size(); st += size_t (block))
        {
            const int n = int (std::min<size_t> (size_t (block), L.size() - st));
            float* io[2] = { L.data() + st, R.data() + st };
            vc::Transport t; t.sampleRate = kSr; t.bpm = 120; t.ppqPosition = ppq; t.isPlaying = play;
            e->process (io, 2, n, nullptr, 0, t);
            ppq += n / kSr * 2.0;
        }
    }
};

static std::vector<float> noise (size_t n, uint32_t seed, float amp = 0.4f)
{
    std::vector<float> x (n);
    uint32_t s = seed;
    for (auto& v : x) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; v = amp * (float (s >> 8) / 8388608.0f - 1.0f); }
    return x;
}

static double tone (const std::vector<float>& x, size_t from, size_t to, double hz)
{
    const double w = kTau * hz / kSr, c = 2.0 * std::cos (w);
    double s1 = 0, s2 = 0;
    for (size_t i = from; i < to; ++i) { const double s0 = x[i] + c * s1 - s2; s2 = s1; s1 = s0; }
    return std::sqrt (std::max (0.0, s1 * s1 + s2 * s2 - c * s1 * s2)) / double (to - from);
}

static std::vector<uint32_t> logged (PleiadicEngine& e, uint32_t from)
{
    auto& a = e.activity();
    std::vector<uint32_t> out;
    const uint32_t n = a.logCount.load();
    for (uint32_t i = from; i < n; ++i) out.push_back (a.log[i % a.log.size()].load());
    return out;
}

static void testTransparent()
{
    Rig r; r.prepare();
    auto in = noise (48000, 7);
    auto L = in, R = in;
    r.run (L, R);
    double err = 0; for (size_t i = 0; i < in.size(); ++i) err = std::max (err, double (std::fabs (L[i] - in[i])));
    std::printf ("  clean: max difference %.2e, events %u\n", err, r->eventsStarted());
    CHECK (err < 1e-6);
    CHECK (r->eventsStarted() == 0);
}

// Repeat 1, slice 1/32 on a 1/16 grid: every step plays the last 1/32 twice.
static void testSliceAccuracy (bool reverse)
{
    Rig r;
    const auto& d = r->paramIds().d;
    r.set (d[dRepeat], 1.0f); r.set (d[dSlice], 5.0f); r.set (d[dGrid], 5.0f); r.set (d[dReverse], reverse ? 1.0f : 0.0f);
    r.set (d[dSpread], 0.0f);
    r.prepare();
    auto in = noise (size_t (kStep) * 12, 11);
    auto L = in, R = in;
    r.run (L, R);
    const int slice = kStep / 2;
    double worst = 0; int checked = 0;
    for (int k = 2; k < 11; ++k)
    {
        const int s = k * kStep;                 // grid step starts here
        const int sliceStart = s + 1 - slice;    // capture includes sample s
        for (int rep = 0; rep < 2; ++rep)
            for (int j = 300; j < slice - 300; ++j)
            {
                const int src = reverse ? sliceStart + slice - 1 - j : sliceStart + j;
                worst = std::max (worst, double (std::fabs (L[size_t (s + rep * slice + j)] - in[size_t (src)])));
                ++checked;
            }
    }
    std::printf ("  slice %s: worst error %.2e over %d samples, events %u\n", reverse ? "reversed" : "forward", worst, checked, r->eventsStarted());
    CHECK (worst < 1e-4);
    CHECK (r->eventsStarted() >= 9);
}

static void testPitch()
{
    Rig r;
    const auto& d = r->paramIds().d;
    r.set (d[dRepeat], 1.0f); r.set (d[dSlice], 3.0f); r.set (d[dGrid], 3.0f); r.set (d[dPitch], 1.0f); r.set (d[dPitchRange], 1.0f);
    r.set (r->paramIds().scale, float (vc::Scale::Octaves)); r.set (d[dSpread], 0.0f);
    r.prepare();
    std::vector<float> in (size_t (kStep) * 2 * 10);
    for (size_t i = 0; i < in.size(); ++i) in[i] = 0.4f * float (std::sin (kTau * 1000.0 * double (i) / kSr));
    auto L = in, R = in;
    r.run (L, R);
    // Each 1/8 step plays a 1/16 slice an octave up or down.
    int up = 0, down = 0;
    const int step = kStep * 2;
    for (int k = 2; k < 9; ++k)
    {
        const size_t a = size_t (k * step + 600), b = size_t (k * step + step - 600);
        const double t1 = tone (L, a, b, 1000), t2 = tone (L, a, b, 2000), th = tone (L, a, b, 500);
        if (t2 > 5 * t1) ++up; else if (th > 5 * t1) ++down;
    }
    std::printf ("  pitch: %d octave-up, %d octave-down events of 7\n", up, down);
    CHECK (up + down == 7);
}

static int countEvents (float repeat, float entropy, uint32_t seed)
{
    Rig r;
    const auto& d = r->paramIds().d;
    r.set (d[dRepeat], repeat); r.set (d[dEntropy], entropy); r.set (d[dGrid], 6.0f); r.set (d[dSlice], 9.0f);
    r.set (r->paramIds().seed, float (seed));
    r.prepare();
    auto in = noise (size_t (kSr * 20), 3);   // 20 s of 1/16T = 240 steps
    auto L = in, R = in;
    r.run (L, R);
    return int (r->eventsStarted());
}

static void testChancesAndEntropy()
{
    const int steps = 239;
    const int half = countEvents (0.5f, 0.5f, 1), none = countEvents (0.5f, 0.0f, 1), all = countEvents (0.5f, 1.0f, 1);
    const int quarter = countEvents (0.5f, 0.25f, 2);
    std::printf ("  chance 0.5: %d of %d steps; entropy 0: %d; entropy 0.25: %d; entropy 1: %d\n", half, steps, none, quarter, all);
    CHECK (std::abs (half - steps / 2) < steps / 8);
    CHECK (none == 0);
    CHECK (std::abs (quarter - steps / 4) < steps / 8);
    CHECK (all >= steps - 1);
}

// Morphing the puck blends chances: halfway between 0 and 1 is about 0.5.
static void testBlend()
{
    Rig r;
    const auto& d = r->paramIds().d;
    r.setNode (0, d[dRepeat], 0.0f); r.setNode (2, d[dRepeat], 0.0f); r.setNode (1, d[dRepeat], 1.0f); r.setNode (3, d[dRepeat], 1.0f);
    r.set (d[dGrid], 6.0f); r.set (d[dSlice], 9.0f);
    r->vector().setHostPosition (0.5f, 0.5f);
    r.prepare();
    auto in = noise (size_t (kSr * 20), 5);
    auto L = in, R = in;
    r.run (L, R);
    std::printf ("  puck halfway between 'never' and 'always': %u of 239 steps\n", r->eventsStarted());
    CHECK (std::abs (int (r->eventsStarted()) - 120) < 30);
}

static void testPattern()
{
    Rig r;
    const auto& d = r->paramIds().d;
    r.set (d[dRepeat], 0.5f); r.set (d[dReverse], 0.5f); r.set (d[dPitch], 0.5f); r.set (d[dGrid], 5.0f); r.set (d[dSlice], 7.0f);
    r.set (r->paramIds().pattern, 1.0f);   // 1 bar
    r.prepare();
    // Bar 0 warms up; compare bar 1 with bar 2.
    auto in = noise (size_t (kStep) * 16, 9);
    auto L = in, R = in;
    r.run (L, R);
    const uint32_t mark = r->activity().logCount.load();
    auto L1 = in, R1 = in; r.run (L1, R1);
    const auto bar1 = logged (*r, mark);
    const uint32_t mark2 = r->activity().logCount.load();
    auto L2 = in, R2 = in; r.run (L2, R2);
    const auto bar2 = logged (*r, mark2);
    std::printf ("  pattern 1 bar: %zu events in bar 2, %zu in bar 3, same = %s\n", bar1.size(), bar2.size(), bar1 == bar2 ? "yes" : "no");
    CHECK (! bar1.empty());
    CHECK (bar1 == bar2);
}

static void testMotion()
{
    for (int moving = 0; moving < 2; ++moving)
    {
        Rig r;
        r.set (r->paramIds().motion, 1.0f);
        r.set (r->paramIds().d[dRepeat], 0.0f);
        r.prepare();
        auto in = noise (size_t (kSr * 2), 13);
        for (size_t st = 0; st < in.size(); st += 480)
        {
            if (moving) { const float x = 0.5f + 0.4f * float (std::sin (double (st) / kSr * 6.0)); r->vector().setHostPosition (x, 0.5f); }
            std::vector<float> L (in.begin() + long (st), in.begin() + long (st + 480)), R = L;
            r.run (L, R, 480);
        }
        std::printf ("  motion trigger, puck %s: %u events\n", moving ? "moving" : "still", r->motionEvents());
        if (moving) CHECK (r->motionEvents() > 3); else CHECK (r->motionEvents() == 0);
    }
}

// Ghosts replay the puck's path: they reach the 'always' side 2 beats after the puck.
static void testGhosts()
{
    Rig r;
    const auto& d = r->paramIds().d;
    r.setNode (0, d[dRepeat], 0.0f); r.setNode (2, d[dRepeat], 0.0f); r.setNode (1, d[dRepeat], 1.0f); r.setNode (3, d[dRepeat], 1.0f);
    r.set (d[dGrid], 5.0f); r.set (d[dSlice], 7.0f);
    r.set (r->paramIds().ghosts, 1.0f); r.set (r->paramIds().ghostDelay, 3.0f);   // 2 beats behind
    r->vector().setHostPosition (0.0f, 0.5f);
    r.prepare();
    auto in = noise (size_t (kSr * 3), 17);
    auto L = in, R = in; r.run (L, R);                     // 6 beats on the 'never' side
    CHECK (r->eventsStarted() == 0);
    r->vector().setHostPosition (1.0f, 0.5f);
    auto L2 = std::vector<float> (in.begin(), in.begin() + long (kSr * 0.5)), R2 = L2;  // 1 beat
    r.run (L2, R2);
    const uint32_t ghostEarly = r->ghostEvents(), mainEarly = r->eventsStarted() - ghostEarly;
    auto L3 = std::vector<float> (in.begin(), in.begin() + long (kSr * 1.5)), R3 = L3;  // 3 more beats
    r.run (L3, R3);
    std::printf ("  ghost: 1 beat after the move main %u / ghost %u; 4 beats after, ghost %u\n", mainEarly, ghostEarly, r->ghostEvents());
    CHECK (mainEarly >= 2);
    CHECK (ghostEarly == 0);
    CHECK (r->ghostEvents() >= 3);
}

static void testBufferMap()
{
    Rig r;
    r.set (r->paramIds().map, 1.0f); r.set (r->paramIds().mapRange, 8.0f); r.set (r->paramIds().d[dGrid], 3.0f);
    r->vector().setHostPosition (0.5f, 0.0f);   // 4 beats back, shortest slice
    r.prepare();
    auto in = noise (size_t (kSr * 5.1), 19);   // stops mid-event
    auto L = in, R = in;
    // Stop mid-event to read where it plays from.
    for (size_t st = 0; st < in.size(); st += 500)
    {
        std::vector<float> a (in.begin() + long (st), in.begin() + long (std::min (in.size(), st + 500))), b = a;
        r.run (a, b, 500);
    }
    const float back = r->activity().sliceBack.load(), len = r->activity().sliceLen.load();
    std::printf ("  buffer map at X 0.5 of 8 beats: slice %.4f beats, from %.3f beats back\n", len, back);
    CHECK (std::fabs (len - 1.0f / 32.0f) < 0.002f);
    CHECK (back >= 4.0f && back <= 4.0f + 0.5f + len);
    CHECK (r->eventsStarted() > 5);
}

static void testTailModes()
{
    // Echo in 'events only' with no events must leave the signal untouched; 'always' must not.
    for (int mode = 0; mode < 2; ++mode)
    {
        Rig r;
        r.set (r->paramIds().dlyBlend, 1.0f); r.set (r->paramIds().dlyMode, mode == 0 ? 1.0f : 0.0f);
        r.prepare();
        auto in = noise (24000, 23);
        auto L = in, R = in; r.run (L, R);
        double err = 0; for (size_t i = 0; i < in.size(); ++i) err = std::max (err, double (std::fabs (L[i] - in[i])));
        std::printf ("  echo %s, no events: max change %.3g\n", mode == 0 ? "events only" : "always", err);
        if (mode == 0) CHECK (err < 1e-6); else CHECK (err > 0.05);
    }
}

static void testRecursionGuard()
{
    // Worst case: full recursion into full echo and diffuser, +12 dB out.
    auto runCase = [] (float recursion, float outGain, double& peak, double& lateRms, bool& finite)
    {
        Rig r;
        const auto& ids = r->paramIds();
        r.set (ids.d[dRepeat], 1.0f); r.set (ids.d[dSlice], 5.0f); r.set (ids.recursion, recursion);
        r.set (ids.dlyBlend, 1.0f); r.set (ids.dlyFb, 0.95f); r.set (ids.dlyMode, 0.0f);
        r.set (ids.difBlend, 1.0f); r.set (ids.difDecay, 0.97f); r.set (ids.difMode, 0.0f);
        r.set (ids.outGain, outGain);
        r.prepare();
        auto in = noise (size_t (kSr * 4), 29, 0.95f);
        in.resize (size_t (kSr * 12), 0.0f);   // then 8 s of silence
        auto L = in, R = in; r.run (L, R);
        peak = 0; finite = true; lateRms = 0;
        for (float v : L) { finite &= std::isfinite (v); peak = std::max (peak, double (std::fabs (v))); }
        double early = 0;
        for (size_t i = size_t (kSr * 5); i < size_t (kSr * 6); ++i) early += double (L[i]) * L[i];
        for (size_t i = size_t (kSr * 11); i < L.size(); ++i) lateRms += double (L[i]) * L[i];
        lateRms = std::sqrt (lateRms / std::max (early, 1e-12));   // decay over 6 s of silence
    };
    double p1, r1, p0, r0; bool f1, f0;
    runCase (0.9f, 12.0f, p1, r1, f1);
    std::printf ("  worst case (recursion 0.9, echo 0.95, diffuse 0.97, +12 dB): peak %.3f, finite %s\n", p1, f1 ? "yes" : "no");
    CHECK (f1);
    CHECK (p1 <= 0.978);
    // Decay, measured below the limiter.
    runCase (0.9f, -12.0f, p1, r1, f1);
    runCase (0.0f, -12.0f, p0, r0, f0);
    std::printf ("  tail decays to %.3f over 6 s of silence, vs %.3f without recursion\n", r1, r0);
    CHECK (r1 <= r0 * 1.5 + 1e-3);   // recursion adds no sustain of its own: the loop dies with the input
}

static void testRealtime()
{
    Rig r;
    r->loadDemoPatch();
    const auto& ids = r->paramIds();
    r.set (ids.ghosts, 4.0f); r.set (ids.recursion, 0.5f); r.set (ids.dlyBlend, 0.5f); r.set (ids.difBlend, 0.5f);
    r.set (ids.motion, 1.0f);
    r->vector().setHostPosition (0.8f, 0.8f);
    r.prepare();
    auto in = noise (size_t (kSr * 2), 31);
    auto L = in, R = in; r.run (L, R, 256);   // warm up
    gAllocs = 0; gCounting = true;
    const auto t0 = std::chrono::steady_clock::now();
    const int seconds = 10;
    for (int s = 0; s < seconds; ++s)
    {
        for (size_t st = 0; st < in.size() / 2; st += 256)
        {
            r->vector().setHostPosition (0.5f + 0.4f * float (std::sin (double (s * 48000 + int (st)) / kSr * 2.0)), 0.6f);
            std::vector<float>* none = nullptr; (void) none;
            float* io[2] = { L.data() + st, R.data() + st };
            vc::Transport t; t.sampleRate = kSr; t.bpm = 120; t.ppqPosition = r.ppq; t.isPlaying = true;
            r->process (io, 2, 256, nullptr, 0, t); r.ppq += 256 / kSr * 2.0;
        }
    }
    const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    gCounting = false;
    const double audio = double (seconds) * double (in.size() / 2) / kSr;
    std::printf ("  realtime: %ld allocations in process; CPU %.1f%% of one core (4 ghosts, all FX)\n", gAllocs.load(), 100.0 * secs / audio);
    CHECK (gAllocs.load() == 0);
    CHECK (secs / audio < 0.25);
}

static void testDemo()
{
    const float corners[4][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 1 } };
    const char* names[4] = { "Clean", "Stutter", "Scatter", "Dust" };
    for (int c = 0; c < 4; ++c)
    {
        Rig r;
        r->loadDemoPatch();
        r->vector().setHostPosition (corners[c][0], corners[c][1]);
        r.prepare();
        std::vector<float> in (size_t (kSr * 6));
        for (size_t i = 0; i < in.size(); ++i)
        {
            const double t = double (i) / kSr, beat = t * 2.0, ph = beat - std::floor (beat);
            in[i] = float (0.5 * std::exp (-ph * 18.0) * std::sin (kTau * 60.0 * ph / 2.0) + 0.15 * std::sin (kTau * 330.0 * t) * std::exp (-ph * 4.0));
        }
        auto L = in, R = in; r.run (L, R);
        double peak = 0; bool finite = true;
        for (size_t i = 0; i < L.size(); ++i) { finite &= std::isfinite (L[i]) && std::isfinite (R[i]); peak = std::max (peak, double (std::max (std::fabs (L[i]), std::fabs (R[i])))); }
        std::printf ("  demo corner %-7s: %3u events, peak %.3f\n", names[c], r->eventsStarted(), peak);
        CHECK (finite);
        CHECK (peak < 0.98);
        if (c == 0) CHECK (r->eventsStarted() == 0); else CHECK (r->eventsStarted() > 10);
    }
}

int main()
{
    std::printf ("PLEIADIC tests\n");
    testTransparent();
    testSliceAccuracy (false);
    testSliceAccuracy (true);
    testPitch();
    testChancesAndEntropy();
    testBlend();
    testPattern();
    testMotion();
    testGhosts();
    testBufferMap();
    testTailModes();
    testRecursionGuard();
    testRealtime();
    testDemo();
    std::printf ("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures == 0 ? 0 : 1;
}
