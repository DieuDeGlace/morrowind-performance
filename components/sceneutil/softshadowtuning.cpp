#include "softshadowtuning.hpp"

#include <algorithm>

namespace SceneUtil
{
    float computeAdaptiveSoftShadowRadius(
        const SoftShadowTuning& tuning, float cascadeNear, float cascadeFar, float viewDepth)
    {
        const float span = cascadeFar - cascadeNear;
        // A degenerate or reversed cascade range has no meaningful depth gradient to widen against;
        // fall back to the configured base radius unmodified rather than divide by it.
        if (span <= 0.f)
            return tuning.mBaseRadius;

        const float t = std::clamp((viewDepth - cascadeNear) / span, 0.f, 1.f);
        const float multiplier = tuning.mMinMultiplier + (tuning.mMaxMultiplier - tuning.mMinMultiplier) * t;
        return tuning.mBaseRadius * multiplier;
    }
}
