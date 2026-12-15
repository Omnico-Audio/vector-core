#include "vc/VectorCore.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>

namespace vc
{
    const char* sourceName (int s) noexcept
    {
        static const char* names[kNumSources] = {
            "LFO 1", "LFO 2", "LFO 3", "LFO 4",
            "MSEG 1", "MSEG 2", "MSEG 3", "MSEG 4",
            "Steps 1", "Steps 2",
            "Follower", "Transient", "Random",
            "Puck X", "Puck Y", "Puck speed", "Puck angle",
            "MIDI gate", "Velocity", "Mod wheel",
            "Macro 1", "Macro 2", "Macro 3", "Macro 4", "Macro 5", "Macro 6", "Macro 7", "Macro 8",
            "Macro 9", "Macro 10", "Macro 11", "Macro 12", "Macro 13", "Macro 14", "Macro 15", "Macro 16"
        };
        return (s >= 0 && s < kNumSources) ? names[s] : "?";
    }

    VectorCore::VectorCore()
    {
        registerCoreParams();
        numCoreParams = paramCount;
        initState();
    }

    int VectorCore::addParam (const ParamSpec& s)
    {
        if (paramCount >= kMaxParams) return -1;
        specs[size_t (paramCount)] = s;
        return paramCount++;
    }

    int VectorCore::findParam (const char* id) const noexcept
    {
        for (int i = 0; i < paramCount; ++i)
            if (std::strncmp (specs[size_t (i)].id, id, kMaxNameLength) == 0) return i;
        return -1;
    }

    void VectorCore::registerCoreParams()
    {
        char id[kMaxNameLength], name[kMaxNameLength];
        const float hzSkew = ParamSpec::skewForMidpoint (0.01f, 40.0f, 1.0f);

        for (int i = 0; i < kNumLfos; ++i)
        {
            auto& x = lfoIdx[size_t (i)];
            std::snprintf (id, sizeof id, "lfo%d.sync", i + 1);  std::snprintf (name, sizeof name, "LFO %d sync", i + 1);
            x.sync = addParam (ParamSpec::make (id, name, 0, 1, 1, 1, 2));
            std::snprintf (id, sizeof id, "lfo%d.rate", i + 1);  std::snprintf (name, sizeof name, "LFO %d rate", i + 1);
            x.rate = addParam (ParamSpec::make (id, name, 0.01f, 40.0f, 1.0f, hzSkew));
            std::snprintf (id, sizeof id, "lfo%d.div", i + 1);   std::snprintf (name, sizeof name, "LFO %d division", i + 1);
            x.div = addParam (ParamSpec::make (id, name, 0, kNumDivisions - 1, 7, 1, kNumDivisions));
            std::snprintf (id, sizeof id, "lfo%d.shape", i + 1); std::snprintf (name, sizeof name, "LFO %d shape", i + 1);
            x.shape = addParam (ParamSpec::make (id, name, 0, int (LfoShape::Count) - 1, 0, 1, int (LfoShape::Count)));
            std::snprintf (id, sizeof id, "lfo%d.phase", i + 1); std::snprintf (name, sizeof name, "LFO %d phase", i + 1);
            x.phase = addParam (ParamSpec::make (id, name, 0, 1, 0));
            std::snprintf (id, sizeof id, "lfo%d.gear", i + 1);  std::snprintf (name, sizeof name, "LFO %d gear link", i + 1);
            x.gear = addParam (ParamSpec::make (id, name, 0, 1, 0, 1, 2));
            std::snprintf (id, sizeof id, "lfo%d.ratio", i + 1); std::snprintf (name, sizeof name, "LFO %d ratio", i + 1);
            x.ratio = addParam (ParamSpec::make (id, name, 0, kNumRatios - 1, 5, 1, kNumRatios));
        }
        gearIdx.division = addParam (ParamSpec::make ("gear.div", "Gear master cycle", 0, kNumDivisions - 1, 2, 1, kNumDivisions));
        gearIdx.scale = addParam (ParamSpec::make ("gear.scale", "Gear speed", 0, kNumGearScales - 1, 4, 1, kNumGearScales));
        for (int i = 0; i < kNumMsegs; ++i)
        {
            auto& x = msegIdx[size_t (i)];
            std::snprintf (id, sizeof id, "mseg%d.sync", i + 1); std::snprintf (name, sizeof name, "MSEG %d sync", i + 1);
            x.sync = addParam (ParamSpec::make (id, name, 0, 1, 1, 1, 2));
            std::snprintf (id, sizeof id, "mseg%d.rate", i + 1); std::snprintf (name, sizeof name, "MSEG %d rate", i + 1);
            x.rate = addParam (ParamSpec::make (id, name, 0.01f, 40.0f, 0.5f, hzSkew));
            std::snprintf (id, sizeof id, "mseg%d.div", i + 1);  std::snprintf (name, sizeof name, "MSEG %d division", i + 1);
            x.div = addParam (ParamSpec::make (id, name, 0, kNumDivisions - 1, 2, 1, kNumDivisions));
            std::snprintf (id, sizeof id, "mseg%d.oneshot", i + 1); std::snprintf (name, sizeof name, "MSEG %d one-shot", i + 1);
            x.oneShot = addParam (ParamSpec::make (id, name, 0, 1, 0, 1, 2));
            std::snprintf (id, sizeof id, "mseg%d.human", i + 1); std::snprintf (name, sizeof name, "MSEG %d humanize", i + 1);
            x.humanize = addParam (ParamSpec::make (id, name, 0, 1, 0));
        }
        for (int i = 0; i < kNumStepLanes; ++i)
        {
            auto& x = stepIdx[size_t (i)];
            std::snprintf (id, sizeof id, "step%d.div", i + 1);   std::snprintf (name, sizeof name, "Steps %d division", i + 1);
            x.div = addParam (ParamSpec::make (id, name, 0, kNumDivisions - 1, 13, 1, kNumDivisions));
            std::snprintf (id, sizeof id, "step%d.len", i + 1);   std::snprintf (name, sizeof name, "Steps %d length", i + 1);
            x.length = addParam (ParamSpec::make (id, name, 1, kMaxSteps, 16, 1, kMaxSteps));
            std::snprintf (id, sizeof id, "step%d.swing", i + 1); std::snprintf (name, sizeof name, "Steps %d swing", i + 1);
            x.swing = addParam (ParamSpec::make (id, name, 0, 0.75f, 0));
        }
        followIdx.attack  = addParam (ParamSpec::make ("follow.attack", "Follower attack", 0.1f, 200.0f, 5.0f, ParamSpec::skewForMidpoint (0.1f, 200.0f, 10.0f)));
        followIdx.release = addParam (ParamSpec::make ("follow.release", "Follower release", 5.0f, 2000.0f, 120.0f, ParamSpec::skewForMidpoint (5.0f, 2000.0f, 150.0f)));
        followIdx.gain    = addParam (ParamSpec::make ("follow.gain", "Follower gain", -24.0f, 24.0f, 0.0f));
        followIdx.rms     = addParam (ParamSpec::make ("follow.rms", "Follower RMS", 0, 1, 0, 1, 2));
        followIdx.hp      = addParam (ParamSpec::make ("follow.hp", "Follower high-pass", 20.0f, 2000.0f, 20.0f, ParamSpec::skewForMidpoint (20.0f, 2000.0f, 150.0f)));
        followIdx.lp      = addParam (ParamSpec::make ("follow.lp", "Follower low-pass", 100.0f, 20000.0f, 20000.0f, ParamSpec::skewForMidpoint (100.0f, 20000.0f, 2000.0f)));
        followIdx.sensitivity = addParam (ParamSpec::make ("trans.sens", "Transient sensitivity", 0, 1, 0.5f));
        randIdx.rate = addParam (ParamSpec::make ("rand.rate", "Random rate", 0.01f, 40.0f, 2.0f, hzSkew));
        randIdx.mode = addParam (ParamSpec::make ("rand.mode", "Random mode", 0, int (RandomMode::Count) - 1, 1, 1, int (RandomMode::Count)));

        auto help = [this] (int p, const char* text) { specs[size_t (p)].help = text; };
        for (auto& x : lfoIdx)
        {
            help (x.sync, "On: the LFO follows the host tempo (Division). Off: it runs free (Rate).");
            help (x.rate, "Free-running speed in Hz. Used when Sync is off.");
            help (x.div, "Cycle length in musical time. Used when Sync is on.");
            help (x.shape, "Waveform. Changing it crossfades over 30 ms, so it can be morphed or modulated without clicks.");
            help (x.phase, "Shifts where the cycle starts.");
            help (x.gear, "On: the LFO is linked to the gear set and runs at its Ratio of the master cycle, always in phase with the other linked LFOs.");
            help (x.ratio, "Speed relative to the master cycle, as cycles : master cycles. 3:2 runs three cycles in the time of two.");
        }
        help (gearIdx.division, "Length of the master cycle that every gear-linked LFO is measured against.");
        help (gearIdx.scale, "Speeds every gear-linked LFO up or down together. Changes crossfade, so the set stays locked to the host.");
        for (auto& x : msegIdx)
        {
            help (x.sync, "On: the shape follows the host tempo (Division). Off: it runs free (Rate).");
            help (x.rate, "Free-running speed in Hz. Used when Sync is off.");
            help (x.div, "Cycle length in musical time. Used when Sync is on.");
            help (x.oneShot, "On: plays once per retrigger (note or transient) and holds. Off: loops.");
            help (x.humanize, "Moves every point a little, differently on each cycle, so the shape never repeats exactly.");
        }
        for (auto& x : stepIdx)
        {
            help (x.div, "Length of one step in musical time.");
            help (x.length, "Number of steps before the lane repeats. Different lengths on two lanes make polymeter.");
            help (x.swing, "Delays every second step.");
        }
        help (followIdx.attack, "How fast the follower rises when the signal gets louder.");
        help (followIdx.release, "How fast the follower falls when the signal gets quieter.");
        help (followIdx.gain, "Gain into the follower and transient detector only. Does not change the audio.");
        help (followIdx.rms, "On: follows average loudness. Off: follows peaks.");
        help (followIdx.hp, "Ignores lows below this frequency when following (e.g. to key off the snare, not the kick).");
        help (followIdx.lp, "Ignores highs above this frequency when following (e.g. to key off the kick only).");
        help (followIdx.sensitivity, "How easily a hit counts as a transient.");
        help (randIdx.rate, "How often the random source picks a new value.");
        help (randIdx.mode, "Sample and hold jumps; Smooth glides; Drunk wanders in small steps.");
    }

    void VectorCore::initState()
    {
        CoreState& s = mirror;
        s = CoreState {};
        for (int n = 0; n < kMaxNodes; ++n)
        {
            // Spread constellation nodes on a ring so a fresh switch is usable.
            const float a = 6.2831853f * float (n) / 8.0f;
            const float r = n < 8 ? 0.35f : 0.2f;
            s.nodeX[size_t (n)] = 0.5f + r * std::cos (a);
            s.nodeY[size_t (n)] = 0.5f + r * std::sin (a);
            for (int p = 0; p < paramCount; ++p)
                s.values[size_t (n)][size_t (p)] = specs[size_t (p)].toNormalized (specs[size_t (p)].defaultValue);
        }
        for (int p = 0; p < paramCount; ++p)
        {
            const auto& sp = specs[size_t (p)];
            s.locked[size_t (p)] = sp.toNormalized (sp.defaultValue);
            s.isLocked[size_t (p)] = sp.defaultLocked ? 1 : 0;
            s.curve[size_t (p)] = sp.defaultCurve;
        }
        // Default step pattern: four on the floor with an accent.
        for (auto& lane : s.stepLanes)
            for (int i = 0; i < kMaxSteps; ++i)
                lane.steps[size_t (i)].level = (i % 4 == 0) ? 1.0f : 0.35f;
        commit();
    }

    void VectorCore::prepare (double sr, int)
    {
        sampleRate = sr > 0 ? sr : 48000.0;
        follower.prepare (sampleRate);
        for (int i = 0; i < kNumLfos; ++i) lfos[size_t (i)].reset (0x1234u + uint32_t (i) * 7919u);
        for (int i = 0; i < kNumMsegs; ++i) msegs[size_t (i)].reset (0x5EEDu + uint32_t (i) * 104729u);
        for (int i = 0; i < kNumStepLanes; ++i) steps[size_t (i)].reset (0xBEEFu + uint32_t (i));
        random.reset (0xC0FFEEu);
        stateBuffer.acquire();
        const auto& s = stateBuffer.readSlot();
        for (int p = 0; p < paramCount; ++p)
            baseNorm[size_t (p)] = finalNorm[size_t (p)] = s.isLocked[size_t (p)] ? s.locked[size_t (p)] : s.values[0][size_t (p)];
        for (int p = 0; p < paramCount; ++p) lastIndex[size_t (p)] = specs[size_t (p)].toIndex (finalNorm[size_t (p)]);
        puck.reset (hostX, hostY);
        prepared = true;
    }

    void VectorCore::commit() noexcept
    {
        stateBuffer.writeSlot() = mirror;
        stateBuffer.publish();
    }

    // ---------------------------------------------------------------- editing

    void VectorCore::setValue (int node, int param, float norm)
    {
        if (node < 0 || node >= kMaxNodes || param < 0 || param >= paramCount) return;
        norm = specs[size_t (param)].toNormalized (specs[size_t (param)].toPlain (norm));   // snaps discrete
        if (mirror.isLocked[size_t (param)]) mirror.locked[size_t (param)] = norm;
        else mirror.values[size_t (node)][size_t (param)] = norm;
        commit();
    }

    void VectorCore::copyNode (int from, int to)
    {
        if (from < 0 || to < 0 || from >= kMaxNodes || to >= kMaxNodes) return;
        mirror.values[size_t (to)] = mirror.values[size_t (from)];
        mirror.routeDepth[size_t (to)] = mirror.routeDepth[size_t (from)];
        commit();
    }

    int VectorCore::findRoute (int source, RouteTarget target, int dest) const noexcept
    {
        for (int r = 0; r < kMaxRoutes; ++r)
        {
            const auto& rt = mirror.routes[size_t (r)];
            if (rt.enabled && rt.source == source && rt.target == target && rt.destIndex == dest) return r;
        }
        return -1;
    }

    int VectorCore::addRoute (int source, RouteTarget target, int dest, float depth, bool bipolar)
    {
        if (source < 0 || source >= kNumSources) return -1;
        int r = findRoute (source, target, dest);
        if (r < 0)
            for (int i = 0; i < kMaxRoutes; ++i)
                if (! mirror.routes[size_t (i)].enabled) { r = i; break; }
        if (r < 0) return -1;
        auto& rt = mirror.routes[size_t (r)];
        rt.enabled = 1; rt.source = uint8_t (source); rt.target = target;
        rt.destIndex = uint16_t (dest); rt.bipolar = bipolar ? 1 : 0; rt.bend = 0.0f;
        for (auto& nodeDepths : mirror.routeDepth) nodeDepths[size_t (r)] = depth;
        commit();
        return r;
    }

    void VectorCore::removeRoute (int r)
    {
        if (r < 0 || r >= kMaxRoutes) return;
        mirror.routes[size_t (r)] = Route {};
        for (auto& nodeDepths : mirror.routeDepth) nodeDepths[size_t (r)] = 0.0f;
        // Routes that modulated this route's depth are removed too.
        for (int i = 0; i < kMaxRoutes; ++i)
        {
            auto& q = mirror.routes[size_t (i)];
            if (q.enabled && q.target == RouteTarget::RouteDepth && q.destIndex == r) q = Route {};
        }
        commit();
    }

    void VectorCore::setRouteDepth (int node, int r, float depth)
    {
        if (node < 0 || node >= kMaxNodes || r < 0 || r >= kMaxRoutes) return;
        mirror.routeDepth[size_t (node)][size_t (r)] = std::fmax (-1.0f, std::fmin (1.0f, depth));
        commit();
    }

    const Telemetry* VectorCore::readTelemetry() noexcept
    {
        if (telemetryBuffer.acquire()) lastTelemetry = telemetryBuffer.readSlot();
        return &lastTelemetry;
    }

    // ------------------------------------------------------------ audio thread

    void VectorCore::beginBlock (const Transport& t) noexcept
    {
        stateBuffer.acquire();          // pick up the newest edits, if any
        transport = t;
        transport.sampleRate = sampleRate;
        blockPpq = t.ppqPosition;
        samplesIntoBlock = 0;
    }

    void VectorCore::tick (const float* const* detector, int numChannels, int offset, int n) noexcept
    {
        if (! prepared) return;
        n = n < 0 ? 0 : (n > kControlBlock ? kControlBlock : n);
        const CoreState& s = stateBuffer.readSlot();

        // Mono detector signal for the follower.
        const float scale = numChannels > 0 ? 1.0f / float (numChannels) : 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float sum = 0.0f;
            for (int c = 0; c < numChannels; ++c) if (detector && detector[c]) sum += detector[c][offset + i];
            mono[size_t (i)] = sum * scale;
        }

        const double dt = double (n) / sampleRate;
        const double tickPpq = blockPpq + (double (samplesIntoBlock) / sampleRate) * transport.bpm / 60.0;
        samplesIntoBlock += n;

        evaluateSources (s, mono.data(), n, dt, tickPpq);
        morphAndModulate (s);
    }

    void VectorCore::evaluateSources (const CoreState& s, const float* m, int n, double dt, double tickPpq)
    {
        // Settings come from last tick's modulated values (one tick of lag),
        // which is what lets routes modulate source rates (mod of mod).
        FollowerSettings fs;
        fs.attackMs = plainOf (followIdx.attack); fs.releaseMs = plainOf (followIdx.release);
        fs.gainDb = plainOf (followIdx.gain); fs.rms = boolOf (followIdx.rms);
        fs.hpHz = plainOf (followIdx.hp); fs.lpHz = plainOf (followIdx.lp);
        fs.transientSensitivity = plainOf (followIdx.sensitivity);
        const bool transient = follower.process (fs, m, n);
        if (transient) ++transientCount;
        const bool noteOnNow = pendingNoteOn; pendingNoteOn = false;

        for (int i = 0; i < kNumLfos; ++i)
        {
            const auto& x = lfoIdx[size_t (i)];
            LfoSettings ls { boolOf (x.sync), plainOf (x.rate), intOf (x.div), intOf (x.shape), plainOf (x.phase) };
            if (boolOf (x.gear))
            {
                ls.synced = true;   // gears always follow the host tempo
                const double master = kDivisionBeats[std::max (0, std::min (kNumDivisions - 1, intOf (gearIdx.division)))];
                const double ratio = kRatioSpeed[std::max (0, std::min (kNumRatios - 1, intOf (x.ratio)))];
                const double scale = kGearScale[std::max (0, std::min (kNumGearScales - 1, intOf (gearIdx.scale)))];
                ls.beatsOverride = master / (ratio * scale);
            }
            const uint64_t bit = 1ull << (SrcLfo1 + i);
            if ((transient && (s.retriggerOnTransient & bit)) || (noteOnNow && (s.retriggerOnNote & bit)))
                lfos[size_t (i)].retrigger (ls, transport, tickPpq);
            sources[size_t (SrcLfo1 + i)] = lfos[size_t (i)].tick (ls, transport, tickPpq, dt);
        }
        for (int i = 0; i < kNumMsegs; ++i)
        {
            const auto& x = msegIdx[size_t (i)];
            MsegSettings ms { boolOf (x.sync), plainOf (x.rate), intOf (x.div), boolOf (x.oneShot), plainOf (x.humanize) };
            const uint64_t bit = 1ull << (SrcMseg1 + i);
            if ((transient && (s.retriggerOnTransient & bit)) || (noteOnNow && (s.retriggerOnNote & bit)))
                msegs[size_t (i)].retrigger (ms, transport, tickPpq);
            sources[size_t (SrcMseg1 + i)] = msegs[size_t (i)].tick (ms, s.msegs[size_t (i)], transport, tickPpq, dt);
        }
        for (int i = 0; i < kNumStepLanes; ++i)
        {
            const auto& x = stepIdx[size_t (i)];
            StepSettings ss { intOf (x.div), intOf (x.length), plainOf (x.swing) };
            sources[size_t (SrcStep1 + i)] = steps[size_t (i)].tick (ss, s.stepLanes[size_t (i)], transport, tickPpq, dt);
        }
        sources[SrcFollower]  = follower.level();
        sources[SrcTransient] = follower.transientPulse();
        RandomSettings rs { plainOf (randIdx.rate), intOf (randIdx.mode) };
        sources[SrcRandom] = random.tick (rs, dt);

        puck.tick (s, hostX, hostY, transport, tickPpq, dt, transient, follower.level());
        sources[SrcPuckX] = puck.x();
        sources[SrcPuckY] = puck.y();
        sources[SrcPuckSpeed] = puck.speedNormalized();
        sources[SrcPuckAngle] = puck.angleNormalized();
        sources[SrcMidiGate] = midiGate ? 1.0f : 0.0f;
        sources[SrcMidiVelocity] = midiVel;
        sources[SrcMidiModWheel] = midiMw;
        for (int i = 0; i < kNumMacros; ++i) sources[size_t (SrcMacro1 + i)] = macros[size_t (i)];
    }

    void VectorCore::valuesAt (float x, float y, const int* params, int count, float* outNorm) noexcept
    {
        const CoreState& s = stateBuffer.readSlot();
        ghostField.compute (s, x, y);
        const int nodes = ghostField.numActive();
        for (int k = 0; k < count; ++k)
        {
            const int p = params[k];
            if (p < 0 || p >= paramCount) { outNorm[k] = 0.0f; continue; }
            if (s.isLocked[size_t (p)]) { outNorm[k] = finalNorm[size_t (p)]; continue; }
            const auto& w = ghostField.get (s.curve[size_t (p)]);
            float v = 0.0f;
            for (int n = 0; n < nodes; ++n) v += w[size_t (n)] * s.values[size_t (n)][size_t (p)];
            // Same modulation as the main puck (the offset it adds right now).
            v += finalNorm[size_t (p)] - baseNorm[size_t (p)];
            outNorm[k] = std::fmax (0.0f, std::fmin (1.0f, v));
        }
    }

    void VectorCore::morphAndModulate (const CoreState& s)
    {
        field.compute (s, puck.x(), puck.y());
        const int nodes = field.numActive();

        // 1. Morph: blend every parameter across the snapshots with its own curve.
        for (int p = 0; p < paramCount; ++p)
        {
            if (s.isLocked[size_t (p)]) { baseNorm[size_t (p)] = s.locked[size_t (p)]; continue; }
            const auto& w = field.get (s.curve[size_t (p)]);
            float v = 0.0f;
            for (int nIdx = 0; nIdx < nodes; ++nIdx) v += w[size_t (nIdx)] * s.values[size_t (nIdx)][size_t (p)];
            baseNorm[size_t (p)] = v;
        }

        // 2. Route depths morph linearly (a route missing from a snapshot has depth 0 there).
        const auto& wl = field.get (MorphCurve::Linear);
        for (int r = 0; r < kMaxRoutes; ++r)
        {
            if (! s.routes[size_t (r)].enabled) { effDepth[size_t (r)] = 0.0f; continue; }
            float d = 0.0f;
            for (int nIdx = 0; nIdx < nodes; ++nIdx) d += wl[size_t (nIdx)] * s.routeDepth[size_t (nIdx)][size_t (r)];
            effDepth[size_t (r)] = d;
        }

        auto shaped = [this] (const Route& rt) noexcept
        {
            const float u = bendCurve (sources[rt.source], rt.bend);
            return rt.bipolar ? (u * 2.0f - 1.0f) : u;
        };

        // 3. Mod of mod: routes that scale other routes' depths (one level deep).
        std::array<float, kMaxRoutes> depthOffset {};
        for (int r = 0; r < kMaxRoutes; ++r)
        {
            const auto& rt = s.routes[size_t (r)];
            if (rt.enabled && rt.target == RouteTarget::RouteDepth && rt.destIndex < kMaxRoutes)
                depthOffset[rt.destIndex] += effDepth[size_t (r)] * shaped (rt);
        }
        for (int r = 0; r < kMaxRoutes; ++r)
            effDepth[size_t (r)] = std::fmax (-1.0f, std::fmin (1.0f, effDepth[size_t (r)] + depthOffset[size_t (r)]));

        // 4. Parameter modulation: routes add up in normalized space.
        for (int p = 0; p < paramCount; ++p) finalNorm[size_t (p)] = baseNorm[size_t (p)];
        for (int r = 0; r < kMaxRoutes; ++r)
        {
            const auto& rt = s.routes[size_t (r)];
            if (! rt.enabled || rt.target != RouteTarget::Param || rt.destIndex >= paramCount) continue;
            finalNorm[rt.destIndex] += effDepth[size_t (r)] * shaped (rt);
        }
        for (int p = 0; p < paramCount; ++p)
        {
            float v = std::fmax (0.0f, std::fmin (1.0f, finalNorm[size_t (p)]));
            const auto& sp = specs[size_t (p)];
            if (sp.isDiscrete())
            {
                const int idx = sp.toIndex (v);
                v = float (idx) / float (sp.numSteps - 1);
                if (idx != lastIndex[size_t (p)]) { lastIndex[size_t (p)] = idx; ++discreteChanges[size_t (p)]; }
            }
            finalNorm[size_t (p)] = v;
        }
    }

    void VectorCore::endBlock() noexcept
    {
        Telemetry& t = telemetryBuffer.writeSlot();
        t.puckX = puck.x(); t.puckY = puck.y(); t.puckSpeed = puck.speedNormalized();
        t.numActive = field.numActive();
        t.weights = field.get (MorphCurve::Linear);
        t.baseNorm = baseNorm; t.finalNorm = finalNorm; t.sources = sources;
        for (int i = 0; i < kNumStepLanes; ++i)
        {
            const auto& x = stepIdx[size_t (i)];
            t.currentStep[size_t (i)] = steps[size_t (i)].currentStep (StepSettings { intOf (x.div), intOf (x.length), plainOf (x.swing) });
        }
        for (int i = 0; i < kNumMsegs; ++i) t.msegPhase[size_t (i)] = msegs[size_t (i)].phase();
        t.ppq = transport.ppqPosition; t.bpm = transport.bpm; t.isPlaying = transport.isPlaying;
        t.transientCount = transientCount;
        t.sequence = ++telemetrySeq;
        telemetryBuffer.publish();
    }

    // ----------------------------------------------------------- serialization
    // Plain text, keyed by parameter id so presets survive parameter list changes.

    std::string VectorCore::serialize() const
    {
        const CoreState& s = mirror;
        std::ostringstream o;
        o.precision (7);
        o << "VECTORCORE " << s.version << "\n";
        o << "mode " << int (s.mode) << "\nnodes " << s.numNodes << "\nradius " << s.radius << "\nedit " << s.editNode << "\n";
        for (int n = 0; n < kMaxNodes; ++n) o << "pos " << n << ' ' << s.nodeX[size_t (n)] << ' ' << s.nodeY[size_t (n)] << "\n";
        for (int p = 0; p < paramCount; ++p)
        {
            const char* id = specs[size_t (p)].id;
            o << "param " << id << ' ' << int (s.isLocked[size_t (p)]) << ' ' << int (s.curve[size_t (p)]) << ' ' << s.locked[size_t (p)];
            for (int n = 0; n < kMaxNodes; ++n) o << ' ' << s.values[size_t (n)][size_t (p)];
            o << "\n";
        }
        for (int r = 0; r < kMaxRoutes; ++r)
        {
            const auto& rt = s.routes[size_t (r)];
            if (! rt.enabled) continue;
            o << "route " << r << ' ' << int (rt.source) << ' ' << int (rt.target) << ' ';
            if (rt.target == RouteTarget::Param) o << (rt.destIndex < paramCount ? specs[rt.destIndex].id : "?");
            else o << '#' << rt.destIndex;
            o << ' ' << int (rt.bipolar) << ' ' << rt.bend;
            for (int n = 0; n < kMaxNodes; ++n) o << ' ' << s.routeDepth[size_t (n)][size_t (r)];
            o << "\n";
        }
        for (int i = 0; i < kNumMsegs; ++i)
        {
            const auto& m = s.msegs[size_t (i)];
            o << "mseg " << i << ' ' << m.numPoints;
            for (int k = 0; k < m.numPoints; ++k) o << ' ' << m.points[size_t (k)].x << ' ' << m.points[size_t (k)].y << ' ' << m.points[size_t (k)].curve;
            o << "\n";
        }
        for (int l = 0; l < kNumStepLanes; ++l)
            for (int k = 0; k < kMaxSteps; ++k)
            {
                const auto& st = s.stepLanes[size_t (l)].steps[size_t (k)];
                o << "step " << l << ' ' << k << ' ' << st.level << ' ' << st.chance << ' ' << st.ratchet << ' ' << st.attack << ' ' << st.release << "\n";
            }
        for (int p = 0; p < paramCount; ++p)
            if (s.presetHold[size_t (p)]) o << "hold " << specs[size_t (p)].id << "\n";
        o << "retrig " << s.retriggerOnTransient << ' ' << s.retriggerOnNote << "\n";
        const auto& c = s.puck;
        o << "puck " << int (c.motion) << ' ' << c.glideMs << ' ' << c.orbitRadiusX << ' ' << c.orbitRadiusY << ' ' << c.orbitDivision << ' '
          << c.orbitPhase << ' ' << c.stiffness << ' ' << c.damping << ' ' << c.pushX << ' ' << c.pushY << ' ' << c.followerPush << ' '
          << c.autopilotDivision << ' ' << c.autopilotGlide << "\n";
        o << "autopilot " << c.autopilotLength;
        for (int i = 0; i < c.autopilotLength; ++i) o << ' ' << int (c.autopilotNodes[size_t (i)]);
        o << "\npath " << c.pathLength << ' ' << c.pathBeats;
        for (int i = 0; i < c.pathLength; ++i) o << ' ' << c.pathX[size_t (i)] << ' ' << c.pathY[size_t (i)];
        o << "\nend\n";
        return o.str();
    }

    bool VectorCore::deserialize (const std::string& text)
    {
        std::istringstream in (text);
        std::string word; uint32_t ver = 0;
        if (! (in >> word >> ver) || word != "VECTORCORE") return false;

        // Start from defaults so missing lines (new parameters) get sane values.
        initState();
        CoreState& s = mirror;
        std::string line;
        std::getline (in, line);
        while (std::getline (in, line))
        {
            std::istringstream l (line);
            std::string key; l >> key;
            if (key == "mode") { int m; l >> m; s.mode = m == 1 ? MorphMode::Constellation : MorphMode::Corner; }
            else if (key == "nodes") { l >> s.numNodes; s.numNodes = std::max (1, std::min (kMaxNodes, s.numNodes)); }
            else if (key == "radius") l >> s.radius;
            else if (key == "edit") { l >> s.editNode; s.editNode = std::max (0, std::min (kMaxNodes - 1, s.editNode)); }
            else if (key == "pos") { int n; float x, y; if (l >> n >> x >> y && n >= 0 && n < kMaxNodes) { s.nodeX[size_t (n)] = x; s.nodeY[size_t (n)] = y; } }
            else if (key == "param")
            {
                std::string id; int lk, cv; float lv;
                if (! (l >> id >> lk >> cv >> lv)) continue;
                const int p = findParam (id.c_str());
                if (p < 0) continue;   // parameter no longer exists
                s.isLocked[size_t (p)] = lk ? 1 : 0;
                s.curve[size_t (p)] = (cv >= 0 && cv < int (MorphCurve::Count)) ? MorphCurve (cv) : MorphCurve::Linear;
                s.locked[size_t (p)] = lv;
                for (int n = 0; n < kMaxNodes; ++n) { float v; if (l >> v) s.values[size_t (n)][size_t (p)] = v; }
            }
            else if (key == "route")
            {
                int r, src, tgt, bip; std::string dest; float bend;
                if (! (l >> r >> src >> tgt >> dest >> bip >> bend) || r < 0 || r >= kMaxRoutes) continue;
                Route rt; rt.enabled = 1; rt.source = uint8_t (src); rt.bipolar = uint8_t (bip ? 1 : 0); rt.bend = bend;
                rt.target = tgt == 1 ? RouteTarget::RouteDepth : RouteTarget::Param;
                int d = dest.size() > 1 && dest[0] == '#' ? std::atoi (dest.c_str() + 1) : findParam (dest.c_str());
                if (d < 0) continue;
                rt.destIndex = uint16_t (d);
                s.routes[size_t (r)] = rt;
                for (int n = 0; n < kMaxNodes; ++n) { float v; if (l >> v) s.routeDepth[size_t (n)][size_t (r)] = v; }
            }
            else if (key == "mseg")
            {
                int i, np; if (! (l >> i >> np) || i < 0 || i >= kNumMsegs) continue;
                auto& m = s.msegs[size_t (i)];
                m.numPoints = std::max (1, std::min (kMaxMsegPoints, np));
                for (int k = 0; k < m.numPoints; ++k) l >> m.points[size_t (k)].x >> m.points[size_t (k)].y >> m.points[size_t (k)].curve;
            }
            else if (key == "step")
            {
                int ln, k; if (! (l >> ln >> k) || ln < 0 || ln >= kNumStepLanes || k < 0 || k >= kMaxSteps) continue;
                auto& st = s.stepLanes[size_t (ln)].steps[size_t (k)];
                l >> st.level >> st.chance >> st.ratchet >> st.attack >> st.release;
            }
            else if (key == "retrig") l >> s.retriggerOnTransient >> s.retriggerOnNote;
            else if (key == "hold") { std::string id; l >> id; const int p = findParam (id.c_str()); if (p >= 0) s.presetHold[size_t (p)] = 1; }
            else if (key == "puck")
            {
                auto& c = s.puck; int m;
                l >> m >> c.glideMs >> c.orbitRadiusX >> c.orbitRadiusY >> c.orbitDivision >> c.orbitPhase >> c.stiffness
                  >> c.damping >> c.pushX >> c.pushY >> c.followerPush >> c.autopilotDivision >> c.autopilotGlide;
                c.motion = (m >= 0 && m <= int (PuckMotion::PathPlay)) ? PuckMotion (m) : PuckMotion::Manual;
            }
            else if (key == "autopilot")
            {
                auto& c = s.puck; l >> c.autopilotLength;
                c.autopilotLength = std::max (0, std::min (kMaxAutopilot, c.autopilotLength));
                for (int i = 0; i < c.autopilotLength; ++i) { int v; l >> v; c.autopilotNodes[size_t (i)] = uint8_t (std::max (0, std::min (kMaxNodes - 1, v))); }
            }
            else if (key == "path")
            {
                auto& c = s.puck; l >> c.pathLength >> c.pathBeats;
                c.pathLength = std::max (0, std::min (kMaxPathPoints, c.pathLength));
                for (int i = 0; i < c.pathLength; ++i) l >> c.pathX[size_t (i)] >> c.pathY[size_t (i)];
            }
            else if (key == "end") break;
        }
        commit();
        return true;
    }

    // ------------------------------------------------------------- presets
    bool VectorCore::loadPreset (const std::string& text)
    {
        const CoreState before = mirror;   // message thread: a copy here is fine
        if (! deserialize (text)) return false;
        CoreState& s = mirror;
        // Holds are a property of the session, not the preset.
        s.presetHold = before.presetHold;
        for (int p = 0; p < paramCount; ++p)
        {
            if (! before.presetHold[size_t (p)]) continue;
            for (int n = 0; n < kMaxNodes; ++n) s.values[size_t (n)][size_t (p)] = before.values[size_t (n)][size_t (p)];
            s.locked[size_t (p)] = before.locked[size_t (p)];
            s.isLocked[size_t (p)] = before.isLocked[size_t (p)];
            s.curve[size_t (p)] = before.curve[size_t (p)];
        }
        commit();
        return true;
    }

    void VectorCore::setPresetHold (int p, bool hold)
    {
        if (p < 0 || p >= paramCount) return;
        mirror.presetHold[size_t (p)] = hold ? 1 : 0;
        commit();
    }

    std::string VectorCore::shapeToText (const MsegShape& m)
    {
        std::ostringstream o;
        o.precision (7);
        o << "VCSHAPE 1 " << m.numPoints;
        for (int k = 0; k < m.numPoints; ++k) o << ' ' << m.points[size_t (k)].x << ' ' << m.points[size_t (k)].y << ' ' << m.points[size_t (k)].curve;
        o << "\n";
        return o.str();
    }

    bool VectorCore::shapeFromText (const std::string& text, MsegShape& out)
    {
        std::istringstream in (text);
        std::string magic; int ver = 0, n = 0;
        if (! (in >> magic >> ver >> n) || magic != "VCSHAPE" || n < 1 || n > kMaxMsegPoints) return false;
        MsegShape m; m.numPoints = n;
        float lastX = 0.0f;
        for (int k = 0; k < n; ++k)
        {
            auto& p = m.points[size_t (k)];
            if (! (in >> p.x >> p.y >> p.curve)) return false;
            p.x = std::fmax (lastX, std::fmin (1.0f, std::fmax (0.0f, p.x)));   // keep x sorted and in range
            p.y = std::fmin (1.0f, std::fmax (0.0f, p.y));
            p.curve = std::fmin (1.0f, std::fmax (-1.0f, p.curve));
            lastX = p.x;
        }
        out = m;
        return true;
    }

    void VectorCore::randomizeMseg (int index, uint32_t seed, int numPoints, float smooth)
    {
        if (index < 0 || index >= kNumMsegs) return;
        Rng rng; rng.seed (seed);
        generateRandomShape (mirror.msegs[size_t (index)], rng, numPoints, smooth);
        commit();
    }
}
