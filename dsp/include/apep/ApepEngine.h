// APEP: layered distortion on Vector Core. Framework-free: the plugin, the
// tests and the offline renderer all run this code.
//
// Signal flow:
//   input -> transient/body split -> 3 bands ("veins") per path = up to 6 cells
//   cell: band filters -> (+ tuned feedback) -> drive/bias/AM -> oversampled
//         morphing shaper (ADAA) -> DC block -> refilter -> level, width
//   sum -> mono below -> tilt -> dry/wet -> mastering clipper -> true-peak
//   -> output gain -> safety limiter
#pragma once

#include "apep/ApepDsp.h"
#include "orrery/OrreryModules.h"   // DelayLine, Svf, OnePole, maps
#include "vc/VectorCore.h"
#include "vcdsp/TestDsp.h"
#include <cstdio>
#include <memory>

namespace apep
{
    constexpr int kVeins = 3, kPaths = 2, kCells = kVeins * kPaths;
    enum CellSetting : int
    {
        cHp = 0, cLp, cCurveA, cCurveB, cCurveC, cCurveD, cMorph, cDrive, cBias, cAm, cBiasMod, cModRate, cTrack,
        cFeedback, cTune, cTone, cRefilter, cLevel, cWidth, cCrossSrc, cCrossAmt, cCrossMode, kCellSettings
    };
    enum class GridMode : int { Single = 0, Bands, Full };
    enum class CrossMode : int { Drive = 0, Ring, Duck };
    constexpr const char* kCrossModeNames[3] = { "Push drive", "Ring the bias", "Duck" };
    constexpr const char* kGridModeNames[3] = { "Single band", "3 bands", "3 bands x transient/body" };
    constexpr const char* kPathNames[kPaths] = { "transient", "body" };
    constexpr int kOversampleFactors[5] = { 1, 2, 4, 8, 16 };

    inline int cellIndex (int vein, int path) noexcept { return vein * kPaths + path; }

    struct CellParams { std::array<int, kCellSettings> id {}; };

    // One distortion cell, stereo.
    class Cell
    {
    public:
        void prepare (double fs)
        {
            sr = fs;
            for (auto& d : fbLine) d.prepare (int (fs / 20.0) + 8);   // tuned feedback down to 20 Hz
            for (auto& d : dc) d.setup (fs * 1.0);
            reset();
        }
        void reset()
        {
            for (auto& f : hp) f.reset();
            for (auto& f : lp) f.reset();
            for (auto& f : rhp) f.reset();
            for (auto& f : rlp) f.reset();
            for (auto& s : shaper) s.reset();
            for (auto& o : os) o.reset();
            for (auto& d : dc) d.reset();
            for (auto& d : fbLine) d.reset();
            fbState[0] = fbState[1] = 0.0f; loopRms = 0.0f; env = 0.0f; lastOut[0] = lastOut[1] = 0.0f;
            zcCount = 0; zcSamples = 0; trackedHz = 110.0f; prevSign = false; modPhase = 0.0;
        }

        // Once per control tick: read settings from the core.
        void update (const vc::VectorCore& c, const CellParams& p, int osFactor, int lengthSamples) noexcept
        {
            auto v = [&] (int s) { return c.plain (p.id[size_t (s)]); };
            const float fs = float (sr);
            for (int ch = 0; ch < 2; ++ch)
            {
                hp[ch].set (v (cHp), 0.0f, fs);  lp[ch].set (v (cLp), 0.0f, fs);
                rhp[ch].set (v (cHp), 0.0f, fs); rlp[ch].set (v (cLp), 0.0f, fs);
                tone[ch].set (v (cTone), fs);
            }
            for (int k = 0; k < 4; ++k) curves[k] = c.index (p.id[size_t (cCurveA + k)]);
            morph = v (cMorph);
            driveDb = v (cDrive); bias = v (cBias); am = v (cAm); biasMod = v (cBiasMod);
            modRate = v (cModRate); track = v (cTrack) >= 0.5f;
            feedback = v (cFeedback);
            const float tuneHz = 55.0f * std::exp2 (v (cTune) / 12.0f);   // 0 = A1 (55 Hz)
            fbDelay = std::clamp (fs / tuneHz, 2.0f, float (fbLine[0].capacity() - 4));
            refilter = v (cRefilter) >= 0.5f;
            levelDb = v (cLevel); width = v (cWidth);
            crossSrc = int (std::lround (v (cCrossSrc))) - 1;   // -1 = none
            crossAmt = v (cCrossAmt); crossMode = c.index (p.id[size_t (cCrossMode)]);
            for (auto& o : os) o.setup (osFactor, sr, linearPhase);
            (void) lengthSamples;
        }

        bool active() const noexcept { return levelDb > -47.9f; }
        bool linearPhase = false;   // set by the engine from the latency mode
        void setFullBand (bool on) noexcept { fullBand = on; }   // Single-band grid: ignore the band edges

        // in: this cell's path signal. srcEnv / srcAudio: the cross source's last output.
        inline void process (float inL, float inR, float srcEnv, float srcAudio, float& outL, float& outR) noexcept
        {
            const double fs = sr;
            // Pitch tracker (zero crossings of the band-limited input), for tracked modulation.
            const bool sign = inL + inR > 0.0f;
            if (sign != prevSign) { ++zcCount; prevSign = sign; }
            if (++zcSamples >= int (fs * 0.05))
            {
                const float hz = float (zcCount) * 0.5f / 0.05f;
                if (hz > 30.0f && hz < 5000.0f) trackedHz += (hz - trackedHz) * 0.3f;
                zcCount = 0; zcSamples = 0;
            }
            const double rate = track ? double (trackedHz) * double (modRate) / 100.0 : double (modRate);
            modPhase += rate / fs; modPhase -= std::floor (modPhase);
            const double osc = std::sin (2.0 * 3.141592653589793 * modPhase);

            double drive = std::pow (10.0, double (driveDb) / 20.0);
            double b = double (bias) + double (biasMod) * osc;
            float duck = 1.0f;
            switch ((CrossMode) crossMode)
            {
                case CrossMode::Drive: drive *= 1.0 + double (crossAmt) * double (srcEnv) * 4.0; break;
                case CrossMode::Ring:  b += double (crossAmt) * double (srcAudio) * 2.0; break;
                case CrossMode::Duck:  duck = std::clamp (1.0f - std::fabs (crossAmt) * srcEnv * 2.0f, 0.0f, 1.0f); break;
            }
            drive = std::max (drive, 0.0);
            const double amGain = 1.0 - double (am) * (0.5 + 0.5 * osc);

            float w[4]; morphWeights (morph, w);
            // Loop-gain guard on the tuned feedback.
            const float rms = std::sqrt (loopRms);
            const float fb = feedback * (rms > 0.6f ? 0.6f / rms : 1.0f);

            float out[2];
            const float in[2] = { inL, inR };
            for (int ch = 0; ch < 2; ++ch)
            {
                float lo, bp, hi, x = in[ch];
                if (! fullBand) { hp[ch].tick (x, lo, bp, hi); x = hi; lp[ch].tick (x, lo, bp, hi); x = lo; }
                x += fbState[ch] * fb;

                double buf[Oversampler::kMaxFactor];
                os[ch].upsample (double (x) * drive * amGain + b, buf);
                for (int k = 0; k < os[ch].factor(); ++k) buf[k] = shaper[ch].process (buf[k], curves, w);
                double y = dc[ch].tick (os[ch].downsample (buf));

                float yf = float (y);
                if (refilter && ! fullBand) { rhp[ch].tick (yf, lo, bp, hi); yf = hi; rlp[ch].tick (yf, lo, bp, hi); yf = lo; }

                // Tuned feedback: a comb at the Tune pitch, damped and soft-clipped.
                fbLine[ch].push (yf);
                fbState[ch] = std::tanh (tone[ch].lp (fbLine[ch].read (fbDelay)));
                out[ch] = yf;
            }
            loopRms += (0.5f * (fbState[0] * fbState[0] + fbState[1] * fbState[1]) - loopRms) * 0.001f;

            const float g = std::pow (10.0f, levelDb / 20.0f) * duck;
            float m = 0.5f * (out[0] + out[1]), s = 0.5f * (out[0] - out[1]) * width;
            outL = (m + s) * g; outR = (m - s) * g;
            if (! std::isfinite (outL) || ! std::isfinite (outR)) { outL = outR = 0.0f; reset(); }
            lastOut[0] = outL; lastOut[1] = outR;
            const float a = std::max (std::fabs (outL), std::fabs (outR));
            env = a > env ? a : a + 0.9995f * (env - a);
        }

        float envelope() const noexcept { return std::min (1.0f, env); }
        float audio() const noexcept { return 0.5f * (lastOut[0] + lastOut[1]); }
        int crossSource() const noexcept { return crossSrc; }
        // Current transfer curve, for the GUI: y = f(drive * x + bias) without modulation.
        void curveSnapshot (float* ys, int n) const noexcept
        {
            float w[4]; morphWeights (morph, w);
            const double drive = std::pow (10.0, double (driveDb) / 20.0);
            for (int i = 0; i < n; ++i)
            {
                const double x = -1.0 + 2.0 * double (i) / double (n - 1);
                double y = 0.0;
                for (int k = 0; k < 4; ++k) if (w[k] > 0.0f) y += double (w[k]) * curveF (curves[k], x * drive + double (bias));
                ys[i] = float (y);
            }
        }

    private:
        double sr = 48000.0;
        orrery::Svf hp[2], lp[2], rhp[2], rlp[2];
        orrery::OnePole tone[2];
        orrery::DelayLine fbLine[2];
        AdaaShaper shaper[2];
        Oversampler os[2];
        DcBlocker dc[2];
        int curves[4] { 0, 4, 8, 1 };
        float morph = 0, driveDb = 6, bias = 0, am = 0, biasMod = 0, modRate = 1, feedback = 0, fbDelay = 400, levelDb = 0, width = 1;
        float crossAmt = 0, fbState[2] {}, loopRms = 0, env = 0, lastOut[2] {}, trackedHz = 110;
        int crossSrc = -1, crossMode = 0, zcCount = 0, zcSamples = 0;
        bool track = false, refilter = true, prevSign = false, fullBand = false;
        double modPhase = 0.0;
    };

    class ApepEngine
    {
    public:
        struct Ids
        {
            int gridMode, splitSens, splitLength, monoBelow, tilt, mix, inGain, outGain, oversample, latencyMode;
            int clipDrive, clipKnee, ceiling, truePeak, delta, matchLoudness;
        };

        ApepEngine() : core (std::make_unique<vc::VectorCore>())
        {
            using vc::ParamSpec;
            auto& c = *core;
            auto add = [&c] (ParamSpec s, const char* help) { const int i = c.addParam (s); c.setHelp (i, help); return i; };
            auto hz = [] (float lo, float hi, float mid) { return ParamSpec::skewForMidpoint (lo, hi, mid); };
            char id[vc::kMaxNameLength], name[vc::kMaxNameLength];
            const float defaultHp[kVeins] = { 20.0f, 200.0f, 2500.0f }, defaultLp[kVeins] = { 250.0f, 3000.0f, 20000.0f };

            for (int v = 0; v < kVeins; ++v)
                for (int p = 0; p < kPaths; ++p)
                {
                    auto& cp = cells[size_t (cellIndex (v, p))];
                    auto mk = [&] (int s, const char* key, const char* label, ParamSpec spec, const char* help)
                    {
                        std::snprintf (id, sizeof id, "c%d%c.%s", v + 1, p == 0 ? 't' : 'b', key);
                        std::snprintf (name, sizeof name, "%s %d%c %s", "Cell", v + 1, p == 0 ? 'T' : 'B', label);
                        std::snprintf (spec.id, sizeof spec.id, "%s", id);
                        std::snprintf (spec.name, sizeof spec.name, "%s", name);
                        cp.id[size_t (s)] = add (spec, help);
                    };
                    mk (cHp, "hp", "high-pass", ParamSpec::make ("", "", 20.0f, 20000.0f, defaultHp[v], hz (20, 20000, 1000)),
                        "Low edge of this band. Bands may overlap or leave gaps.");
                    mk (cLp, "lp", "low-pass", ParamSpec::make ("", "", 20.0f, 20000.0f, defaultLp[v], hz (20, 20000, 1000)),
                        "High edge of this band.");
                    const int defaults[4] = { int (Curve::Tube), int (Curve::SineFold), int (Curve::Bitcrush), int (Curve::Tape) };
                    const char* curveKeys[4] = { "ca", "cb", "cc", "cd" };
                    const char* curveLabels[4] = { "curve A", "curve B", "curve C", "curve D" };
                    for (int k = 0; k < 4; ++k)
                        mk (cCurveA + k, curveKeys[k], curveLabels[k], ParamSpec::make ("", "", 0, kNumCurves - 1, float (defaults[k]), 1, kNumCurves),
                            "One of the four transfer curves this cell morphs between.");
                    mk (cMorph, "morph", "morph", ParamSpec::make ("", "", 0, 1, 0), "Blends continuously through curves A, B, C and D.");
                    mk (cDrive, "drive", "drive", ParamSpec::make ("", "", 0.0f, 36.0f, 6.0f), "Gain into the curve, in dB.");
                    mk (cBias, "bias", "bias", ParamSpec::make ("", "", -1.0f, 1.0f, 0.0f), "Offsets the signal on the curve: adds even harmonics and asymmetry.");
                    mk (cAm, "am", "AM", ParamSpec::make ("", "", 0, 1, 0), "Amplitude modulation inside the distortion, at the Mod rate.");
                    mk (cBiasMod, "bmod", "bias mod", ParamSpec::make ("", "", 0, 1, 0),
                        "Moves the bias at the Mod rate. At audio rates this creates sidebands inside the distortion.");
                    mk (cModRate, "mrate", "mod rate", ParamSpec::make ("", "", 0.05f, 2000.0f, 2.0f, hz (0.05f, 2000.0f, 10.0f)),
                        "Speed of AM and bias mod in Hz. With Track on, it is a percentage of the input pitch (100 = in tune).");
                    mk (cTrack, "track", "track pitch", ParamSpec::make ("", "", 0, 1, 0, 1, 2),
                        "On: AM and bias mod follow the input's pitch, so their sidebands stay in tune.");
                    mk (cFeedback, "fb", "feedback", ParamSpec::make ("", "", 0, 0.95f, 0),
                        "Feeds the output back at the Tune pitch: the distortion rings like a tuned resonator. A loop-gain guard holds it.");
                    mk (cTune, "tune", "tune", ParamSpec::make ("", "", 0, 48, 24, 1, 49), "Pitch of the feedback resonance in semitones above A1 (55 Hz).");
                    mk (cTone, "tone", "fb tone", ParamSpec::make ("", "", 200.0f, 18000.0f, 5000.0f, hz (200, 18000, 3000)), "Low-pass inside the feedback loop.");
                    mk (cRefilter, "refilter", "refilter", ParamSpec::make ("", "", 0, 1, 1, 1, 2),
                        "On: applies the band edges again after the distortion, removing harmonics generated outside the band.");
                    mk (cLevel, "level", "level", ParamSpec::make ("", "", -48.0f, 12.0f, 0.0f), "Output level. At -48 dB the cell is off.");
                    mk (cWidth, "width", "width", ParamSpec::make ("", "", 0.0f, 2.0f, 1.0f), "Stereo width of this cell: 0 mono, 1 unchanged, 2 extra wide.");
                    mk (cCrossSrc, "xsrc", "cross source", ParamSpec::make ("", "", 0, kCells, 0, 1, kCells + 1),
                        "Another cell whose output modulates this one. 0 = none.");
                    mk (cCrossAmt, "xamt", "cross amount", ParamSpec::make ("", "", -1.0f, 1.0f, 0.0f), "How strongly the cross source modulates this cell.");
                    mk (cCrossMode, "xmode", "cross mode", ParamSpec::make ("", "", 0, 2, 0, 1, 3),
                        "Push drive: the source's loudness raises drive. Ring the bias: the source's audio modulates the bias. Duck: the source turns this cell down.");
                }

            auto global = [] (ParamSpec s) { s.defaultLocked = true; return s; };
            ids.gridMode = add (ParamSpec::make ("grid", "Grid", 0, 2, 1, 1, 3),
                                "Single band, 3 bands, or 3 bands each split into transient and body (6 cells).");
            ids.splitSens = add (ParamSpec::make ("split.sens", "Split sensitivity", 0, 1, 0.5f), "How much of each hit counts as transient.");
            ids.splitLength = add (ParamSpec::make ("split.len", "Transient length", 5.0f, 200.0f, 40.0f, hz (5, 200, 40)), "How long the transient part lasts, in ms.");
            ids.monoBelow = add (ParamSpec::make ("monobelow", "Mono below", 20.0f, 400.0f, 120.0f, hz (20, 400, 100)),
                                 "Keeps everything below this frequency in mono, so the low end stays solid.");
            ids.tilt = add (ParamSpec::make ("tilt", "Tilt", -6.0f, 6.0f, 0.0f), "Tilts the tone around 800 Hz: negative is darker, positive brighter.");
            ids.mix = add (global (ParamSpec::make ("mix", "Dry/wet", 0, 1, 1)), "Balance of the processed and the original signal.");
            ids.inGain = add (global (ParamSpec::make ("ingain", "Input gain", -24.0f, 24.0f, 0.0f)), "Level into APEP.");
            ids.outGain = add (global (ParamSpec::make ("outgain", "Output gain", -24.0f, 24.0f, 0.0f)), "Level after the clipper, before the safety limiter.");
            ids.oversample = add (global (ParamSpec::make ("os", "Oversampling", 0, 4, 1, 1, 5)),
                                  "1x, 2x, 4x, 8x or 16x. ADAA already removes most aliasing, so 2x suits most work; raise it for extreme settings or final renders.");
            ids.latencyMode = add (global (ParamSpec::make ("latency", "Latency mode", 0, 2, 0, 1, 3)),
                                   "Zero: no added latency, for tracking. Lookahead: 2 ms more so transients are caught early and true peaks are held exactly. "
                                   "Linear phase: lookahead plus linear-phase oversampling filters, so the distortion adds no phase shift (about 6 ms at 48 kHz).");
            ids.clipDrive = add (ParamSpec::make ("clip.drive", "Clipper drive", 0.0f, 18.0f, 0.0f), "Gain into the mastering clipper, in dB.");
            ids.clipKnee = add (ParamSpec::make ("clip.knee", "Clipper knee", 0, 1, 0.5f), "0: hard clip at the ceiling. 1: smooth, tape-like knee.");
            ids.ceiling = add (global (ParamSpec::make ("ceiling", "Ceiling", -12.0f, 0.0f, -0.3f)), "Highest level the clipper lets through, in dBFS.");
            ids.truePeak = add (global (ParamSpec::make ("truepeak", "True peak", 0, 1, 1, 1, 2)),
                                "On: also holds inter-sample peaks under the ceiling, for streaming and mastering.");
            ids.delta = add (global (ParamSpec::make ("delta", "Delta", 0, 1, 0, 1, 2)), "On: hear only what the clipper adds or removes.");
            ids.matchLoudness = add (global (ParamSpec::make ("match", "Match loudness", 0, 1, 0, 1, 2)),
                                     "On: clipper drive no longer raises the level, so you hear tone changes, not loudness changes.");
            c.initState();
        }

        vc::VectorCore& vector() noexcept { return *core; }
        const Ids& paramIds() const noexcept { return ids; }
        const CellParams& cellParams (int cell) const noexcept { return cells[size_t (cell)]; }
        Cell& cell (int i) noexcept { return dsp[size_t (i)]; }
        vcdsp::Meters& meters() noexcept { return meterState; }
        // Latency in samples for the current latency mode (report this to the host).
        int latencySamples() const noexcept { return latency.load(); }

        void prepare (double sampleRate, int maxBlock)
        {
            sr = sampleRate;
            core->prepare (sampleRate, maxBlock);
            for (auto& c : dsp) c.prepare (sampleRate);
            clipper.prepare (sampleRate);
            lookSamples = int (sampleRate * 0.002);
            const int mode = core->index (ids.latencyMode);
            currentOs = std::clamp (core->index (ids.oversample), 0, 4);
            linear = mode == 2;
            clipper.setFactor (kOversampleFactors[currentOs], linear);
            applyLatencyMode (mode >= 1);
            for (auto& d : dryDelay) d.prepare (lookSamples * 3 + 256);   // lookahead + linear-phase filters
            for (auto& d : splitDelay) d.prepare (lookSamples + 8);
            fast = slow = tEnv = 0.0f;
            safety.prepare (sampleRate);
            monoState = 0.0f; tiltLo[0] = tiltLo[1] = 0.0f;
            inR.reset (gain (ids.inGain)); outR.reset (gain (ids.outGain)); mixR.reset (core->plain (ids.mix));
        }

        void process (float* const* io, int numChannels, int numSamples, const float* const* sidechain, int sidechainChannels,
                      const vc::Transport& t) noexcept
        {
            auto& c = *core;
            float inPeak = 0.0f, outPeak = 0.0f; bool inClip = false, limiting = false;
            inR.setTarget (gain (ids.inGain), numSamples);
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
            const float fs = float (sr);

            for (int start = 0; start < numSamples; start += vc::kControlBlock)
            {
                const int n = std::min (vc::kControlBlock, numSamples - start);
                c.tick (det, detCh, start, n);

                const int osIndex = std::clamp (c.index (ids.oversample), 0, 4);
                const int osFactor = kOversampleFactors[osIndex];
                const int mode = c.index (ids.latencyMode);
                const bool look = mode >= 1, lin = mode == 2;
                if (look != lookahead || osIndex != currentOs || lin != linear) { currentOs = osIndex; linear = lin; applyLatencyMode (look); }
                for (auto& cl : dsp) cl.linearPhase = linear;
                // The dry path is delayed to line up with the oversampled cells, so
                // partial dry/wet settings never comb-filter.
                const float dryDelaySamples = float (lookahead ? lookSamples : 0) + float (shaperDelay (osIndex, osFactor, linear));
                clipper.setFactor (osFactor, linear);
                const int grid = c.index (ids.gridMode);
                bool on[kCells];
                for (int k = 0; k < kCells; ++k)
                {
                    dsp[size_t (k)].update (c, cells[size_t (k)], osFactor, n);
                    dsp[size_t (k)].setFullBand (grid == int (GridMode::Single));
                    const int vein = k / kPaths, path = k % kPaths;
                    on[k] = dsp[size_t (k)].active()
                            && (grid == int (GridMode::Full) || path == 1)                // transient cells only in the full grid
                            && (grid != int (GridMode::Single) || vein == 0);             // single: first vein only
                }
                const float sens = c.plain (ids.splitSens);
                const float relCoef = std::exp (-1.0f / (c.plain (ids.splitLength) * 0.001f * fs));
                const float monoA = std::exp (-6.2831853f * c.plain (ids.monoBelow) / fs);
                const float tiltDb = c.plain (ids.tilt), tiltA = std::exp (-6.2831853f * 800.0f / fs);
                const float tiltLoG = std::pow (10.0f, -tiltDb / 40.0f), tiltHiG = std::pow (10.0f, tiltDb / 40.0f);
                mixR.setTarget (c.plain (ids.mix), n);
                outR.setTarget (gain (ids.outGain), n);
                const double clipGain = std::pow (10.0, double (c.plain (ids.clipDrive)) / 20.0);
                const double knee = c.plain (ids.clipKnee), ceiling = std::pow (10.0, double (c.plain (ids.ceiling)) / 20.0);
                const bool truePeak = c.index (ids.truePeak) == 1, delta = c.index (ids.delta) == 1, match = c.index (ids.matchLoudness) == 1;
                const bool single = grid == int (GridMode::Single);

                for (int i = start; i < start + n; ++i)
                {
                    const float xl = io[0][i], xr = io[std::min (1, numChannels - 1)][i];
                    // Transient/body split: fast vs slow envelope of the (undelayed) input.
                    const float a = 0.5f * (std::fabs (xl) + std::fabs (xr));
                    fast = a > fast ? a + 0.2f * (fast - a) : a + relCoef * (fast - a);
                    slow = a + (a > slow ? 0.9990f : 0.9998f) * (slow - a);
                    const float rawT = fast > 1.0e-5f ? std::clamp ((fast - slow) / fast * (0.5f + sens * 3.0f), 0.0f, 1.0f) : 0.0f;
                    tEnv = rawT > tEnv ? rawT : rawT + 0.995f * (tEnv - rawT);

                    // Lookahead mode: the audio runs 2 ms behind the detector.
                    splitDelay[0].push (xl); splitDelay[1].push (xr);
                    const float dl = lookahead ? splitDelay[0].read (1.0f + float (lookSamples)) : xl;   // read(1) = no delay
                    const float dr = lookahead ? splitDelay[1].read (1.0f + float (lookSamples)) : xr;
                    const float gT = (grid == int (GridMode::Full)) ? tEnv : 0.0f;
                    const float path[kPaths][2] = { { dl * gT, dr * gT }, { dl * (1.0f - gT), dr * (1.0f - gT) } };

                    float sumL = 0.0f, sumR = 0.0f;
                    for (int k = 0; k < kCells; ++k)
                    {
                        if (! on[k]) continue;
                        auto& cellDsp = dsp[size_t (k)];
                        const int src = cellDsp.crossSource();
                        const float sEnv = (src >= 0 && src < kCells) ? dsp[size_t (src)].envelope() : 0.0f;
                        const float sAud = (src >= 0 && src < kCells) ? dsp[size_t (src)].audio() : 0.0f;
                        const int p = k % kPaths;
                        float ol, orr;
                        if (single) cellDsp.process (dl, dr, sEnv, sAud, ol, orr);   // full band, no split
                        else cellDsp.process (path[p][0], path[p][1], sEnv, sAud, ol, orr);
                        sumL += ol; sumR += orr;
                    }

                    // Mono below: remove side content under the crossover.
                    float m = 0.5f * (sumL + sumR), s = 0.5f * (sumL - sumR);
                    monoState = s + monoA * (monoState - s);
                    s -= monoState;
                    float wl = m + s, wr = m - s;
                    // Tilt around 800 Hz.
                    tiltLo[0] = wl + tiltA * (tiltLo[0] - wl); tiltLo[1] = wr + tiltA * (tiltLo[1] - wr);
                    wl = tiltLo[0] * tiltLoG + (wl - tiltLo[0]) * tiltHiG;
                    wr = tiltLo[1] * tiltLoG + (wr - tiltLo[1]) * tiltHiG;

                    // Dry/wet, with the dry delayed to match in lookahead mode.
                    dryDelay[0].push (xl); dryDelay[1].push (xr);
                    const float dryL = dryDelay[0].read (1.0f + dryDelaySamples);
                    const float dryR = dryDelay[1].read (1.0f + dryDelaySamples);
                    const float mx = mixR.next();
                    double yl = dryL + (wl - dryL) * mx, yr = dryR + (wr - dryR) * mx;

                    // Mastering clipper, then true-peak control.
                    const double pre[2] = { yl * clipGain, yr * clipGain };
                    double cl = clipper.process (0, pre[0], knee, ceiling), cr = clipper.process (1, pre[1], knee, ceiling);
                    if (match) { cl /= clipGain; cr /= clipGain; }
                    if (delta) { cl -= match ? yl : pre[0]; cr -= match ? yr : pre[1]; }
                    if (truePeak && ! delta) tp.process (cl, cr, ceiling);

                    const float og = outR.next();
                    float out[2] = { float (cl) * og, float (cr) * og };
                    for (float& o : out) if (! std::isfinite (o)) o = 0.0f;
                    limiting |= std::max (std::fabs (out[0]), std::fabs (out[1])) > 0.977f;
                    safety.process (out[0], out[1], 0.977f);
                    outPeak = std::max (outPeak, std::max (std::fabs (out[0]), std::fabs (out[1])));
                    for (int ch = 0; ch < numChannels; ++ch) io[ch][i] = out[ch];
                }
            }
            c.endBlock();

            auto raise = [] (std::atomic<float>& at, float v) { float cur = at.load (std::memory_order_relaxed);
                while (v > cur && ! at.compare_exchange_weak (cur, v, std::memory_order_relaxed)) {} };
            raise (meterState.inPeak, inPeak); raise (meterState.outPeak, outPeak);
            if (inClip) meterState.inputClipped.store (true, std::memory_order_relaxed);
            if (limiting) meterState.limiting.store (true, std::memory_order_relaxed);
        }

        // Demo, "Coils": X = character, Y = heat.
        //   bottom-left Warm (tube), bottom-right Fold (sine fold, tracked bias mod),
        //   top-left Crush (bitcrush), top-right Melt (tape + tuned feedback, slow AM).
        void loadDemoPatch()
        {
            auto& v = *core;
            auto set = [&v] (int node, int p, float plain) { v.setValue (node, p, v.spec (p).toNormalized (plain)); };
            auto setAll = [&] (int p, float plain) { for (int n = 0; n < 4; ++n) set (n, p, plain); };
            auto cp = [&] (int vein, int s) { return cells[size_t (cellIndex (vein, 1))].id[size_t (s)]; };
            setAll (ids.gridMode, 1.0f);   // 3 bands
            const float morphs[4] = { 0.0f, 1.0f / 3.0f, 2.0f / 3.0f, 1.0f };
            const float drives[4][kVeins] = { { 6, 9, 4 }, { 10, 14, 9 }, { 8, 15, 14 }, { 9, 12, 8 } };
            for (int n = 0; n < 4; ++n)
                for (int vein = 0; vein < kVeins; ++vein)
                {
                    set (n, cp (vein, cMorph), morphs[n]);
                    set (n, cp (vein, cDrive), drives[n][vein]);
                }
            for (int vein = 0; vein < kVeins; ++vein)
            {
                set (1, cp (vein, cBiasMod), 0.35f); set (1, cp (vein, cTrack), 1.0f); set (1, cp (vein, cModRate), 50.0f);   // 50% of pitch: an octave down
                set (3, cp (vein, cFeedback), 0.55f); set (3, cp (vein, cAm), 0.4f); set (3, cp (vein, cModRate), 0.5f);
                set (3, cp (vein, cTune), float (12 + vein * 7));
            }
            setAll (cp (0, cLevel), -2.0f); setAll (cp (1, cLevel), -4.0f); setAll (cp (2, cLevel), -6.0f);
            setAll (cp (2, cWidth), 1.6f);
            // The low band pushes the high band's drive, more as the puck moves faster.
            setAll (cp (2, cCrossSrc), float (cellIndex (0, 1) + 1));
            const int r = v.addRoute (vc::SrcPuckSpeed, vc::RouteTarget::Param, cp (2, cCrossAmt), 0.0f, false);
            for (int n = 0; n < 4; ++n) v.setRouteDepth (n, r, 0.5f);
            setAll (ids.clipDrive, 3.0f);
            v.commit();
        }

    private:
        float gain (int p) const noexcept { return std::pow (10.0f, core->plain (p) / 20.0f); }

        void applyLatencyMode (bool look) noexcept
        {
            lookahead = look;
            const int tpLook = look ? std::max (1, int (sr * 0.001)) : 0;
            tp.prepare (sr, tpLook);
            // Lookahead + true-peak window + the oversampled shaper and clipper.
            const int f = kOversampleFactors[currentOs];
            const double shaper = shaperDelay (currentOs, f, linear);
            latency.store ((look ? lookSamples + tpLook : 0) + int (std::lround (2.0 * shaper)));
        }

        std::unique_ptr<vc::VectorCore> core;
        Ids ids {};
        std::array<CellParams, kCells> cells {};
        std::array<Cell, kCells> dsp {};
        orrery::DelayLine splitDelay[2], dryDelay[2];
        Clipper clipper;
        TruePeakLimiter tp;
        vcdsp::SafetyLimiter safety;
        vcdsp::Ramp inR, outR, mixR;
        vcdsp::Meters meterState;
        std::atomic<int> latency { 0 };
        double sr = 48000.0;
        int lookSamples = 96, currentOs = 1;
        bool lookahead = false, linear = false;
        float fast = 0, slow = 0, tEnv = 0, monoState = 0, tiltLo[2] {};
    };
}
