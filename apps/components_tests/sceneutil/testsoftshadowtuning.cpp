// Android filters shadows with a fixed-tap GLES2 PCF kernel rather than the desktop hardware-sampler
// path (see ANDROID-PERFORMANCE.md), so letting the penumbra grow as wide as the desktop build does
// would spread those taps thin enough to look noisy. These tests use the same
// SceneUtil::computeAdaptiveSoftShadowRadius with a narrower, mobile-appropriate multiplier range.
#include <components/sceneutil/softshadowtuning.hpp>

#include <gtest/gtest.h>

namespace
{
    using namespace SceneUtil;

    SoftShadowTuning mobileTuning()
    {
        SoftShadowTuning tuning;
        tuning.mBaseRadius = 1.f;
        tuning.mMinMultiplier = 0.75f; // narrower floor than desktop's 0.5x
        tuning.mMaxMultiplier = 1.4f; // narrower ceiling than desktop's 2.0x, to keep the PCF kernel tight
        return tuning;
    }

    TEST(SoftShadowTuningTest, the_mobile_range_never_exceeds_its_narrower_ceiling)
    {
        const SoftShadowTuning tuning = mobileTuning();
        for (float depth = 10.f; depth <= 1000.f; depth += 50.f)
        {
            const float radius = computeAdaptiveSoftShadowRadius(tuning, 10.f, 1000.f, depth);
            EXPECT_LE(radius, tuning.mBaseRadius * tuning.mMaxMultiplier);
            EXPECT_GE(radius, tuning.mBaseRadius * tuning.mMinMultiplier);
        }
    }

    TEST(SoftShadowTuningTest, matches_the_minimum_multiplier_at_the_cascade_s_near_plane)
    {
        const SoftShadowTuning tuning = mobileTuning();
        EXPECT_FLOAT_EQ(computeAdaptiveSoftShadowRadius(tuning, 10.f, 1000.f, 10.f), tuning.mBaseRadius * 0.75f);
    }

    TEST(SoftShadowTuningTest, matches_the_maximum_multiplier_at_the_cascade_s_far_plane)
    {
        const SoftShadowTuning tuning = mobileTuning();
        EXPECT_FLOAT_EQ(computeAdaptiveSoftShadowRadius(tuning, 10.f, 1000.f, 1000.f), tuning.mBaseRadius * 1.4f);
    }

    TEST(SoftShadowTuningTest, grows_monotonically_with_depth_between_the_two_planes)
    {
        const SoftShadowTuning tuning = mobileTuning();
        float previous = computeAdaptiveSoftShadowRadius(tuning, 10.f, 1000.f, 10.f);
        for (float depth = 60.f; depth <= 1000.f; depth += 50.f)
        {
            const float radius = computeAdaptiveSoftShadowRadius(tuning, 10.f, 1000.f, depth);
            EXPECT_GE(radius, previous) << "depth " << depth;
            previous = radius;
        }
    }

    TEST(SoftShadowTuningTest, hits_exactly_the_midpoint_multiplier_at_the_cascade_s_midpoint_depth)
    {
        const SoftShadowTuning tuning = mobileTuning();
        const float midpointMultiplier = (tuning.mMinMultiplier + tuning.mMaxMultiplier) * 0.5f;
        EXPECT_FLOAT_EQ(
            computeAdaptiveSoftShadowRadius(tuning, 10.f, 1010.f, 510.f), tuning.mBaseRadius * midpointMultiplier);
    }

    TEST(SoftShadowTuningTest, falls_back_to_the_base_radius_for_a_degenerate_cascade_range)
    {
        const SoftShadowTuning tuning = mobileTuning();
        EXPECT_FLOAT_EQ(computeAdaptiveSoftShadowRadius(tuning, 500.f, 500.f, 500.f), tuning.mBaseRadius);
    }
}
