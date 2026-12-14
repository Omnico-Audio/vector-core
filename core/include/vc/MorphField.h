#pragma once

#include "Config.h"
#include "Parameter.h"
#include "State.h"
#include <array>
#include <cmath>

namespace vc
{
    // Computes how much each snapshot contributes at a puck position.
    // One weight set is computed per morph curve, so each parameter can follow
    // its own curve at the cost of five small weight sets per control tick.
    class MorphField
    {
    public:
        using Weights = std::array<float, kMaxNodes>;

        static void cornerPosition (int i, float& x, float& y) noexcept
        {
            x = (i & 1) ? 1.0f : 0.0f;   // 0: bottom-left, 1: bottom-right
            y = (i & 2) ? 1.0f : 0.0f;   // 2: top-left,    3: top-right
        }

        void compute (const CoreState& s, float px, float py) noexcept
        {
            px = clamp01 (px); py = clamp01 (py);
            activeNodes = s.mode == MorphMode::Corner ? 4 : clampNodes (s.numNodes);

            for (int c = 0; c < int (MorphCurve::Count); ++c)
            {
                auto& w = weights[c];
                w.fill (0.0f);
                if (s.mode == MorphMode::Corner)
                    computeCorner (w, (MorphCurve) c, px, py);
                else
                    computeConstellation (w, (MorphCurve) c, s, px, py);
            }
        }

        const Weights& get (MorphCurve c) const noexcept { return weights[int (c)]; }
        int numActive() const noexcept { return activeNodes; }

        // Index of the strongest node for a curve (used for discrete parameters).
        int dominant (MorphCurve c) const noexcept
        {
            const auto& w = weights[int (c)];
            int best = 0;
            for (int i = 1; i < activeNodes; ++i) if (w[i] > w[best]) best = i;
            return best;
        }

    private:
        static float clamp01 (float v) noexcept { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
        static int clampNodes (int n) noexcept { return n < 1 ? 1 : (n > kMaxNodes ? kMaxNodes : n); }

        static float axisCurve (MorphCurve c, float t) noexcept
        {
            switch (c)
            {
                case MorphCurve::Ease:  return t * t * (3.0f - 2.0f * t);
                case MorphCurve::Step:  return t < 0.5f ? 0.0f : 1.0f;
                case MorphCurve::Early: return 1.0f - (1.0f - t) * (1.0f - t);
                case MorphCurve::Late:  return t * t;
                default:                return t;
            }
        }

        void computeCorner (Weights& w, MorphCurve c, float x, float y) const noexcept
        {
            const float tx = axisCurve (c, x), ty = axisCurve (c, y);
            w[0] = (1.0f - tx) * (1.0f - ty);
            w[1] = tx * (1.0f - ty);
            w[2] = (1.0f - tx) * ty;
            w[3] = tx * ty;
        }

        void computeConstellation (Weights& w, MorphCurve c, const CoreState& s, float x, float y) const noexcept
        {
            const int n = activeNodes;
            const float r = std::fmax (s.radius, 0.02f);
            std::array<float, kMaxNodes> d2 {};
            float dmin = 1e9f; int nearest = 0;
            for (int i = 0; i < n; ++i)
            {
                const float dx = x - s.nodeX[i], dy = y - s.nodeY[i];
                d2[i] = dx * dx + dy * dy;
                if (d2[i] < dmin) { dmin = d2[i]; nearest = i; }
            }

            if (c == MorphCurve::Step) { w[nearest] = 1.0f; return; }

            // Gaussian kernel relative to the nearest node: the nearest always
            // has weight 1 before normalising, so far-away pucks never underflow.
            float sum = 0.0f;
            for (int i = 0; i < n; ++i)
            {
                float k = std::exp (-(d2[i] - dmin) / (r * r));
                switch (c)
                {
                    case MorphCurve::Ease:  k = k * k; break;            // sharper near nodes
                    case MorphCurve::Early: k = std::sqrt (k); break;     // softer, reaches further
                    case MorphCurve::Late:  k = k * k * k; break;
                    default: break;
                }
                w[i] = k; sum += k;
            }
            const float inv = 1.0f / sum;
            for (int i = 0; i < n; ++i) w[i] *= inv;
        }

        std::array<Weights, size_t (MorphCurve::Count)> weights {};
        int activeNodes = 4;
    };
}
