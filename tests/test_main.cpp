// Unit tests for Vector Core and the test engine. No framework needed.
#include "vc/VectorCore.h"
#include "vcdsp/TestEngine.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <vector>

// ---- allocation counter (to prove the audio path never allocates) ----------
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

using namespace vc;

static Transport playing (double ppq = 0.0, double bpm = 120.0, double sr = 48000.0)
{
    Transport t; t.sampleRate = sr; t.bpm = bpm; t.ppqPosition = ppq; t.isPlaying = true; return t;
}

// Runs the core for 'seconds' with silent detector input, advancing ppq.
static void run (VectorCore& c, double seconds, double sr = 48000.0, double bpm = 120.0, double* ppq = nullptr, bool play = true)
{
    static float silence[512] {};
    const float* ch[1] = { silence };
    double localPpq = ppq ? *ppq : 0.0;
    const int block = 256;
    const int blocks = int (seconds * sr / block);
    for (int b = 0; b < blocks; ++b)
    {
        Transport t = playing (localPpq, bpm, sr); t.isPlaying = play;
        c.beginBlock (t);
        for (int s = 0; s < block; s += kControlBlock) c.tick (ch, 1, 0, kControlBlock);
        c.endBlock();
        localPpq += block / sr * bpm / 60.0;
    }
    if (ppq) *ppq = localPpq;
}

static void testParams()
{
    std::printf ("params\n");
    auto hz = ParamSpec::make ("f", "f", 20, 20000, 1000, ParamSpec::skewForMidpoint (20, 20000, 1000));
    CHECK_NEAR (hz.toNormalized (1000.0f), 0.5, 1e-3);
    CHECK_NEAR (hz.toPlain (0.5f), 1000.0, 1.0);
    CHECK_NEAR (hz.toPlain (hz.toNormalized (440.0f)), 440.0, 0.5);
    auto d = ParamSpec::make ("t", "t", 0, 2, 0, 1, 3);
    CHECK (d.isDiscrete());
    CHECK_NEAR (d.toNormalized (1.2f), 0.5, 1e-6);
    CHECK (d.toIndex (0.74f) == 1);
    CHECK (d.toIndex (0.76f) == 2);
}

static void testCornerWeights()
{
    std::printf ("corner weights\n");
    CoreState s; s.mode = MorphMode::Corner;
    MorphField f;
    f.compute (s, 0.5f, 0.5f);
    for (int i = 0; i < 4; ++i) CHECK_NEAR (f.get (MorphCurve::Linear)[size_t (i)], 0.25, 1e-6);
    f.compute (s, 1.0f, 1.0f);
    CHECK_NEAR (f.get (MorphCurve::Linear)[3], 1.0, 1e-6);
    f.compute (s, 0.3f, 0.8f);
    for (int c = 0; c < int (MorphCurve::Count); ++c)
    {
        float sum = 0; for (int i = 0; i < 4; ++i) sum += f.get (MorphCurve (c))[size_t (i)];
        CHECK_NEAR (sum, 1.0, 1e-5);
    }
    CHECK (f.dominant (MorphCurve::Step) == 2);   // top-left
}

static void testConstellationWeights()
{
    std::printf ("constellation weights\n");
    CoreState s; s.mode = MorphMode::Constellation; s.numNodes = 32; s.radius = 0.1f;
    for (int i = 0; i < 32; ++i) { s.nodeX[size_t (i)] = float (i % 8) / 7.0f; s.nodeY[size_t (i)] = float (i / 8) / 3.0f; }
    MorphField f;
    f.compute (s, s.nodeX[9], s.nodeY[9]);
    CHECK (f.dominant (MorphCurve::Linear) == 9);
    CHECK_NEAR (f.get (MorphCurve::Step)[9], 1.0, 1e-6);
    // A tiny radius far from every node must not produce NaN.
    s.radius = 0.02f; f.compute (s, 0.07f, 0.5f);
    float sum = 0; bool finite = true;
    for (int i = 0; i < 32; ++i) { sum += f.get (MorphCurve::Linear)[size_t (i)]; finite &= std::isfinite (f.get (MorphCurve::Linear)[size_t (i)]); }
    CHECK (finite);
    CHECK_NEAR (sum, 1.0, 1e-5);
}

static void testMorphAndLocks()
{
    std::printf ("morph, locks, curves\n");
    VectorCore c;
    const int a = c.addParam (ParamSpec::make ("a", "a", 0, 100, 0));
    auto lockedSpec = ParamSpec::make ("lk", "lk", 0, 1, 0.3f); lockedSpec.defaultLocked = true;
    const int lk = c.addParam (lockedSpec);
    const int ty = c.addParam (ParamSpec::make ("ty", "ty", 0, 2, 0, 1, 3));
    c.initState();
    c.setValue (0, a, 0.0f); c.setValue (1, a, 1.0f); c.setValue (2, a, 0.0f); c.setValue (3, a, 1.0f);
    c.setValue (1, ty, 1.0f);
    c.setValue (1, lk, 0.9f);   // writes the locked value, not node 1
    c.state().puck.glideMs = 0.0f; c.commit();
    c.prepare (48000, 256);

    c.setHostPosition (0.5f, 0.0f); run (c, 0.05);
    CHECK_NEAR (c.plain (a), 50.0, 0.5);
    CHECK_NEAR (c.value (lk), 0.9, 1e-6);
    CHECK (c.index (ty) == 0 || c.index (ty) == 2);   // step curve: nearest corner wins at the seam

    c.setHostPosition (0.0f, 0.0f); run (c, 0.05);
    CHECK (c.index (ty) == 0);
    const uint32_t before = c.discreteChangeCount (ty);
    c.setHostPosition (1.0f, 0.0f); run (c, 0.05);
    CHECK_NEAR (c.plain (a), 100.0, 0.5);
    CHECK (c.index (ty) == 2);
    CHECK (c.discreteChangeCount (ty) != before);

    // Ease curve: a quarter of the way across moves less than linear.
    c.state().curve[size_t (a)] = MorphCurve::Ease; c.commit();
    c.setHostPosition (0.25f, 0.0f); run (c, 0.05);
    CHECK (c.plain (a) < 25.0f - 1.0f);
}

static void testRoutes()
{
    std::printf ("routes, stacking, mod of mod, depth morph\n");
    VectorCore c;
    const int p = c.addParam (ParamSpec::make ("p", "p", 0, 1, 0.5f));
    c.initState();
    c.state().puck.glideMs = 0.0f; c.commit();
    c.prepare (48000, 256);
    c.setHostPosition (0.0f, 0.0f);

    // Two macros stack additively.
    const int r1 = c.addRoute (SrcMacro1, RouteTarget::Param, p, 0.2f, false);
    const int r2 = c.addRoute (SrcMacro1 + 1, RouteTarget::Param, p, 0.1f, false);
    c.setMacro (0, 1.0f); c.setMacro (1, 1.0f); run (c, 0.01);
    CHECK_NEAR (c.value (p), 0.8, 1e-5);

    // Mod of mod: macro 3 adds to route 1's depth.
    c.addRoute (SrcMacro1 + 2, RouteTarget::RouteDepth, r1, 0.1f, false);
    c.setMacro (2, 1.0f); run (c, 0.01);
    CHECK_NEAR (c.value (p), 0.9, 1e-5);
    c.setMacro (2, 0.0f); run (c, 0.01);
    CHECK_NEAR (c.value (p), 0.8, 1e-5);

    // Clamping keeps the result in range.
    c.setRouteDepth (0, r2, 1.0f); run (c, 0.01);
    CHECK_NEAR (c.value (p), 1.0, 1e-6);

    // Route depth morphs: 0 at node 0, 0.4 at node 1 -> 0.2 halfway.
    c.removeRoute (r2);
    for (int n = 0; n < 4; ++n) c.setRouteDepth (n, r1, 0.0f);
    c.setRouteDepth (1, r1, 0.4f);
    c.setHostPosition (0.5f, 0.0f); run (c, 0.02);
    CHECK_NEAR (c.value (p), 0.7, 1e-4);

    // Removing a route also removes routes that modulated its depth.
    c.removeRoute (r1);
    int enabled = 0; for (auto& rt : c.state().routes) enabled += rt.enabled;
    CHECK (enabled == 0);
}

static void testModOfModRate()
{
    std::printf ("routing to a source setting (LFO rate)\n");
    VectorCore c;
    c.initState();
    auto& s = c.state();
    const int rate = c.lfoIdx[0].rate, sync = c.lfoIdx[0].sync;
    for (int n = 0; n < 4; ++n) { s.values[size_t (n)][size_t (sync)] = 0.0f; s.values[size_t (n)][size_t (rate)] = c.spec (rate).toNormalized (1.0f); }
    c.commit();
    c.addRoute (SrcMacro1, RouteTarget::Param, rate, 0.3f, false);
    c.prepare (48000, 256);
    c.setMacro (0, 1.0f); run (c, 0.02);
    CHECK (c.plain (rate) > 2.0f);   // rate pushed up by the macro
}

static void testLfoSync()
{
    std::printf ("LFO sync to host\n");
    VectorCore c;
    auto& s = c.state();
    for (int n = 0; n < 4; ++n)
    {
        s.values[size_t (n)][size_t (c.lfoIdx[0].shape)] = 0.0f;   // sine (0.5 - 0.5cos)
        s.values[size_t (n)][size_t (c.lfoIdx[0].div)] = c.spec (c.lfoIdx[0].div).toNormalized (7.0f);  // 1/4
    }
    c.commit();
    c.prepare (48000, 256);
    static float silence[32] {}; const float* ch[1] = { silence };
    auto at = [&] (double ppq) { c.beginBlock (playing (ppq)); c.tick (ch, 1, 0, 1); c.tick (ch, 1, 0, 1); c.endBlock(); return c.sourceValue (SrcLfo1); };
    CHECK_NEAR (at (0.0), 0.0, 1e-3);
    CHECK_NEAR (at (10.5), 1.0, 1e-3);    // half a cycle of a 1/4 LFO
    CHECK_NEAR (at (3.25), 0.5, 1e-3);
}

static void testSteps()
{
    std::printf ("step lanes: chance, polymeter, envelope\n");
    StepLane lane; lane.reset (1);
    StepLaneData d;
    for (auto& st : d.steps) { st.level = 1.0f; st.chance = 1.0f; st.attack = 0.0f; st.release = 0.0f; }
    d.steps[1].chance = 0.0f;
    StepSettings ss { 13, 3, 0.0f };   // 1/16 steps, length 3
    Transport t = playing();
    const double step = 0.25;
    CHECK_NEAR (lane.tick (ss, d, t, step * 0.5, 0.001), 1.0, 1e-3);
    CHECK_NEAR (lane.tick (ss, d, t, step * 1.5, 0.001), 0.0, 1e-6);    // chance 0
    CHECK_NEAR (lane.tick (ss, d, t, step * 4.5, 0.001), 0.0, 1e-6);    // step 4 wraps to index 1 (length 3)
    CHECK (lane.currentStep (ss) == 1);
}

static void testFollower()
{
    std::printf ("follower and transients\n");
    Follower f; f.prepare (48000);
    FollowerSettings fs; fs.attackMs = 1; fs.releaseMs = 50;
    std::vector<float> x (48000);
    for (size_t i = 0; i < x.size(); ++i) x[i] = 0.5f * std::sin (6.2831853f * 440.0f * float (i) / 48000.0f);
    int fired = 0;
    for (size_t i = 0; i < x.size(); i += 32) fired += f.process (fs, x.data() + i, 32) ? 1 : 0;
    CHECK_NEAR (f.level(), (20.0 * std::log10 (0.5) + 60.0) / 60.0, 0.04);
    CHECK (fired <= 1);   // a steady tone is not a stream of transients

    Follower g; g.prepare (48000);
    std::vector<float> hits (48000, 0.0f);
    for (int h = 0; h < 4; ++h) for (int i = 0; i < 400; ++i) hits[size_t (h * 12000 + i)] = 0.8f * std::exp (-float (i) / 80.0f);
    int count = 0;
    for (size_t i = 0; i < hits.size(); i += 32) count += g.process (fs, hits.data() + i, 32) ? 1 : 0;
    CHECK (count == 4);
}

static void testPuckMotion()
{
    std::printf ("puck motion modes\n");
    VectorCore c;
    auto& s = c.state();
    s.puck.motion = PuckMotion::Orbit; s.puck.orbitRadiusX = s.puck.orbitRadiusY = 0.2f; s.puck.glideMs = 0.0f;
    c.commit(); c.prepare (48000, 256);
    c.setHostPosition (0.5f, 0.5f);
    double ppq = 0.0; run (c, 0.37, 48000, 120, &ppq);
    const float dx = c.puckX() - 0.5f, dy = c.puckY() - 0.5f;
    CHECK_NEAR (std::sqrt (dx * dx + dy * dy), 0.2, 1e-3);

    s.puck.motion = PuckMotion::Physics; c.commit();
    c.setHostPosition (0.2f, 0.7f); run (c, 3.0);
    CHECK_NEAR (c.puckX(), 0.2, 0.01);
    CHECK_NEAR (c.puckY(), 0.7, 0.01);

    s.puck.motion = PuckMotion::AutoPilot; s.puck.autopilotLength = 2;
    s.puck.autopilotNodes[0] = 0; s.puck.autopilotNodes[1] = 3; s.puck.autopilotDivision = 7; s.puck.autopilotGlide = 0.5f;
    c.commit();
    Transport t = playing (1.9); c.beginBlock (t);   // late in step 1 (node 3 = top-right)
    static float z[32] {}; const float* ch[1] = { z };
    c.tick (ch, 1, 0, 32); c.endBlock();
    CHECK_NEAR (c.puckX(), 1.0, 1e-4); CHECK_NEAR (c.puckY(), 1.0, 1e-4);

    s.puck.motion = PuckMotion::PathPlay; s.puck.pathLength = 4; s.puck.pathBeats = 4.0f;
    const float px[4] = { 0.1f, 0.9f, 0.9f, 0.1f }, py[4] = { 0.1f, 0.1f, 0.9f, 0.9f };
    for (int i = 0; i < 4; ++i) { s.puck.pathX[size_t (i)] = px[i]; s.puck.pathY[size_t (i)] = py[i]; }
    c.commit();
    c.beginBlock (playing (1.5)); c.tick (ch, 1, 0, 32); c.endBlock();   // halfway between points 1 and 2
    CHECK_NEAR (c.puckX(), 0.9, 1e-3); CHECK_NEAR (c.puckY(), 0.5, 1e-3);
}

static void testSerialization()
{
    std::printf ("save / load\n");
    vcdsp::TestEngine e; e.loadDemoPatch();
    auto& v = e.vector();
    v.state().mode = MorphMode::Constellation; v.state().numNodes = 7; v.state().puck.motion = PuckMotion::Orbit; v.commit();
    const std::string text = v.serialize();

    vcdsp::TestEngine e2;
    CHECK (e2.vector().deserialize (text));
    const auto& a = v.state(); const auto& b = e2.vector().state();
    CHECK (b.mode == MorphMode::Constellation && b.numNodes == 7 && b.puck.motion == PuckMotion::Orbit);
    bool same = true;
    for (int n = 0; n < kMaxNodes; ++n)
        for (int p = 0; p < v.numParams(); ++p) same &= std::fabs (a.values[size_t (n)][size_t (p)] - b.values[size_t (n)][size_t (p)]) < 1e-6f;
    CHECK (same);
    int ra = 0, rb = 0; for (int r = 0; r < kMaxRoutes; ++r) { ra += a.routes[size_t (r)].enabled; rb += b.routes[size_t (r)].enabled; }
    CHECK (ra == rb && ra == 4);
    CHECK (e2.vector().serialize() == text);
    CHECK (! e2.vector().deserialize ("garbage"));
}

static void testTripleBuffer()
{
    std::printf ("triple buffer\n");
    TripleBuffer<int> tb;
    CHECK (! tb.acquire());
    tb.writeSlot() = 1; tb.publish();
    tb.writeSlot() = 2; tb.publish();
    CHECK (tb.acquire()); CHECK (tb.readSlot() == 2);
    CHECK (! tb.acquire()); CHECK (tb.readSlot() == 2);
}

static void testEngineRender()
{
    std::printf ("engine render: finite output, corners differ, no audio-thread allocation\n");
    vcdsp::TestEngine e; e.loadDemoPatch();
    e.vector().state().puck.glideMs = 0.0f; e.vector().commit();
    const double sr = 48000; e.prepare (sr, 512);

    // Noise + clicks test signal.
    Rng rng; rng.seed (7);
    auto renderAt = [&] (float x, float y, double& hfEnergy, double& total, bool& finite)
    {
        e.vector().setHostPosition (x, y);
        std::vector<float> L (512), R (512);
        float* io[2] = { L.data(), R.data() };
        hfEnergy = total = 0; finite = true;
        double ppq = 0; float prev = 0;
        for (int b = 0; b < 200; ++b)
        {
            for (int i = 0; i < 512; ++i) { L[size_t (i)] = R[size_t (i)] = (rng.uniform() * 2.0f - 1.0f) * 0.3f; }
            e.process (io, 2, 512, nullptr, 0, playing (ppq));
            for (int i = 0; i < 512; ++i)
            {
                finite &= std::isfinite (L[size_t (i)]);
                const float d = L[size_t (i)] - prev; prev = L[size_t (i)];
                if (b > 50) { hfEnergy += double (d) * d; total += double (L[size_t (i)]) * L[size_t (i)]; }
            }
            ppq += 512 / sr * 2.0;
        }
    };
    double hf0, t0, hf1, t1; bool f0, f1;
    gAllocs = 0; gCounting = true;
    renderAt (0.0f, 0.0f, hf0, t0, f0);
    renderAt (1.0f, 0.0f, hf1, t1, f1);
    gCounting = false;
    CHECK (f0 && f1);
    CHECK (t0 > 0.0 && t1 > 0.0);
    CHECK (hf1 / t1 < 0.25 * (hf0 / t0));   // the dark corner really is darker
    // Allocation count includes the test's own std::vectors (2 per render); the engine adds none.
    CHECK (gAllocs.load() <= 4);

    // Worst corner (resonant band-pass + hard drive + 80% feedback) with every
    // macro and the follower pushing: output must stay under the safety ceiling.
    for (int m = 0; m < kNumMacros; ++m) e.vector().setMacro (m, 1.0f);
    e.vector().setHostPosition (1.0f, 1.0f);
    std::vector<float> L (512), R (512); float* io[2] = { L.data(), R.data() };
    float peak = 0.0f; double ppq = 0;
    for (int b = 0; b < 400; ++b)
    {
        for (int i = 0; i < 512; ++i) L[size_t (i)] = R[size_t (i)] = (i % 64 == 0) ? 1.0f : (rng.uniform() - 0.5f) * 0.8f;
        e.process (io, 2, 512, nullptr, 0, playing (ppq)); ppq += 512 / sr * 2.0;
        for (int i = 0; i < 512; ++i) peak = std::fmax (peak, std::fmax (std::fabs (L[size_t (i)]), std::fabs (R[size_t (i)])));
    }
    CHECK (peak <= 0.9771f);
}

static void testMsegAddOns()
{
    std::printf ("MSEG humanize, random shapes, shape files\n");
    MsegShape sq; sq.numPoints = 2; sq.points[0] = { 0.0f, 0.5f, 0.0f }; sq.points[1] = { 1.0f, 0.5f, 0.0f };
    Mseg m; m.reset (3);
    Transport t = playing();
    MsegSettings ms; ms.synced = true; ms.division = 7;   // 1 beat per cycle
    // Without humanize every cycle is identical.
    CHECK_NEAR (m.tick (ms, sq, t, 0.25, 0.001), 0.5, 1e-6);
    CHECK_NEAR (m.tick (ms, sq, t, 1.25, 0.001), 0.5, 1e-6);
    // With humanize, cycles differ but stay within +/- amount/2 and in range.
    ms.humanize = 0.6f;
    float a = m.tick (ms, sq, t, 2.25, 0.001), b = m.tick (ms, sq, t, 3.25, 0.001), c = m.tick (ms, sq, t, 3.25, 0.001);
    CHECK (std::fabs (a - b) > 1e-4);
    CHECK (std::fabs (a - 0.5f) <= 0.3001f && std::fabs (b - 0.5f) <= 0.3001f);
    CHECK_NEAR (b, c, 1e-6);   // same cycle and position: same variation (drawn once per cycle)

    VectorCore core;
    core.randomizeMseg (2, 1234, 7, 0.5f);
    const auto& shape = core.state().msegs[2];
    CHECK (shape.numPoints == 7);
    bool sorted = shape.points[0].x == 0.0f && shape.points[6].x == 1.0f, inRange = true;
    for (int i = 1; i < 7; ++i) sorted &= shape.points[size_t (i)].x >= shape.points[size_t (i - 1)].x;
    for (int i = 0; i < 7; ++i) inRange &= shape.points[size_t (i)].y >= 0.0f && shape.points[size_t (i)].y <= 1.0f;
    CHECK (sorted && inRange);
    CHECK_NEAR (shape.points[0].y, shape.points[6].y, 1e-6);   // loops seamlessly

    MsegShape back;
    CHECK (VectorCore::shapeFromText (VectorCore::shapeToText (shape), back));
    bool same = back.numPoints == shape.numPoints;
    for (int i = 0; i < shape.numPoints; ++i)
        same &= std::fabs (back.points[size_t (i)].x - shape.points[size_t (i)].x) < 1e-6f && std::fabs (back.points[size_t (i)].y - shape.points[size_t (i)].y) < 1e-6f;
    CHECK (same);
    CHECK (! VectorCore::shapeFromText ("VCSHAPE 1 99", back));
    CHECK (! VectorCore::shapeFromText ("nope", back));
}

static void testPresetHolds()
{
    std::printf ("preset holds\n");
    vcdsp::TestEngine e;
    auto& v = e.vector();
    const int mix = e.paramIds().mix, cut = e.paramIds().cutoff, gain = e.paramIds().gain;
    v.setValue (0, mix, 0.3f);                 // mix is morph-locked: writes the locked value
    v.setValue (0, cut, 0.2f);
    v.setValue (0, gain, 0.4f);
    const std::string preset = v.serialize();

    v.setValue (0, mix, 0.9f); v.setValue (0, cut, 0.8f); v.setValue (0, gain, 0.7f);
    v.setPresetHold (mix, true);
    CHECK (v.loadPreset (preset));
    CHECK_NEAR (v.state().locked[size_t (mix)], 0.9, 1e-6);        // held
    CHECK_NEAR (v.state().values[0][size_t (cut)], 0.2, 1e-6);     // loaded
    CHECK_NEAR (v.state().values[0][size_t (gain)], 0.4, 1e-6);
    CHECK (v.state().presetHold[size_t (mix)] == 1);               // holds stay after a preset load

    // A session restore is exact: holds are saved and restored, values are not protected.
    const std::string session = v.serialize();
    vcdsp::TestEngine e2;
    CHECK (e2.vector().deserialize (session));
    CHECK (e2.vector().state().presetHold[size_t (mix)] == 1);
    CHECK_NEAR (e2.vector().state().locked[size_t (mix)], 0.9, 1e-6);
}

static void testGainAndMeters()
{
    std::printf ("input/output gain, meters, help text\n");
    vcdsp::TestEngine e;
    auto& v = e.vector();
    const auto& ids = e.paramIds();
    v.setValue (0, ids.inGain, v.spec (ids.inGain).toNormalized (-6.0206f));    // x0.5
    v.setValue (0, ids.outGain, v.spec (ids.outGain).toNormalized (-6.0206f));  // x0.5
    e.prepare (48000, 256);
    std::vector<float> L (256, 0.5f), R (256, 0.5f); float* io[2] = { L.data(), R.data() };
    for (int b = 0; b < 50; ++b) { std::fill (L.begin(), L.end(), 0.5f); std::fill (R.begin(), R.end(), 0.5f); e.process (io, 2, 256, nullptr, 0, playing()); }
    CHECK_NEAR (L[255], 0.125, 0.01);                 // 0.5 * 0.5 in, clean corner, * 0.5 out
    CHECK_NEAR (e.meters().inPeak.exchange (0.0f), 0.25, 0.01);
    CHECK (! e.meters().limiting.exchange (false));
    CHECK (! e.meters().inputClipped.exchange (false));

    v.setValue (0, ids.outGain, v.spec (ids.outGain).toNormalized (24.0f));
    for (int b = 0; b < 50; ++b) { std::fill (L.begin(), L.end(), 1.5f); std::fill (R.begin(), R.end(), 1.5f); e.process (io, 2, 256, nullptr, 0, playing()); }
    CHECK (e.meters().limiting.exchange (false));
    CHECK (e.meters().inputClipped.exchange (false));
    CHECK (e.meters().outPeak.exchange (0.0f) <= 0.9771f);

    int missing = 0;
    for (int p = 0; p < v.numParams(); ++p) missing += (v.spec (p).help == nullptr || v.spec (p).help[0] == 0) ? 1 : 0;
    CHECK (missing == 0);   // every setting explains itself in help mode
}

static void testGears()
{
    std::printf ("gear-linked LFOs and scales\n");
    VectorCore c;
    auto& s = c.state();
    auto setAll = [&] (int p, float plain) { for (int n = 0; n < 4; ++n) s.values[size_t (n)][size_t (p)] = c.spec (p).toNormalized (plain); };
    setAll (c.lfoIdx[0].gear, 1); setAll (c.lfoIdx[1].gear, 1);
    setAll (c.lfoIdx[0].ratio, 5);    // 1:1
    setAll (c.lfoIdx[1].ratio, 11);   // 2:1
    setAll (c.gearIdx.division, 2);   // master = 1 bar (4 beats)
    c.commit(); c.prepare (48000, 256);
    static float z[32] {}; const float* ch[1] = { z };
    auto at = [&] (double ppq) { c.beginBlock (playing (ppq)); c.tick (ch, 1, 0, 1); c.endBlock(); };
    at (1.0);   // a quarter of the master cycle
    CHECK_NEAR (c.sourceValue (SrcLfo1), 0.5, 1e-3);   // sine at phase 0.25
    CHECK_NEAR (c.sourceValue (SrcLfo2), 1.0, 1e-3);   // twice as fast: phase 0.5

    // Changing the gear speed while playing crossfades: no jump between ticks.
    double ppq = 0.3; float prev = 0.0f, worst = 0.0f;
    for (int i = 0; i < 4000; ++i)
    {
        if (i == 2000) { setAll (c.gearIdx.scale, 7); c.commit(); }   // x1 -> x3
        c.beginBlock (playing (ppq)); c.tick (ch, 1, 0, 32); c.endBlock();
        const float v = c.sourceValue (SrcLfo1);
        if (i > 0) worst = std::fmax (worst, std::fabs (v - prev));
        prev = v; ppq += 32.0 / 48000.0 * 2.0;
    }
    CHECK (worst < 0.02f);   // largest step between 0.67 ms ticks

    CHECK (scaleStepsToSemitones (int (Scale::Minor), 2) == 3);
    CHECK (scaleStepsToSemitones (int (Scale::MinorPentatonic), -1) == -2);
    CHECK (scaleStepsToSemitones (int (Scale::Chromatic), 7) == 7);
}

int main()
{
    testParams();
    testCornerWeights();
    testConstellationWeights();
    testMorphAndLocks();
    testRoutes();
    testModOfModRate();
    testLfoSync();
    testSteps();
    testFollower();
    testPuckMotion();
    testSerialization();
    testTripleBuffer();
    testEngineRender();
    testMsegAddOns();
    testPresetHolds();
    testGainAndMeters();
    testGears();
    std::printf ("\n%d checks, %d failures\n", gChecks, gFailures);
    return gFailures == 0 ? 0 : 1;
}
