#ifndef OPENMW_COMPONENTS_SCENEUTIL_SOFTSHADOWTUNING_H
#define OPENMW_COMPONENTS_SCENEUTIL_SOFTSHADOWTUNING_H

namespace SceneUtil
{
    struct SoftShadowTuning
    {
        // Mirrors the existing "soft shadow radius" multiplier from Settings::ShadowsCategory.
        float mBaseRadius = 1.f;
        float mMinMultiplier = 0.5f;
        // Widest the penumbra is allowed to grow relative to mBaseRadius. This bounds how much extra
        // the soft filter can spread its existing eight taps, so distant shadows cannot become more
        // expensive to sample than near ones, only blurrier.
        float mMaxMultiplier = 2.f;
    };

    /// @brief Cheap, blocker-search-free approximation of PCSS-style penumbra growth.
    /// @par Real contact hardening needs a blocker search per shaded pixel. This instead widens the
    /// existing fixed-sample soft filter using only the shaded point's depth within its shadow
    /// cascade, so there is no added sampling cost over the existing filter: the shader still takes
    /// the same eight taps, just spread across a radius computed by this function.
    /// @param tuning The configured base radius and the multiplier range it may vary within.
    /// @param cascadeNear Near distance of the active shadow cascade.
    /// @param cascadeFar Far distance of the active shadow cascade.
    /// @param viewDepth Distance associated with the shaded point, expected to already be clamped by
    /// the caller into [cascadeNear, cascadeFar].
    float computeAdaptiveSoftShadowRadius(
        const SoftShadowTuning& tuning, float cascadeNear, float cascadeFar, float viewDepth);
}

#endif
