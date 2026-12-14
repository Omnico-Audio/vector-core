#pragma once

#include "Config.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace vc
{
    // How a parameter responds to the morph position.
    enum class MorphCurve : uint8_t
    {
        Linear = 0,  // plain blend
        Ease,        // lingers near nodes, moves quickly between them
        Step,        // jumps to the nearest node
        Early,       // changes mostly in the first part of a move
        Late,        // changes mostly in the last part of a move
        Count
    };

    // Static description of one morphable parameter. Registered at setup time.
    struct ParamSpec
    {
        char   id[kMaxNameLength]   = {};   // stable id used in saved state
        char   name[kMaxNameLength] = {};   // display name
        float  minValue     = 0.0f;
        float  maxValue     = 1.0f;
        float  defaultValue = 0.0f;         // plain units
        float  skew         = 1.0f;         // <1 = more resolution at the bottom (e.g. Hz)
        int    numSteps     = 0;            // >0 = discrete with this many values
        MorphCurve defaultCurve = MorphCurve::Linear;
        bool   defaultLocked    = false;    // excluded from morphing by default
        const char* help        = "";       // one-line explanation for the GUI help mode (static string)

        bool isDiscrete() const noexcept { return numSteps > 1; }

        float toNormalized (float plain) const noexcept
        {
            const float range = maxValue - minValue;
            if (range <= 0.0f) return 0.0f;
            float t = std::clamp ((plain - minValue) / range, 0.0f, 1.0f);
            if (isDiscrete())
                return std::round (t * float (numSteps - 1)) / float (numSteps - 1);
            if (skew != 1.0f) t = std::pow (t, skew);
            return t;
        }

        float toPlain (float norm) const noexcept
        {
            norm = std::clamp (norm, 0.0f, 1.0f);
            if (isDiscrete())
            {
                const float idx = std::round (norm * float (numSteps - 1));
                return minValue + (maxValue - minValue) * idx / float (numSteps - 1);
            }
            if (skew != 1.0f) norm = std::pow (norm, 1.0f / skew);
            return minValue + (maxValue - minValue) * norm;
        }

        int toIndex (float norm) const noexcept
        {
            if (! isDiscrete()) return 0;
            return int (std::round (std::clamp (norm, 0.0f, 1.0f) * float (numSteps - 1)));
        }

        static ParamSpec make (const char* id, const char* name, float lo, float hi,
                               float def, float skew = 1.0f, int steps = 0)
        {
            ParamSpec s;
            std::snprintf (s.id, sizeof s.id, "%s", id);
            std::snprintf (s.name, sizeof s.name, "%s", name);
            s.minValue = lo; s.maxValue = hi; s.defaultValue = def;
            s.skew = skew; s.numSteps = steps;
            if (steps > 1) s.defaultCurve = MorphCurve::Step;
            return s;
        }

        // Skew so that 'mid' sits at the middle of the knob.
        static float skewForMidpoint (float lo, float hi, float mid)
        {
            return std::log (0.5f) / std::log ((mid - lo) / (hi - lo));
        }
    };
}
