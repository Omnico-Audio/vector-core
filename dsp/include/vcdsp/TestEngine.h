// The complete test-plugin processor, framework-free: Vector Core driving
// gain -> drive -> SVF -> delay. The JUCE plugin and the offline renderer both
// use this class, so what is tested here is what runs in the DAW.
#pragma once

#include "vc/VectorCore.h"
#include "vcdsp/TestDsp.h"
#include <array>
#include <atomic>
#include <memory>

namespace vcdsp
{
    class TestEngine
    {
    public:
        struct Ids { int gain, drive, cutoff, resonance, filterType, delayTime, feedback, delayMix, mix, inGain, outGain; };

        // Live metering for the GUI (written by the audio thread, read and reset by the GUI).
        struct Meters { std::atomic<float> inPeak { 0.0f }, outPeak { 0.0f }; std::atomic<bool> inputClipped { false }, limiting { false }; };

        TestEngine() : core (std::make_unique<vc::VectorCore>())
        {
            using vc::ParamSpec;
            ids.gain       = core->addParam (ParamSpec::make ("gain", "Gain", -24.0f, 12.0f, 0.0f));
            ids.drive      = core->addParam (ParamSpec::make ("drive", "Drive", 0.0f, 1.0f, 0.0f));
            ids.cutoff     = core->addParam (ParamSpec::make ("cutoff", "Cutoff", 20.0f, 20000.0f, 20000.0f, ParamSpec::skewForMidpoint (20.0f, 20000.0f, 1000.0f)));
            ids.resonance  = core->addParam (ParamSpec::make ("reso", "Resonance", 0.0f, 1.0f, 0.1f));
            ids.filterType = core->addParam (ParamSpec::make ("ftype", "Filter type", 0.0f, 2.0f, 0.0f, 1.0f, 3));
            ids.delayTime  = core->addParam (ParamSpec::make ("dtime", "Delay time", 1.0f, 2000.0f, 375.0f, ParamSpec::skewForMidpoint (1.0f, 2000.0f, 250.0f)));
            ids.feedback   = core->addParam (ParamSpec::make ("dfb", "Feedback", 0.0f, 0.95f, 0.35f));
            ids.delayMix   = core->addParam (ParamSpec::make ("dmix", "Delay mix", 0.0f, 1.0f, 0.0f));
            auto global = [] (ParamSpec s) { s.defaultLocked = true; return s; };   // not morphed by default
            ids.mix        = core->addParam (global (ParamSpec::make ("mix", "Dry/wet", 0.0f, 1.0f, 1.0f)));
            ids.inGain     = core->addParam (global (ParamSpec::make ("ingain", "Input gain", -24.0f, 24.0f, 0.0f)));
            ids.outGain    = core->addParam (global (ParamSpec::make ("outgain", "Output gain", -24.0f, 24.0f, 0.0f)));

            auto help = [this] (int p, const char* text) { core->setHelp (p, text); };
            help (ids.gain, "Level into the drive and filter.");
            help (ids.drive, "Soft saturation before the filter.");
            help (ids.cutoff, "Filter frequency.");
            help (ids.resonance, "Emphasis at the cutoff. Peaks are tamed so it cannot run away.");
            help (ids.filterType, "Low-pass, band-pass or high-pass. Switching crossfades over 20 ms.");
            help (ids.delayTime, "Echo time. Changes glide like tape.");
            help (ids.feedback, "How many echoes. The loop soft-clips, so high values bloom instead of exploding.");
            help (ids.delayMix, "How much echo is heard. At 0, Delay time and Feedback do nothing.");
            help (ids.mix, "Balance of the processed and the original signal. Locked out of morphing by default.");
            help (ids.inGain, "Level into the plugin. The follower hears the signal after this.");
            help (ids.outGain, "Level out of the plugin, before the safety limiter.");
            core->initState();
        }

        vc::VectorCore& vector() noexcept { return *core; }
        const Ids& paramIds() const noexcept { return ids; }
        Meters& meters() noexcept { return meterState; }

        void prepare (double sampleRate, int maxBlock)
        {
            sr = sampleRate;
            core->prepare (sampleRate, maxBlock);
            svf.prepare (sampleRate);
            delay.prepare (sampleRate, 2.1);
            limiter.prepare (sampleRate);
            const auto& c = *core;
            gainR.reset (dbToGain (c.plain (ids.gain)));
            driveR.reset (c.plain (ids.drive));
            cutR.reset (c.plain (ids.cutoff));
            resR.reset (c.plain (ids.resonance));
            timeR.reset (c.plain (ids.delayTime));
            fbR.reset (c.plain (ids.feedback));
            dmixR.reset (c.plain (ids.delayMix));
            mixR.reset (c.plain (ids.mix));
            inR.reset (dbToGain (c.plain (ids.inGain)));
            outR.reset (dbToGain (c.plain (ids.outGain)));
            typeW = { 0, 0, 0 }; typeW[size_t (c.index (ids.filterType))] = 1.0f;
        }

        // io: numChannels (1 or 2) in-place buffers. sidechain may be null: the
        // follower then listens to the input.
        void process (float* const* io, int numChannels, int numSamples,
                      const float* const* sidechain, int sidechainChannels, const vc::Transport& t) noexcept
        {
            // Input gain first, so the follower hears what the processing hears.
            float inPeak = 0.0f; bool inClip = false;
            {
                const float target = dbToGain (core->plain (ids.inGain));
                inR.setTarget (target, numSamples);
                for (int i = 0; i < numSamples; ++i)
                {
                    const float g = inR.next();
                    for (int ch = 0; ch < numChannels; ++ch)
                    {
                        const float x = io[ch][i];
                        inClip |= std::fabs (x) > 1.0f;
                        io[ch][i] = x * g;
                        inPeak = std::fmax (inPeak, std::fabs (io[ch][i]));
                    }
                }
            }
            float outPeak = 0.0f; bool limiting = false;
            core->beginBlock (t);
            const float* const* det = (sidechain && sidechainChannels > 0) ? sidechain : io;
            const int detCh = (sidechain && sidechainChannels > 0) ? sidechainChannels : numChannels;

            for (int start = 0; start < numSamples; start += vc::kControlBlock)
            {
                const int n = std::min (vc::kControlBlock, numSamples - start);
                core->tick (det, detCh, start, n);
                const auto& c = *core;
                gainR.setTarget (dbToGain (c.plain (ids.gain)), n);
                driveR.setTarget (c.plain (ids.drive), n);
                cutR.setTarget (c.plain (ids.cutoff), n);
                resR.setTarget (c.plain (ids.resonance), n);
                timeR.setTarget (c.plain (ids.delayTime), n);
                fbR.setTarget (c.plain (ids.feedback), n);
                dmixR.setTarget (c.plain (ids.delayMix), n);
                mixR.setTarget (c.plain (ids.mix), n);
                outR.setTarget (dbToGain (c.plain (ids.outGain)), n);
                const int type = c.index (ids.filterType);
                const float xfStep = float (n) / float (sr * 0.02);   // 20 ms type crossfade
                for (int k = 0; k < 3; ++k)
                {
                    const float target = k == type ? 1.0f : 0.0f;
                    typeW[size_t (k)] += std::clamp (target - typeW[size_t (k)], -xfStep, xfStep);
                }

                for (int i = start; i < start + n; ++i)
                {
                    const float g = gainR.next(), dr = driveR.next(), fc = cutR.next(), q = resR.next();
                    const float dt = timeR.next(), fb = fbR.next(), dm = dmixR.next(), mx = mixR.next();
                    float wet[2], dry[2];
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        const float x = io[std::min (ch, numChannels - 1)][i];
                        dry[ch] = x;
                        float y = x * g;
                        if (dr > 0.0001f) { const float k = 1.0f + dr * 12.0f; y = std::tanh (y * k) / std::tanh (k) ; }
                        float lp, bp, hp;
                        svf.process (ch, y, fc, q, lp, bp, hp);
                        wet[ch] = lp * typeW[0] + bp * typeW[1] + hp * typeW[2];
                    }
                    delay.process (wet[0], wet[1], dt, fb, dm);
                    const float og = outR.next();
                    float out[2] = { (dry[0] + (wet[0] - dry[0]) * mx) * og, (dry[1] + (wet[1] - dry[1]) * mx) * og };
                    for (float& o : out) if (! std::isfinite (o)) o = 0.0f;   // never pass NaN/inf to the host
                    limiting |= std::fmax (std::fabs (out[0]), std::fabs (out[1])) > 0.977f;
                    limiter.process (out[0], out[1], 0.977f);                // -0.2 dBFS ceiling
                    outPeak = std::fmax (outPeak, std::fmax (std::fabs (out[0]), std::fabs (out[1])));
                    for (int ch = 0; ch < numChannels; ++ch) io[ch][i] = out[ch];
                }
            }
            core->endBlock();

            // Peak-hold style: keep the highest value until the GUI reads and resets it.
            auto raise = [] (std::atomic<float>& a, float v) { float cur = a.load (std::memory_order_relaxed);
                while (v > cur && ! a.compare_exchange_weak (cur, v, std::memory_order_relaxed)) {} };
            raise (meterState.inPeak, inPeak);
            raise (meterState.outPeak, outPeak);
            if (inClip) meterState.inputClipped.store (true, std::memory_order_relaxed);
            if (limiting) meterState.limiting.store (true, std::memory_order_relaxed);
        }

        // A patch that shows the engine off: four distinct corners, stacked routes,
        // and a macro that scales an LFO route (mod of mod).
        void loadDemoPatch()
        {
            auto& v = *core;
            auto set = [&v] (int node, int p, float plain) { v.setValue (node, p, v.spec (p).toNormalized (plain)); };
            // 0 bottom-left: clean
            // 1 bottom-right: dark resonant drive
            set (1, ids.cutoff, 700.0f); set (1, ids.resonance, 0.65f); set (1, ids.drive, 0.45f);
            // 2 top-left: high-passed dub delay
            set (2, ids.filterType, 2.0f); set (2, ids.cutoff, 350.0f); set (2, ids.delayMix, 0.45f);
            set (2, ids.delayTime, 281.25f); set (2, ids.feedback, 0.7f);
            // 3 top-right: band-pass, short metallic delay, hard drive
            set (3, ids.filterType, 1.0f); set (3, ids.cutoff, 1600.0f); set (3, ids.resonance, 0.85f);
            set (3, ids.drive, 0.8f); set (3, ids.delayMix, 0.35f); set (3, ids.delayTime, 23.0f); set (3, ids.feedback, 0.8f);

            // LFO 1 (1/8 triangle) sweeps cutoff: none at the clean corner, more elsewhere.
            set (0, v.lfoIdx[0].shape, 1.0f); set (1, v.lfoIdx[0].shape, 1.0f); set (2, v.lfoIdx[0].shape, 1.0f); set (3, v.lfoIdx[0].shape, 1.0f);
            for (int n = 0; n < 4; ++n) set (n, v.lfoIdx[0].div, 10.0f);
            const int lfoRoute = v.addRoute (vc::SrcLfo1, vc::RouteTarget::Param, ids.cutoff, 0.0f, true);
            v.setRouteDepth (1, lfoRoute, 0.25f); v.setRouteDepth (2, lfoRoute, 0.15f); v.setRouteDepth (3, lfoRoute, 0.35f);
            // Steps 1 gates the delay send rhythmically at the top corners.
            const int stepRoute = v.addRoute (vc::SrcStep1, vc::RouteTarget::Param, ids.delayMix, 0.0f, false);
            v.setRouteDepth (2, stepRoute, 0.4f); v.setRouteDepth (3, stepRoute, 0.3f);
            // Macro 1 scales the LFO route's depth (mod of mod).
            v.addRoute (vc::SrcMacro1, vc::RouteTarget::RouteDepth, lfoRoute, 0.5f, false);
            // The follower pushes resonance up on loud passages.
            v.addRoute (vc::SrcFollower, vc::RouteTarget::Param, ids.resonance, 0.15f, false);
        }

    private:
        static float dbToGain (float db) noexcept { return std::pow (10.0f, db / 20.0f); }

        std::unique_ptr<vc::VectorCore> core;
        Ids ids {};
        double sr = 48000.0;
        Svf svf;
        Delay delay;
        SafetyLimiter limiter;
        Ramp gainR, driveR, cutR, resR, timeR, fbR, dmixR, mixR, inR, outR;
        Meters meterState;
        std::array<float, 3> typeW {};
    };
}
