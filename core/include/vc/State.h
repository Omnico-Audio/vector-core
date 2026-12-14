#pragma once

#include "Config.h"
#include "Parameter.h"
#include <array>

namespace vc
{
    // ---- Modulation sources -------------------------------------------------
    // Every source outputs a value in [0, 1]. A route decides whether it is used
    // unipolar (0..1) or bipolar (-1..1).
    enum SourceId : int
    {
        SrcLfo1 = 0, SrcLfo2, SrcLfo3, SrcLfo4,
        SrcMseg1, SrcMseg2, SrcMseg3, SrcMseg4,
        SrcStep1, SrcStep2,
        SrcFollower,
        SrcTransient,     // decaying pulse on each detected transient
        SrcRandom,
        SrcPuckX, SrcPuckY, SrcPuckSpeed, SrcPuckAngle,
        SrcMidiGate, SrcMidiVelocity, SrcMidiModWheel,
        SrcMacro1,
        kNumSources = SrcMacro1 + kNumMacros
    };

    const char* sourceName (int sourceId) noexcept;

    // ---- Routes -------------------------------------------------------------
    enum class RouteTarget : uint8_t
    {
        Param = 0,    // modulates a parameter (including source settings: mod of mod)
        RouteDepth    // modulates the depth of another route
    };

    struct Route
    {
        uint8_t     enabled   = 0;
        uint8_t     source    = 0;      // SourceId
        RouteTarget target    = RouteTarget::Param;
        uint8_t     bipolar   = 1;
        uint16_t    destIndex = 0;      // param index or route index
        float       bend      = 0.0f;   // -1..1 response curve on the source value
    };

    // ---- Shape data that is not morphed (crossfaded instead) ---------------
    struct MsegPoint { float x = 0, y = 0, curve = 0; };  // curve -1..1 bends the segment that ends here

    struct MsegShape
    {
        int numPoints = 3;
        std::array<MsegPoint, kMaxMsegPoints> points {{ {0.f, 0.f, 0.f}, {0.5f, 1.f, 0.f}, {1.f, 0.f, 0.f} }};
    };

    struct Step
    {
        float level   = 1.0f;   // 0..1
        float chance  = 1.0f;   // probability the step plays
        int   ratchet = 1;      // repeats within the step (1..4)
        float attack  = 0.02f;  // fraction of the (sub)step
        float release = 0.6f;   // fraction of the (sub)step
    };

    struct StepLaneData
    {
        std::array<Step, kMaxSteps> steps {};
    };

    // ---- Puck motion --------------------------------------------------------
    enum class PuckMotion : uint8_t
    {
        Manual = 0,  // follows host X/Y (drag or automation), with glide
        Orbit,       // ellipse around host X/Y, synced
        Physics,     // spring back to host X/Y; pushed by transients / follower
        AutoPilot,   // glides through a node sequence, advanced by the clock
        PathPlay     // plays a recorded path, synced to the host
    };

    struct PuckConfig
    {
        PuckMotion motion = PuckMotion::Manual;
        float glideMs     = 30.0f;
        // Orbit
        float orbitRadiusX = 0.25f, orbitRadiusY = 0.25f;
        int   orbitDivision = 2;           // index into kDivisionBeats
        float orbitPhase    = 0.0f;
        // Physics
        float stiffness = 40.0f;           // spring constant (1/s^2)
        float damping   = 6.0f;            // 1/s
        float pushX = 0.0f, pushY = 0.35f; // impulse direction * strength per transient
        float followerPush = 0.0f;         // continuous push from the follower
        // AutoPilot
        int   autopilotLength = 0;
        std::array<uint8_t, kMaxAutopilot> autopilotNodes {};
        int   autopilotDivision = 2;
        float autopilotGlide = 0.5f;       // fraction of a step spent gliding
        // Recorded path, evenly spaced over pathBeats
        int   pathLength = 0;
        float pathBeats  = 16.0f;
        std::array<float, kMaxPathPoints> pathX {}, pathY {};
    };

    enum class MorphMode : uint8_t { Corner = 0, Constellation };

    // ---- Whole engine state -------------------------------------------------
    // Plain data: copied between threads by a lock-free triple buffer and
    // serialised for preset/session save.
    struct CoreState
    {
        MorphMode mode     = MorphMode::Corner;
        int   numNodes     = 4;            // Constellation: 1..kMaxNodes
        float radius       = 0.35f;        // Constellation kernel radius
        std::array<float, kMaxNodes> nodeX {}, nodeY {};
        int   editNode     = 0;            // which snapshot knob edits write to

        // Normalized parameter values per snapshot. Locked params use 'locked'.
        std::array<std::array<float, kMaxParams>, kMaxNodes> values {};
        std::array<float, kMaxParams>   locked {};
        std::array<uint8_t, kMaxParams> isLocked {};
        std::array<MorphCurve, kMaxParams> curve {};
        // Settings that keep their current value when a preset loads (session only).
        std::array<uint8_t, kMaxParams> presetHold {};

        // Routes: topology is global, depth is per snapshot, so it morphs.
        std::array<Route, kMaxRoutes> routes {};
        std::array<std::array<float, kMaxRoutes>, kMaxNodes> routeDepth {};

        std::array<MsegShape, kNumMsegs> msegs {};
        std::array<StepLaneData, kNumStepLanes> stepLanes {};
        // Per source: reset phase / retrigger on a transient or a MIDI note (bit per SourceId)
        uint64_t retriggerOnTransient = 0;
        uint64_t retriggerOnNote = 0;

        PuckConfig puck {};
        uint32_t version = 1;
    };
}
