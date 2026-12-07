#include <components/sceneutil/softshadowtuning.hpp>

#include <cmath>
#include <gtest/gtest.h>

namespace
{
    using namespace SceneUtil;

    SoftShadowTuning desktopTuning()
    {
        SoftShadowTuning tuning;
        tuning.mBaseRadius = 1.5f;
        tuning.mMinMultiplier = 0.5f;
        tuning.mMaxMultiplier = 2.f;
        return tuning;
    }

    TEST(SoftShadowTuningTest, matches_the_minimum_multiplier_at_the_cascade_s_near_plane)
    {
        const SoftShadowTuning tuning = desktopTuning();
        EXPECT_FLOAT_EQ(computeAdaptiveSoftShadowRadius(tuning, 10.f, 1000.f, 10.f), 1.5f * 0.5f);
    }

    TEST(SoftShadowTuningTest, matches_the_maximum_multiplier_at_the_cascade_s_far_plane)
    {
        const SoftShadowTuning tuning = desktopTuning();
        EXPECT_FLOAT_EQ(computeAdaptiveSoftShadowRadius(tuning, 10.f, 1000.f, 1000.f), 1.5f * 2.f);
    }

    TEST(SoftShadowTuningTest, grows_monotonically_with_depth_between_the_two_planes)
    {
        const SoftShadowTuning tuning = desktopTuning();
        float previous = computeAdaptiveSoftShadowRadius(tuning, 10.f, 1000.f, 10.f);
        for (float depth = 60.f; depth <= 1000.f; depth += 50.f)
        {
            const float radius = computeAdaptiveSoftShadowRadius(tuning, 10.f, 1000.f, depth);
            EXPECT_GE(radius, previous) << "depth " << depth;
            previous = radius;
        }
    }

    TEST(SoftShadowTuningTest, clamps_depth_outside_the_cascade_instead_of_extrapolating)
    {
        const SoftShadowTuning tuning = desktopTuning();
        EXPECT_FLOAT_EQ(computeAdaptiveSoftShadowRadius(tuning, 10.f, 1000.f, -500.f),
            computeAdaptiveSoftShadowRadius(tuning, 10.f, 1000.f, 10.f));
        EXPECT_FLOAT_EQ(computeAdaptiveSoftShadowRadius(tuning, 10.f, 1000.f, 5000.f),
            computeAdaptiveSoftShadowRadius(tuning, 10.f, 1000.f, 1000.f));
    }

    TEST(SoftShadowTuningTest, falls_back_to_the_base_radius_for_a_degenerate_cascade_range)
    {
        const SoftShadowTuning tuning = desktopTuning();
        EXPECT_FLOAT_EQ(computeAdaptiveSoftShadowRadius(tuning, 500.f, 500.f, 500.f), tuning.mBaseRadius);
        EXPECT_FLOAT_EQ(computeAdaptiveSoftShadowRadius(tuning, 500.f, 10.f, 200.f), tuning.mBaseRadius);
    }

    TEST(SoftShadowTuningTest, hits_exactly_the_midpoint_multiplier_at_the_cascade_s_midpoint_depth)
    {
        const SoftShadowTuning tuning = desktopTuning();
        const float midpointMultiplier = (tuning.mMinMultiplier + tuning.mMaxMultiplier) * 0.5f;
        EXPECT_FLOAT_EQ(
            computeAdaptiveSoftShadowRadius(tuning, 10.f, 1010.f, 510.f), tuning.mBaseRadius * midpointMultiplier);
    }

    TEST(SoftShadowTuningTest, stays_finite_across_an_extremely_wide_cascade_range)
    {
        const SoftShadowTuning tuning = desktopTuning();
        const float radius = computeAdaptiveSoftShadowRadius(tuning, 0.01f, 1e8f, 5e7f);
        EXPECT_TRUE(std::isfinite(radius));
        EXPECT_GE(radius, tuning.mBaseRadius * tuning.mMinMultiplier);
        EXPECT_LE(radius, tuning.mBaseRadius * tuning.mMaxMultiplier);
    }

    TEST(SoftShadowTuningTest, scales_directly_with_the_configured_base_radius)
    {
        SoftShadowTuning narrow = desktopTuning();
        SoftShadowTuning wide = desktopTuning();
        wide.mBaseRadius *= 2.f;

        EXPECT_FLOAT_EQ(computeAdaptiveSoftShadowRadius(wide, 10.f, 1000.f, 400.f),
            computeAdaptiveSoftShadowRadius(narrow, 10.f, 1000.f, 400.f) * 2.f);
    }
}
