// Android keeps the GLES2 PCF shadow filter instead of the desktop hardware-shadow-sampler path and
// has no compute-shader clustering (see ANDROID-PERFORMANCE.md), so rendering a point-light shadow
// map is relatively more expensive here. These tests exercise the same SceneUtil::ClusteredLightShadowBudget
// with a smaller caster budget and a longer, steadier hold time, favouring stability over responsiveness.
#include <components/sceneutil/clusteredlightshadows.hpp>

#include <gtest/gtest.h>

namespace
{
    using namespace SceneUtil;

    ShadowCasterCandidate candidate(int id, float distance, float radius = 200.f, float brightness = 1.f)
    {
        ShadowCasterCandidate out;
        out.mLightId = id;
        out.mDistance = distance;
        out.mRadius = radius;
        out.mBrightness = brightness;
        return out;
    }

    ShadowCasterSettings mobileBudget()
    {
        ShadowCasterSettings settings;
        settings.mMaxShadowCasters = 2; // half the desktop budget; fill rate is the scarce resource here
        settings.mMinHoldFrames = 30; // hold longer than desktop so casters do not thrash on a weak GPU
        settings.mSwapMargin = 1.3f; // a wider margin than desktop, again trading responsiveness for stability
        return settings;
    }

    TEST(ClusteredLightShadowBudgetTest, never_exceeds_the_mobile_caster_budget_no_matter_how_many_lights_exist)
    {
        ClusteredLightShadowBudget budget(mobileBudget());

        std::vector<ShadowCasterCandidate> candidates;
        for (int i = 0; i < 500; ++i)
            candidates.push_back(candidate(i, 50.f + i));

        for (int frame = 0; frame < 5; ++frame)
        {
            budget.update(candidates);
            EXPECT_LE(budget.getActiveCasters().size(), 2u)
                << "mobile shadow-map cost must stay fixed at half the desktop budget";
        }
    }

    TEST(ClusteredLightShadowBudgetTest, grants_the_two_closest_candidates_when_only_two_slots_exist)
    {
        ClusteredLightShadowBudget budget(mobileBudget());
        budget.update({ candidate(1, 100.f), candidate(2, 2000.f), candidate(3, 300.f) });

        EXPECT_TRUE(budget.isShadowCaster(1));
        EXPECT_TRUE(budget.isShadowCaster(3));
        EXPECT_FALSE(budget.isShadowCaster(2));
    }

    TEST(ClusteredLightShadowBudgetTest, holds_a_slot_for_the_full_mobile_hold_time_before_considering_a_swap)
    {
        ClusteredLightShadowBudget budget(mobileBudget());
        const std::vector<ShadowCasterCandidate> full{ candidate(1, 100.f), candidate(2, 200.f) };
        budget.update(full);
        ASSERT_TRUE(budget.isShadowCaster(2)); // the weaker of the two incumbents

        std::vector<ShadowCasterCandidate> withChallenger = full;
        withChallenger.push_back(candidate(3, 10.f, 500.f, 5.f)); // a dramatically stronger challenger

        for (unsigned int frame = 0; frame < mobileBudget().mMinHoldFrames - 1; ++frame)
            budget.update(withChallenger);
        EXPECT_TRUE(budget.isShadowCaster(2)) << "the mobile hold time is longer and must still be respected";

        for (unsigned int frame = 0; frame < 5; ++frame)
            budget.update(withChallenger);
        EXPECT_TRUE(budget.isShadowCaster(3)) << "once held long enough, a dramatically stronger light still wins";
        EXPECT_FALSE(budget.isShadowCaster(2));
    }

    TEST(ClusteredLightShadowBudgetTest, equally_important_candidates_do_not_churn_between_frames)
    {
        // Stability matters even more on mobile, where re-rendering a shadow map is relatively more
        // expensive: a tie must never cause a swap, frame after frame.
        ClusteredLightShadowBudget budget(mobileBudget());
        const std::vector<ShadowCasterCandidate> tied{ candidate(1, 150.f), candidate(2, 150.f),
            candidate(3, 150.f) };
        budget.update(tied);
        const std::vector<int> initial = budget.getActiveCasters();

        for (int frame = 0; frame < 100; ++frame)
        {
            budget.update(tied);
            EXPECT_EQ(budget.getActiveCasters(), initial) << "frame " << frame;
        }
    }

    TEST(ClusteredLightShadowBudgetTest, the_wider_mobile_margin_rejects_swaps_desktop_would_have_allowed)
    {
        ClusteredLightShadowBudget budget(mobileBudget());
        const std::vector<ShadowCasterCandidate> full{ candidate(1, 100.f), candidate(2, 200.f) };
        budget.update(full);

        // This challenger clears the desktop margin (1.15x) but not the wider mobile one (1.3x).
        std::vector<ShadowCasterCandidate> withChallenger = full;
        withChallenger.push_back(candidate(3, 178.f));

        for (unsigned int frame = 0; frame <= mobileBudget().mMinHoldFrames; ++frame)
            budget.update(withChallenger);

        EXPECT_TRUE(budget.isShadowCaster(2));
        EXPECT_FALSE(budget.isShadowCaster(3));
    }
}
