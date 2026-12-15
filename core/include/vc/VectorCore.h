#pragma once

#include "Config.h"
#include "MorphField.h"
#include "Parameter.h"
#include "Puck.h"
#include "Sources.h"
#include "State.h"
#include "TripleBuffer.h"
#include <array>
#include <string>

namespace vc
{
    // What the GUI needs to draw live state. Published by the audio thread.
    struct Telemetry
    {
        float puckX = 0.5f, puckY = 0.5f, puckSpeed = 0.0f;
        int   numActive = 4;
        std::array<float, kMaxNodes>   weights {};
        std::array<float, kMaxParams>  baseNorm {};    // morphed, before modulation
        std::array<float, kMaxParams>  finalNorm {};   // after modulation
        std::array<float, kNumSources> sources {};
        std::array<int, kNumStepLanes> currentStep {};
        std::array<float, kNumMsegs> msegPhase {};
        double ppq = 0.0, bpm = 120.0;
        bool   isPlaying = false;
        uint32_t transientCount = 0;
        uint64_t sequence = 0;
    };

    class VectorCore
    {
    public:
        VectorCore();

        // ---- setup (before prepare, message thread) ------------------------
        // Adds a plugin parameter. Returns its index, or -1 if full.
        int addParam (const ParamSpec& spec);
        int numParams() const noexcept { return paramCount; }
        const ParamSpec& spec (int index) const noexcept { return specs[size_t (index)]; }
        int findParam (const char* id) const noexcept;
        void setHelp (int index, const char* staticText) noexcept { if (index >= 0 && index < paramCount) specs[size_t (index)].help = staticText; }

        // Resets the editable state to defaults for every node and publishes it.
        void initState();

        void prepare (double sampleRate, int maxBlockSize);

        // ---- editing (message thread) ---------------------------------------
        // Edit the mirror freely, then call commit() to hand it to the audio thread.
        CoreState& state() noexcept { return mirror; }
        const CoreState& state() const noexcept { return mirror; }
        void commit() noexcept;

        // Convenience edits (each commits).
        void setValue (int node, int param, float norm);
        void setValueInEditNode (int param, float norm) { setValue (mirror.editNode, param, norm); }
        void copyNode (int fromNode, int toNode);
        int  addRoute (int source, RouteTarget target, int destIndex, float depthAllNodes, bool bipolar = true);
        void removeRoute (int route);
        void setRouteDepth (int node, int route, float depth);
        int  findRoute (int source, RouteTarget target, int destIndex) const noexcept;

        // Session state: exact restore (used by the DAW project).
        std::string serialize() const;
        bool deserialize (const std::string& text);   // replaces state, commits
        // Presets: same format, but settings marked 'hold' keep their current values.
        bool loadPreset (const std::string& text);
        void setPresetHold (int param, bool hold);

        // MSEG shapes as standalone files (shape library), and random shapes.
        static std::string shapeToText (const MsegShape& shape);
        static bool shapeFromText (const std::string& text, MsegShape& shape);
        void randomizeMseg (int index, uint32_t seed, int numPoints = 6, float smooth = 0.6f);

        const Telemetry* readTelemetry() noexcept;    // newest telemetry, or the last one

        // ---- audio thread ---------------------------------------------------
        void setHostPosition (float x, float y) noexcept { hostX = x; hostY = y; }
        void setMacro (int i, float v) noexcept { if (i >= 0 && i < kNumMacros) macros[size_t (i)] = v; }
        void setMidi (bool gate, float velocity, float modWheel) noexcept { midiGate = gate; midiVel = velocity; midiMw = modWheel; }
        void noteOn() noexcept { pendingNoteOn = true; }

        // Call once per host block before ticking.
        void beginBlock (const Transport& t) noexcept;
        // Run one control tick over up to kControlBlock samples of detector audio
        // (the plugin input, or the sidechain). Channels are summed to mono.
        void tick (const float* const* detector, int numChannels, int offset, int numSamples) noexcept;
        // Call once per host block after the last tick (publishes telemetry).
        void endBlock() noexcept;

        float value (int p) const noexcept { return finalNorm[size_t (p)]; }      // normalized, modulated
        float plain (int p) const noexcept { return specs[size_t (p)].toPlain (finalNorm[size_t (p)]); }
        int   index (int p) const noexcept { return specs[size_t (p)].toIndex (finalNorm[size_t (p)]); }
        float baseValue (int p) const noexcept { return baseNorm[size_t (p)]; }
        float sourceValue (int s) const noexcept { return sources[size_t (s)]; }
        float puckX() const noexcept { return puck.x(); }
        float puckY() const noexcept { return puck.y(); }
        const Puck& puckEngine() const noexcept { return puck; }
        // Ghost pucks: the values 'count' parameters would have with the puck at
        // (x, y), including the current modulation. Audio thread, after tick().
        void valuesAt (float x, float y, const int* params, int count, float* outNorm) noexcept;
        // Increments whenever a discrete parameter changes index, so DSP can crossfade.
        uint32_t discreteChangeCount (int p) const noexcept { return discreteChanges[size_t (p)]; }

        // Indices of the core's own parameters (source settings), for GUIs.
        struct LfoIdx { int sync, rate, div, shape, phase, gear, ratio; };
        struct GearIdx { int division, scale; };
        struct MsegIdx { int sync, rate, div, oneShot, humanize; };
        struct StepIdx { int div, length, swing; };
        struct FollowIdx { int attack, release, gain, rms, hp, lp, sensitivity; };
        struct RandIdx { int rate, mode; };
        std::array<LfoIdx, kNumLfos> lfoIdx {};
        std::array<MsegIdx, kNumMsegs> msegIdx {};
        std::array<StepIdx, kNumStepLanes> stepIdx {};
        FollowIdx followIdx {};
        RandIdx randIdx {};
        GearIdx gearIdx {};
        int firstPluginParam() const noexcept { return numCoreParams; }

    private:
        void registerCoreParams();
        void evaluateSources (const CoreState& s, const float* mono, int n, double dt, double tickPpq);
        void morphAndModulate (const CoreState& s);
        float plainOf (int p) const noexcept { return specs[size_t (p)].toPlain (finalNorm[size_t (p)]); }
        bool  boolOf (int p) const noexcept { return finalNorm[size_t (p)] >= 0.5f; }
        int   intOf (int p) const noexcept { return int (std::lround (plainOf (p))); }

        std::array<ParamSpec, kMaxParams> specs {};
        int paramCount = 0, numCoreParams = 0;

        CoreState mirror {};
        TripleBuffer<CoreState> stateBuffer;
        TripleBuffer<Telemetry> telemetryBuffer;
        Telemetry lastTelemetry {};

        // Audio-thread state
        double sampleRate = 48000.0;
        Transport transport {};
        double blockPpq = 0.0;
        int samplesIntoBlock = 0;
        std::array<float, kMaxParams> baseNorm {}, finalNorm {};
        std::array<int, kMaxParams> lastIndex {};
        std::array<uint32_t, kMaxParams> discreteChanges {};
        std::array<float, kMaxRoutes> effDepth {};
        std::array<float, kNumSources> sources {};
        std::array<float, kNumMacros> macros {};
        std::array<float, kControlBlock> mono {};
        float hostX = 0.5f, hostY = 0.5f, midiVel = 0.0f, midiMw = 0.0f;
        bool midiGate = false, pendingNoteOn = false, prepared = false;
        uint32_t transientCount = 0;
        uint64_t telemetrySeq = 0;

        MorphField field, ghostField;
        Puck puck;
        std::array<Lfo, kNumLfos> lfos {};
        std::array<Mseg, kNumMsegs> msegs {};
        std::array<StepLane, kNumStepLanes> steps {};
        Follower follower;
        RandomSource random;
    };
}
