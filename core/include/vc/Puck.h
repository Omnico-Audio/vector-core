#pragma once

#include "Config.h"
#include "MorphField.h"
#include "Sources.h"
#include "State.h"
#include <array>
#include <cmath>

namespace vc
{
    // Moves the puck. The host X/Y (drag or automation) is always the anchor;
    // the motion mode decides what happens around it.
    class Puck
    {
    public:
        void reset (float x, float y) noexcept
        {
            px = gx = x; py = gy = y; vx = vy = 0.0f; prevX = x; prevY = y;
            speed = angle = 0.0f; clock = {}; apBeat = 0.0; histWrite = 0; histTick = 0;
            hist.fill ({ x, y });
        }

        void tick (const CoreState& s, float targetX, float targetY, const Transport& t, double ppq,
                   double dt, bool transient, float followerLevel) noexcept
        {
            const auto& c = s.puck;
            const float fdt = float (dt);

            // Glide the anchor toward the host position.
            const float g = c.glideMs <= 0.1f ? 1.0f : 1.0f - std::exp (-fdt / (c.glideMs * 0.001f));
            gx += (targetX - gx) * g;
            gy += (targetY - gy) * g;

            switch (c.motion)
            {
                case PuckMotion::Manual: px = gx; py = gy; break;

                case PuckMotion::Orbit:
                {
                    const double beats = kDivisionBeats[clampDiv (c.orbitDivision)];
                    const double pos = clock.advance (true, 0.0, beats, t, ppq, dt) + c.orbitPhase;
                    const float th = float ((pos - std::floor (pos)) * 6.283185307179586);
                    px = gx + c.orbitRadiusX * std::cos (th);
                    py = gy + c.orbitRadiusY * std::sin (th);
                    break;
                }

                case PuckMotion::Physics:
                {
                    if (transient) { vx += c.pushX * 6.0f; vy += c.pushY * 6.0f; }
                    const float ax = -c.stiffness * (px - gx) - c.damping * vx + c.followerPush * followerLevel * c.pushX * 10.0f;
                    const float ay = -c.stiffness * (py - gy) - c.damping * vy + c.followerPush * followerLevel * c.pushY * 10.0f;
                    vx += ax * fdt; vy += ay * fdt;           // semi-implicit Euler
                    px += vx * fdt; py += vy * fdt;
                    if (px < 0.0f) { px = 0.0f; vx = -vx * 0.5f; } else if (px > 1.0f) { px = 1.0f; vx = -vx * 0.5f; }
                    if (py < 0.0f) { py = 0.0f; vy = -vy * 0.5f; } else if (py > 1.0f) { py = 1.0f; vy = -vy * 0.5f; }
                    break;
                }

                case PuckMotion::AutoPilot:
                {
                    const int len = c.autopilotLength;
                    if (len <= 0) { px = gx; py = gy; break; }
                    const double stepBeats = kDivisionBeats[clampDiv (c.autopilotDivision)];
                    if (t.isPlaying) apBeat = ppq; else apBeat += dt * t.bpm / 60.0;
                    const double pos = apBeat / stepBeats;
                    const auto k = (int64_t) std::floor (pos);
                    const float local = float (pos - double (k));
                    const int cur = int (((k % len) + len) % len);
                    const int prev = (cur + len - 1) % len;
                    float ax, ay, bx, by;
                    nodePosition (s, c.autopilotNodes[prev], ax, ay);
                    nodePosition (s, c.autopilotNodes[cur], bx, by);
                    const float glide = std::fmax (0.001f, std::fmin (1.0f, c.autopilotGlide));
                    float u = std::fmin (1.0f, local / glide);
                    u = u * u * (3.0f - 2.0f * u);
                    px = ax + (bx - ax) * u;
                    py = ay + (by - ay) * u;
                    break;
                }

                case PuckMotion::PathPlay:
                {
                    const int n = c.pathLength;
                    if (n < 2) { px = gx; py = gy; break; }
                    if (t.isPlaying) apBeat = ppq; else apBeat += dt * t.bpm / 60.0;
                    const double beats = std::fmax (0.25, double (c.pathBeats));
                    const double f = (apBeat / beats - std::floor (apBeat / beats)) * n;
                    const int i0 = int (f) % n, i1 = (i0 + 1) % n;
                    const float u = float (f - std::floor (f));
                    px = c.pathX[i0] + (c.pathX[i1] - c.pathX[i0]) * u;
                    py = c.pathY[i0] + (c.pathY[i1] - c.pathY[i0]) * u;
                    break;
                }
            }

            px = clamp01 (px); py = clamp01 (py);

            // Speed (field-widths per second, smoothed) and direction of travel.
            const float dx = px - prevX, dy = py - prevY;
            const float inst = std::sqrt (dx * dx + dy * dy) / std::fmax (fdt, 1e-6f);
            speed += (inst - speed) * (1.0f - std::exp (-fdt / 0.05f));
            if (dx * dx + dy * dy > 1e-10f)
                angle = float ((std::atan2 (dy, dx) + 3.141592653589793) / 6.283185307179586);
            prevX = px; prevY = py;

            // Position history for delayed "ghost" pucks (every 4th tick).
            if ((++histTick & 3) == 0) { hist[histWrite] = { px, py }; histWrite = (histWrite + 1) % kHistory; }
            histDt = dt * 4.0;
        }

        float x() const noexcept { return px; }
        float y() const noexcept { return py; }
        float speedNormalized() const noexcept { return std::fmin (1.0f, speed / 4.0f); }  // 4 widths/s = full
        float angleNormalized() const noexcept { return angle; }

        // Where the puck was 'beats' ago (for ghost pucks). Clamped to the history length.
        void positionBeatsAgo (double beats, double bpm, float& x, float& y) const noexcept
        {
            const double seconds = beats * 60.0 / std::fmax (bpm, 1.0);
            int back = histDt > 0.0 ? int (seconds / histDt) : 0;
            back = back < 0 ? 0 : (back >= kHistory - 1 ? kHistory - 1 : back);
            const int idx = ((histWrite - 1 - back) % kHistory + kHistory) % kHistory;
            x = hist[idx].x; y = hist[idx].y;
        }

        static void nodePosition (const CoreState& s, int node, float& x, float& y) noexcept
        {
            if (s.mode == MorphMode::Corner) { MorphField::cornerPosition (node & 3, x, y); return; }
            node = node < 0 ? 0 : (node >= kMaxNodes ? kMaxNodes - 1 : node);
            x = s.nodeX[node]; y = s.nodeY[node];
        }

    private:
        static float clamp01 (float v) noexcept { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
        static int clampDiv (int d) noexcept { return d < 0 ? 0 : (d >= kNumDivisions ? kNumDivisions - 1 : d); }

        struct P { float x, y; };
        static constexpr int kHistory = 8192;
        std::array<P, kHistory> hist {};
        int histWrite = 0; uint32_t histTick = 0; double histDt = 0.0;

        float px = 0.5f, py = 0.5f, gx = 0.5f, gy = 0.5f, vx = 0, vy = 0;
        float prevX = 0.5f, prevY = 0.5f, speed = 0, angle = 0;
        PhaseClock clock;
        double apBeat = 0.0;
    };
}
