// Vector Core - shared modulation and XY morph engine.
// Framework-agnostic C++17. No allocation, locks or I/O on the audio thread.
#pragma once

#include <cstddef>
#include <cstdint>

namespace vc
{
    // Capacity limits. Everything is preallocated to these sizes so the audio
    // thread never allocates.
    constexpr int kMaxParams       = 256;  // morphable parameters (core-owned + plugin-owned)
    constexpr int kMaxNodes        = 32;   // snapshots (4 used in Corner mode)
    constexpr int kMaxRoutes       = 64;   // modulation routes
    constexpr int kNumMacros       = 16;
    constexpr int kNumLfos         = 4;
    constexpr int kNumMsegs        = 4;
    constexpr int kNumStepLanes    = 2;
    constexpr int kMaxMsegPoints   = 32;
    constexpr int kMaxSteps        = 32;
    constexpr int kMaxPathPoints   = 512;  // recorded puck path
    constexpr int kMaxAutopilot    = 16;   // autopilot node sequence
    constexpr int kControlBlock    = 32;   // samples per control-rate tick
    constexpr int kMaxNameLength   = 32;

    struct Transport
    {
        double sampleRate  = 48000.0;
        double bpm         = 120.0;
        double ppqPosition = 0.0;   // quarter notes since song start, at block start
        bool   isPlaying   = false;
    };

    // Musical divisions in quarter notes (beats), used by synced sources.
    constexpr int kNumDivisions = 16;
    constexpr double kDivisionBeats[kNumDivisions] = {
        16.0, 8.0, 4.0, 3.0, 2.0, 4.0 / 3.0, 1.5, 1.0,        // 4 bars .. 1/4
        2.0 / 3.0, 0.75, 0.5, 1.0 / 3.0, 0.375, 0.25,         // 1/4T .. 1/16
        1.0 / 6.0, 0.125                                       // 1/16T, 1/32
    };
    constexpr const char* kDivisionNames[kNumDivisions] = {
        "4 bars", "2 bars", "1 bar", "1/2.", "1/2", "1/2T", "1/4.", "1/4",
        "1/4T", "1/8.", "1/8", "1/8T", "1/16.", "1/16", "1/16T", "1/32"
    };
}
