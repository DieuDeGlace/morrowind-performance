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

    ShadowCasterSettings desktopBudget()
    {
        ShadowCasterSettings settings;
        settings.mMaxShadowCasters = 4;
        settings.mMinHoldFrames = 15;
        settings.mSwapMargin = 1.15f;
        return settings;
    }

    TEST(ClusteredLightShadowBudgetTest, grants_slots_to_the_closest_brightest_candidates_first)
    {
        // Importance ranks, closest/brightest first: 1 (d=100), 5 (d=150), 3 (d=300), 2 (d=2000), 4 (d=5000).
        // With a budget of four, only the single weakest candidate (4) should miss out on a slot.
        ClusteredLightShadowBudget budget(desktopBudget());
        budget.update({ candidate(1, 100.f), candidate(2, 2000.f), candidate(3, 300.f), candidate(4, 5000.f),
            candidate(5, 150.f) });

        EXPECT_TRUE(budget.isShadowCaster(1));
        EXPECT_TRUE(budget.isShadowCaster(3));
        EXPECT_TRUE(budget.isShadowCaster(5));
        EXPECT_TRUE(budget.isShadowCaster(2));
        EXPECT_FALSE(budget.isShadowCaster(4));
    }

    TEST(ClusteredLightShadowBudgetTest, never_exceeds_the_configured_caster_budget_no_matter_how_many_lights_exist)
    {
        ClusteredLightShadowBudget budget(desktopBudget());

        std::vector<ShadowCasterCandidate> candidates;
        for (int i = 0; i < 500; ++i)
            candidates.push_back(candidate(i, 50.f + i));

        for (int frame = 0; frame < 5; ++frame)
        {
            budget.update(candidates);
            EXPECT_LE(budget.getActiveCasters().size(), 4u)
                << "shadow-map cost must stay fixed regardless of how many lights are in the cluster";
        }
    }

    TEST(ClusteredLightShadowBudgetTest, keeps_a_newly_granted_slot_for_at_least_the_minimum_hold_time)
    {
        ClusteredLightShadowBudget budget(desktopBudget());
        const std::vector<ShadowCasterCandidate> full{ candidate(1, 100.f), candidate(2, 150.f), candidate(3, 200.f),
            candidate(4, 250.f) };
        budget.update(full);
        ASSERT_TRUE(budget.isShadowCaster(4)); // the weakest incumbent, most at risk of eviction

        // A much stronger challenger appears, but not for long enough to clear the hold time: each
        // update() call ages the incumbents by one frame, so stop one short of the hold threshold.
        std::vector<ShadowCasterCandidate> withChallenger = full;
        withChallenger.push_back(candidate(5, 10.f, 500.f, 5.f));
        for (unsigned int frame = 0; frame < desktopBudget().mMinHoldFrames - 1; ++frame)
            budget.update(withChallenger);

        EXPECT_TRUE(budget.isShadowCaster(4)) << "an incumbent should not be evicted before its minimum hold time";
        EXPECT_FALSE(budget.isShadowCaster(5));
    }

    TEST(ClusteredLightShadowBudgetTest, swaps_in_a_challenger_once_the_hold_time_and_margin_are_both_satisfied)
    {
        ClusteredLightShadowBudget budget(desktopBudget());
        const std::vector<ShadowCasterCandidate> full{ candidate(1, 100.f), candidate(2, 150.f), candidate(3, 200.f),
            candidate(4, 250.f) };
        budget.update(full);
        ASSERT_TRUE(budget.isShadowCaster(4)); // the weakest incumbent, most likely to be displaced

        std::vector<ShadowCasterCandidate> withChallenger = full;
        withChallenger.push_back(candidate(5, 10.f, 500.f, 5.f)); // comfortably brighter and closer

        for (unsigned int frame = 0; frame <= desktopBudget().mMinHoldFrames; ++frame)
            budget.update(withChallenger);

        EXPECT_TRUE(budget.isShadowCaster(5)) << "a sufficiently stronger challenger should win the slot";
        EXPECT_FALSE(budget.isShadowCaster(4));
    }

    TEST(ClusteredLightShadowBudgetTest, requires_a_swap_margin_before_evicting_a_held_incumbent)
    {
        ClusteredLightShadowBudget budget(desktopBudget());
        const std::vector<ShadowCasterCandidate> full{ candidate(1, 100.f), candidate(2, 150.f), candidate(3, 200.f),
            candidate(4, 250.f) };
        budget.update(full);

        // A marginally stronger challenger (under the configured 1.15x margin) should not cause churn.
        std::vector<ShadowCasterCandidate> withChallenger = full;
        withChallenger.push_back(candidate(5, 248.f));

        for (unsigned int frame = 0; frame <= desktopBudget().mMinHoldFrames; ++frame)
            budget.update(withChallenger);

        EXPECT_TRUE(budget.isShadowCaster(4));
        EXPECT_FALSE(budget.isShadowCaster(5));
    }

    TEST(ClusteredLightShadowBudgetTest, a_zero_caster_budget_never_grants_any_slot)
    {
        ShadowCasterSettings settings = desktopBudget();
        settings.mMaxShadowCasters = 0;
        ClusteredLightShadowBudget budget(settings);

        for (int frame = 0; frame < 3; ++frame)
        {
            budget.update({ candidate(1, 10.f), candidate(2, 20.f) });
            EXPECT_TRUE(budget.getActiveCasters().empty());
        }
    }

    TEST(ClusteredLightShadowBudgetTest, leaves_unused_slots_empty_when_fewer_lights_exist_than_the_budget)
    {
        ClusteredLightShadowBudget budget(desktopBudget()); // budget for 4, only 2 candidates ever exist
        budget.update({ candidate(1, 100.f), candidate(2, 200.f) });

        EXPECT_EQ(budget.getActiveCasters().size(), 2u);
        EXPECT_TRUE(budget.isShadowCaster(1));
        EXPECT_TRUE(budget.isShadowCaster(2));
    }

    TEST(ClusteredLightShadowBudgetTest, equally_important_candidates_do_not_churn_between_frames)
    {
        // Two lights that are, frame after frame, exactly as important as each other should never
        // swap: a challenger only wins by exceeding the incumbent's score, so a tie never qualifies.
        ClusteredLightShadowBudget budget(desktopBudget());
        const std::vector<ShadowCasterCandidate> tied{ candidate(1, 150.f), candidate(2, 150.f), candidate(3, 150.f),
            candidate(4, 150.f), candidate(5, 150.f) };
        budget.update(tied);
        const std::vector<int> initial = budget.getActiveCasters();

        for (int frame = 0; frame < 100; ++frame)
        {
            budget.update(tied);
            EXPECT_EQ(budget.getActiveCasters(), initial) << "frame " << frame;
        }
    }

    TEST(ClusteredLightShadowBudgetTest, frees_a_slot_immediately_once_its_light_is_no_longer_a_candidate)
    {
        ClusteredLightShadowBudget budget(desktopBudget());
        budget.update({ candidate(1, 100.f), candidate(2, 150.f) });
        ASSERT_TRUE(budget.isShadowCaster(1));

        budget.update({ candidate(2, 150.f), candidate(3, 180.f) });

        EXPECT_FALSE(budget.isShadowCaster(1));
        EXPECT_TRUE(budget.isShadowCaster(3));
    }
}
