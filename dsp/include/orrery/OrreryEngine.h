// ORRERY: rhythmic modulation processor on Vector Core. Framework-free, so the
// JUCE plugin, the tests and the offline renderer all run this exact code.
//
// 3 lanes x 4 slots. Routing blends continuously: 0 = lanes in parallel,
// 0.5 = cross-fed (each lane also hears the previous one), 1 = in series.
#pragma once

#include "orrery/OrreryModules.h"
#include "vc/VectorCore.h"
#include "vcdsp/TestDsp.h"
#include <atomic>
#include <cstdio>
#include <memory>

namespace orrery
{
    constexpr int kLanes = 3, kSlots = 4;

    using Meters = vcdsp::Meters;

    class Slot
    {
    public:
        int typeParam = -1, mixParam = -1;
        std::array<int, kSlotParams> params {};

        void prepare (float sr, double bpm, const EchoPitch* pitch)
        {
            modules[0].reset();
            modules[size_t (ModuleType::Chorus)]   = std::make_unique<Chorus>();
            modules[size_t (ModuleType::Phaser)]   = std::make_unique<Phaser>();
            modules[size_t (ModuleType::Shifter)]  = std::make_unique<Shifter>();
            modules[size_t (ModuleType::Filter)]   = std::make_unique<Filter>();
            modules[size_t (ModuleType::Tremolo)]  = std::make_unique<Tremolo>();
            modules[size_t (ModuleType::Width)]    = std::make_unique<Width>();
            modules[size_t (ModuleType::Ensemble)] = std::make_unique<Ensemble>();
            auto bbd = std::make_unique<BbdDelay>(); bbd->setPitch (pitch); bbdPtr = bbd.get();
            modules[size_t (ModuleType::BbdDelay)] = std::move (bbd);
            for (int t = 1; t < kNumModuleTypes; ++t) { modules[size_t (t)]->prepare (sr, bpm); modules[size_t (t)]->reset(); }
            cur = prev = 0; fade = 1.0f; mixRamp.reset (0.0f);
        }

        // Once per control tick.
        void update (const vc::VectorCore& core, double bpm, int n, float sr) noexcept
        {
            const int type = core.index (typeParam);
            if (type != cur)
            {
                prev = cur; cur = type; fade = 0.0f;
                if (cur > 0) modules[size_t (cur)]->reset();   // fresh state for the incoming module
                // Run the incoming module silently first, so delay-based modules
                // have filled their buffers before they are heard.
                primeLeft = cur > 0 ? int (0.05f * sr) : 0;
            }
            float p[kSlotParams];
            for (int i = 0; i < kSlotParams; ++i) p[i] = core.value (params[size_t (i)]);
            if (cur > 0) modules[size_t (cur)]->setParams (p, bpm);
            if (fade < 1.0f && prev > 0) modules[size_t (prev)]->setParams (p, bpm);
            mixRamp.setTarget (core.plain (mixParam), n);
            fadeStep = 1.0f / (0.03f * sr);   // 30 ms between module types
        }

        bool active() const noexcept { return cur > 0 || fade < 1.0f; }

        inline void process (float& l, float& r) noexcept
        {
            const float mix = mixRamp.next();
            float yl = l, yr = r;
            if (cur > 0) modules[size_t (cur)]->process (yl, yr);
            if (fade < 1.0f)
            {
                float pl = l, pr = r;
                if (prev > 0) modules[size_t (prev)]->process (pl, pr);
                yl = pl + (yl - pl) * fade; yr = pr + (yr - pr) * fade;
                if (primeLeft > 0) --primeLeft;
                else fade = std::min (1.0f, fade + fadeStep);
            }
            l += (yl - l) * mix;
            r += (yr - r) * mix;
        }

        BbdDelay* bbd() noexcept { return bbdPtr; }
        int type() const noexcept { return cur; }

    private:
        std::array<std::unique_ptr<Module>, kNumModuleTypes> modules {};
        BbdDelay* bbdPtr = nullptr;
        int cur = 0, prev = 0, primeLeft = 0;
        float fade = 1.0f, fadeStep = 0.001f;
        vcdsp::Ramp mixRamp;
    };

    class OrreryEngine
    {
    public:
        struct Ids
        {
            int laneLevel[kLanes], lanePan[kLanes];
            int routing, masterHp, masterLp, comp, mix, inGain, outGain;
            int scale, seqLength, seq[8];
        };

        OrreryEngine() : core (std::make_unique<vc::VectorCore>())
        {
            using vc::ParamSpec;
            auto& c = *core;
            auto add = [&c] (ParamSpec s, const char* help) { const int i = c.addParam (s); c.setHelp (i, help); return i; };
            char id[vc::kMaxNameLength], name[vc::kMaxNameLength];

            for (int l = 0; l < kLanes; ++l)
                for (int s = 0; s < kSlots; ++s)
                {
                    auto& slot = lanes[size_t (l)][size_t (s)];
                    std::snprintf (id, sizeof id, "l%ds%d.type", l + 1, s + 1); std::snprintf (name, sizeof name, "Lane %d slot %d type", l + 1, s + 1);
                    slot.typeParam = add (ParamSpec::make (id, name, 0, kNumModuleTypes - 1, 0, 1, kNumModuleTypes),
                                          "Which effect sits in this slot. Changing it crossfades over 30 ms, so it can be morphed.");
                    for (int k = 0; k < kSlotParams; ++k)
                    {
                        std::snprintf (id, sizeof id, "l%ds%d.p%d", l + 1, s + 1, k + 1);
                        std::snprintf (name, sizeof name, "L%d S%d setting %d", l + 1, s + 1, k + 1);
                        slot.params[size_t (k)] = add (ParamSpec::make (id, name, 0, 1, 0.5f), "Module setting: its meaning depends on the effect in the slot.");
                    }
                    std::snprintf (id, sizeof id, "l%ds%d.mix", l + 1, s + 1); std::snprintf (name, sizeof name, "L%d S%d mix", l + 1, s + 1);
                    slot.mixParam = add (ParamSpec::make (id, name, 0, 1, 1.0f), "Blend of this slot's effect with what comes into the slot.");
                }
            for (int l = 0; l < kLanes; ++l)
            {
                std::snprintf (id, sizeof id, "lane%d.level", l + 1); std::snprintf (name, sizeof name, "Lane %d level", l + 1);
                ids.laneLevel[l] = add (ParamSpec::make (id, name, -24.0f, 6.0f, 0.0f), "Output level of this lane.");
                std::snprintf (id, sizeof id, "lane%d.pan", l + 1); std::snprintf (name, sizeof name, "Lane %d pan", l + 1);
                ids.lanePan[l] = add (ParamSpec::make (id, name, -1.0f, 1.0f, 0.0f), "Stereo position of this lane.");
            }
            ids.routing  = add (ParamSpec::make ("route", "Routing", 0, 1, 0.0f),
                                "0: lanes in parallel. 0.5: cross-fed, each lane also hears the one before. 1: lanes in series.");
            ids.masterHp = add (ParamSpec::make ("m.hp", "Master high-pass", 20.0f, 1000.0f, 20.0f, ParamSpec::skewForMidpoint (20.0f, 1000.0f, 120.0f)),
                                "High-pass on the processed signal, before the glue compressor.");
            ids.masterLp = add (ParamSpec::make ("m.lp", "Master low-pass", 1000.0f, 20000.0f, 20000.0f, ParamSpec::skewForMidpoint (1000.0f, 20000.0f, 6000.0f)),
                                "Low-pass on the processed signal, before the glue compressor.");
            ids.comp     = add (ParamSpec::make ("m.comp", "Glue", 0, 1, 0.2f), "Gentle compression that holds the lanes together, with automatic make-up gain.");
            auto global = [] (ParamSpec s) { s.defaultLocked = true; return s; };
            ids.mix      = add (global (ParamSpec::make ("mix", "Dry/wet", 0, 1, 1.0f)), "Balance of the processed and the original signal. Locked out of morphing by default.");
            ids.inGain   = add (global (ParamSpec::make ("ingain", "Input gain", -24.0f, 24.0f, 0.0f)), "Level into ORRERY. The follower hears the signal after this.");
            ids.outGain  = add (global (ParamSpec::make ("outgain", "Output gain", -24.0f, 24.0f, 0.0f)), "Level out of ORRERY, before the safety limiter.");
            ids.scale    = add (ParamSpec::make ("scale", "Scale", 0, vc::kNumScales - 1, int (vc::Scale::MinorPentatonic), 1, vc::kNumScales),
                                "Scale for echo pitch. Steps count scale degrees: in a chord, 1 step is the next chord note.");
            ids.seqLength = add (ParamSpec::make ("seq.len", "Echo pitch length", 1, 8, 4, 1, 8), "How many steps the echo pitch sequence has before it repeats.");
            for (int i = 0; i < 8; ++i)
            {
                std::snprintf (id, sizeof id, "seq%d", i + 1); std::snprintf (name, sizeof name, "Echo pitch %d", i + 1);
                ids.seq[i] = add (ParamSpec::make (id, name, -7, 7, 0, 1, 15), "Pitch of this echo, in scale steps from the original. 0 is unchanged.");
            }
            c.initState();
        }

        vc::VectorCore& vector() noexcept { return *core; }
        const Ids& paramIds() const noexcept { return ids; }
        Slot& slot (int lane, int s) noexcept { return lanes[size_t (lane)][size_t (s)]; }
        Meters& meters() noexcept { return meterState; }

        void prepare (double sampleRate, int maxBlock)
        {
            sr = float (sampleRate);
            core->prepare (sampleRate, maxBlock);
            for (auto& lane : lanes) for (auto& s : lane) s.prepare (sr, 120.0, &pitch);
            for (auto& f : masterHp) f.reset();
            for (auto& f : masterLp) f.reset();
            limiter.prepare (sampleRate);
            compEnv = 0.0f;
            inR.reset (gainOf (ids.inGain)); outR.reset (gainOf (ids.outGain)); mixR.reset (core->plain (ids.mix));
            routeR.reset (core->plain (ids.routing));
            for (int l = 0; l < kLanes; ++l) { levelR[l].reset (gainOf (ids.laneLevel[l])); panR[l].reset (core->plain (ids.lanePan[l])); }
        }

        void process (float* const* io, int numChannels, int numSamples, const float* const* sidechain, int sidechainChannels,
                      const vc::Transport& t) noexcept
        {
            auto& c = *core;
            // Input gain first, so the follower hears what the effects hear.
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

            for (int start = 0; start < numSamples; start += vc::kControlBlock)
            {
                const int n = std::min (vc::kControlBlock, numSamples - start);
                c.tick (det, detCh, start, n);

                // Echo pitch sequence (shared by every BBD with Echo pitch on).
                pitch.scale = c.index (ids.scale);
                pitch.length = int (std::lround (c.plain (ids.seqLength)));
                for (int k = 0; k < 8; ++k) pitch.steps[size_t (k)] = int (std::lround (c.plain (ids.seq[k])));

                bool laneOn[kLanes] {};
                for (int l = 0; l < kLanes; ++l)
                    for (auto& s : lanes[size_t (l)]) { s.update (c, t.bpm, n, sr); laneOn[l] |= s.active(); }
                for (int l = 0; l < kLanes; ++l) { levelR[l].setTarget (gainOf (ids.laneLevel[l]), n); panR[l].setTarget (c.plain (ids.lanePan[l]), n); }
                routeR.setTarget (c.plain (ids.routing), n);
                mixR.setTarget (c.plain (ids.mix), n);
                outR.setTarget (gainOf (ids.outGain), n);
                for (int ch = 0; ch < 2; ++ch)
                {
                    masterHp[size_t (ch)].set (c.plain (ids.masterHp), 0.1f, sr);
                    masterLp[size_t (ch)].set (c.plain (ids.masterLp), 0.1f, sr);
                }
                const float compAmount = c.plain (ids.comp);
                int activeLanes = 0; for (bool on : laneOn) activeLanes += on ? 1 : 0;

                for (int i = start; i < start + n; ++i)
                {
                    const float inL = io[0][i], inR_ = io[std::min (1, numChannels - 1)][i];
                    const float route = routeR.next();
                    float prevL = inL, prevR = inR_, sumL = 0.0f, sumR = 0.0f, lastL = inL, lastR = inR_;
                    for (int l = 0; l < kLanes; ++l)
                    {
                        const float lev = levelR[l].next(), pan = panR[l].next();
                        // Lane input: the plugin input, blended toward the previous lane's output by Routing.
                        float x = inL + (prevL - inL) * route, y = inR_ + (prevR - inR_) * route;
                        if (laneOn[l]) for (auto& s : lanes[size_t (l)]) if (s.active()) s.process (x, y);
                        const float gl = lev * std::min (1.0f, 1.0f - pan), gr = lev * std::min (1.0f, 1.0f + pan);
                        x *= gl; y *= gr;
                        if (laneOn[l]) { sumL += x; sumR += y; lastL = x; lastR = y; }
                        prevL = x; prevR = y;
                    }
                    // Parallel: average of the lanes in use. Serial: the last lane's output.
                    const float norm = activeLanes > 0 ? 1.0f / float (activeLanes) : 1.0f;
                    float wl = activeLanes > 0 ? (sumL * norm + (lastL - sumL * norm) * route) : inL;
                    float wr = activeLanes > 0 ? (sumR * norm + (lastR - sumR * norm) * route) : inR_;

                    // Master: HP -> LP -> glue compressor.
                    float a, b, h;
                    masterHp[0].tick (wl, a, b, h); wl = h; masterHp[1].tick (wr, a, b, h); wr = h;
                    masterLp[0].tick (wl, a, b, h); wl = a; masterLp[1].tick (wr, a, b, h); wr = a;
                    if (compAmount > 0.001f)
                    {
                        const float lvl = 0.5f * (wl * wl + wr * wr);
                        compEnv += (lvl - compEnv) * (lvl > compEnv ? 0.002f : 0.00015f);
                        const float db = 10.0f * std::log10 (compEnv + 1e-9f);
                        const float threshold = -6.0f - 24.0f * compAmount, ratio = 1.5f + 2.5f * compAmount;
                        const float over = std::max (0.0f, db - threshold);
                        const float gainDb = -over * (1.0f - 1.0f / ratio) + 6.0f * compAmount * (1.0f - 1.0f / ratio);
                        const float g = std::pow (10.0f, gainDb / 20.0f);
                        wl *= g; wr *= g;
                    }

                    const float mx = mixR.next(), og = outR.next();
                    float out[2] = { (inL + (wl - inL) * mx) * og, (inR_ + (wr - inR_) * mx) * og };
                    for (float& o : out) if (! std::isfinite (o)) o = 0.0f;
                    limiting |= std::max (std::fabs (out[0]), std::fabs (out[1])) > 0.977f;
                    limiter.process (out[0], out[1], 0.977f);
                    outPeak = std::max (outPeak, std::max (std::fabs (out[0]), std::fabs (out[1])));
                    for (int ch = 0; ch < numChannels; ++ch) io[ch][i] = out[ch];
                }
            }
            c.endBlock();

            auto raise = [] (std::atomic<float>& a, float v) { float cur = a.load (std::memory_order_relaxed);
                while (v > cur && ! a.compare_exchange_weak (cur, v, std::memory_order_relaxed)) {} };
            raise (meterState.inPeak, inPeak); raise (meterState.outPeak, outPeak);
            if (inClip) meterState.inputClipped.store (true, std::memory_order_relaxed);
            if (limiting) meterState.limiting.store (true, std::memory_order_relaxed);
        }

        // "Orbit": a demo that shows the gears. X = how fast the gear set turns
        // (half speed at the left, double at the right). Y = intensity.
        void loadDemoPatch()
        {
            auto& v = *core;
            auto set = [&v] (int node, int p, float plain) { v.setValue (node, p, v.spec (p).toNormalized (plain)); };
            auto setAll = [&] (int p, float plain) { for (int n = 0; n < 4; ++n) set (n, p, plain); };
            auto& s11 = slot (0, 0); auto& s12 = slot (0, 1); auto& s21 = slot (1, 0); auto& s31 = slot (2, 0); auto& s32 = slot (2, 1);

            // Lane 1: phaser into chorus.
            setAll (s11.typeParam, float (ModuleType::Phaser));
            setAll (s11.params[0], 0.15f); setAll (s11.params[1], 0.25f); setAll (s11.params[2], 0.45f);
            setAll (s11.params[3], 0.7f);  setAll (s11.params[4], 0.5f);  setAll (s11.params[5], 0.3f);
            setAll (s12.typeParam, float (ModuleType::Chorus));
            setAll (s12.params[0], 0.3f); setAll (s12.params[1], 0.4f); setAll (s12.params[2], 0.55f);
            setAll (s12.params[3], 0.5f); setAll (s12.params[4], 0.35f); setAll (s12.params[5], 0.5f); setAll (s12.mixParam, 0.5f);
            // Lane 2: BBD delay, 1/8 dotted, echoes walking a minor pentatonic.
            setAll (s21.typeParam, float (ModuleType::BbdDelay));
            setAll (s21.params[0], 9.0f / float (vc::kNumDivisions - 1));   // 1/8.
            setAll (s21.params[1], 0.5f); setAll (s21.params[3], 1.0f / 3.0f); setAll (s21.params[4], 0.6f); setAll (s21.params[5], 1.0f);
            set (0, s21.params[2], 0.3f); set (1, s21.params[2], 0.3f); set (2, s21.params[2], 0.62f); set (3, s21.params[2], 0.62f);
            setAll (s21.mixParam, 0.45f);
            const float seq[4] = { 0, 2, 4, 3 };
            for (int k = 0; k < 4; ++k) setAll (ids.seq[k], seq[k]);
            // Lane 3: slow frequency-shift swirl, then auto-pan.
            setAll (s31.typeParam, float (ModuleType::Shifter));
            setAll (s31.params[0], 0.53f); setAll (s31.params[1], 0.35f); setAll (s31.params[2], 0.6f); setAll (s31.params[3], 0.5f); setAll (s31.params[4], 0.6f);
            set (0, s31.mixParam, 0.0f); set (1, s31.mixParam, 0.0f); set (2, s31.mixParam, 0.45f); set (3, s31.mixParam, 0.45f);
            setAll (s32.typeParam, float (ModuleType::Tremolo));
            setAll (s32.params[0], 0.2f); setAll (s32.params[1], 0.5f); setAll (s32.params[3], 1.0f); setAll (s32.params[4], 0.0f);
            setAll (ids.routing, 0.5f);
            setAll (ids.laneLevel[2], -3.0f);

            // Gears: LFO 1 at 1:1, LFO 2 at 3:2, LFO 3 at 5:4 of a one-bar master cycle.
            const int ratios[3] = { 5, 8, 6 };
            for (int i = 0; i < 3; ++i) { setAll (v.lfoIdx[size_t (i)].gear, 1.0f); setAll (v.lfoIdx[size_t (i)].ratio, float (ratios[i])); }
            setAll (v.gearIdx.division, 2.0f);
            // X axis: half speed on the left, double on the right.
            set (0, v.gearIdx.scale, 2.0f); set (2, v.gearIdx.scale, 2.0f); set (1, v.gearIdx.scale, 6.0f); set (3, v.gearIdx.scale, 6.0f);

            // Routes; depths are 0 at the bottom and grow toward the top (Y = intensity).
            auto route = [&] (int src, int dest, float lo, float hi, bool bip)
            {
                const int r = v.addRoute (src, vc::RouteTarget::Param, dest, 0.0f, bip);
                v.setRouteDepth (0, r, lo); v.setRouteDepth (1, r, lo); v.setRouteDepth (2, r, hi); v.setRouteDepth (3, r, hi);
            };
            route (vc::SrcLfo1, s11.params[2], 0.12f, 0.3f, true);    // phaser centre
            route (vc::SrcLfo2, s21.params[1], 0.0f, 0.04f, true);    // BBD offset: pitch swoops
            route (vc::SrcLfo3, s32.params[1], 0.1f, 0.45f, false);   // pan depth
            route (vc::SrcStep1, s21.mixParam, 0.0f, 0.3f, false);    // rhythmic echo sends

            // The puck orbits by default: the effect is already moving when it opens.
            auto& st = v.state();
            st.puck.motion = vc::PuckMotion::Orbit;
            st.puck.orbitRadiusX = st.puck.orbitRadiusY = 0.3f;
            st.puck.orbitDivision = 0;   // 4 bars per lap
            v.commit();
        }

    private:
        float gainOf (int p) const noexcept { return std::pow (10.0f, core->plain (p) / 20.0f); }

        std::unique_ptr<vc::VectorCore> core;
        Ids ids {};
        std::array<std::array<Slot, kSlots>, kLanes> lanes {};
        EchoPitch pitch {};
        std::array<Svf, 2> masterHp {}, masterLp {};
        vcdsp::SafetyLimiter limiter;
        vcdsp::Ramp inR, outR, mixR, routeR, levelR[kLanes], panR[kLanes];
        Meters meterState;
        float sr = 48000.0f, compEnv = 0.0f;
    };
}
