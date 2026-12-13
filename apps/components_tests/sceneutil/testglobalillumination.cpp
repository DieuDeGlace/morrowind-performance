// Android has no compute-shader clustering path (see ANDROID-PERFORMANCE.md), so any ambient bounce
// approximation has to lean even harder on amortising its cost across frames than the desktop build
// does. These tests exercise the same SceneUtil::GlobalIlluminationGrid with a smaller grid and a
// tighter per-frame probe budget, representative of what the mobile renderer could afford.
#include <components/sceneutil/globalillumination.hpp>

#include <gtest/gtest.h>
#include <unordered_set>

namespace
{
    using namespace SceneUtil;

    GISettings mobileGrid()
    {
        GISettings settings;
        settings.mGridSize = osg::Vec3i(2, 2, 2);
        settings.mCellSize = 100.f;
        settings.mProbesPerFrame = 1; // mobile affords far fewer probe refreshes per frame
        settings.mBounceAlbedo = 1.f; // keep the arithmetic easy to reason about in these tests
        settings.mMaxIrradiance = 100.f;
        return settings;
    }

    const osg::Vec3f down(0, 0, -1);
    const osg::Vec3f sideways(0, 1, 0);
    const osg::Vec4f white(1, 1, 1, 1);

    TEST(GlobalIlluminationGridTest, mobile_budget_still_covers_every_probe_eventually)
    {
        GlobalIlluminationGrid grid(mobileGrid());
        ASSERT_EQ(grid.probeCount(), 8u);

        std::unordered_set<std::size_t> seen;
        for (int frame = 0; frame < 8; ++frame)
        {
            const auto selected = grid.selectProbesToUpdate();
            EXPECT_LE(selected.size(), 1u) << "a probe budget of one must never refresh more than one probe";
            seen.insert(selected.begin(), selected.end());
        }
        EXPECT_EQ(seen.size(), 8u) << "every probe should still be revisited, just over more frames than desktop";
    }

    TEST(GlobalIlluminationGridTest, never_updates_more_than_the_mobile_budget_regardless_of_grid_size)
    {
        GISettings settings = mobileGrid();
        settings.mGridSize = osg::Vec3i(12, 12, 12); // still far smaller than the desktop stress grid
        settings.mProbesPerFrame = 8;
        GlobalIlluminationGrid grid(settings);
        ASSERT_EQ(grid.probeCount(), 1728u);

        for (int frame = 0; frame < 5; ++frame)
            EXPECT_EQ(grid.selectProbesToUpdate().size(), 8u)
                << "the mobile per-frame cost must stay fixed, not grow with the grid";
    }

    TEST(GlobalIlluminationGridTest, recentres_only_after_drifting_past_half_a_cell)
    {
        GlobalIlluminationGrid grid(mobileGrid());
        const osg::Vec3f firstProbe = grid.probePosition(0);

        grid.recenter(osg::Vec3f(10, 0, 0));
        EXPECT_EQ(grid.probePosition(0), firstProbe);

        grid.recenter(osg::Vec3f(200, 0, 0));
        EXPECT_NE(grid.probePosition(0), firstProbe);
    }

    TEST(GlobalIlluminationGridTest, sun_only_lights_probes_facing_the_sky)
    {
        GlobalIlluminationGrid grid(mobileGrid());
        grid.updateProbe(0, down, white, {});
        EXPECT_FLOAT_EQ(grid.probeIrradiance(0).x(), 1.f);

        grid.updateProbe(0, sideways, white, {});
        EXPECT_FLOAT_EQ(grid.probeIrradiance(0).x(), 0.f);
    }

    TEST(GlobalIlluminationGridTest, interpolates_correctly_across_a_flat_single_layer_grid)
    {
        // Mobile is especially likely to use a flat, low-resolution grid to stay within its tighter
        // probe budget, so the degenerate-axis path matters at least as much here as on desktop.
        GISettings settings = mobileGrid();
        settings.mGridSize = osg::Vec3i(2, 1, 2);
        GlobalIlluminationGrid grid(settings);
        ASSERT_EQ(grid.probeCount(), 4u);

        grid.updateProbe(0, down, white, {});

        const osg::Vec3f litProbe = grid.probePosition(0);
        const osg::Vec3f unlitProbe = grid.probePosition(1);
        const osg::Vec3f midpoint = (litProbe + unlitProbe) * 0.5f;

        EXPECT_NEAR(grid.sample(litProbe).x(), 1.f, 1e-4f);
        EXPECT_NEAR(grid.sample(unlitProbe).x(), 0.f, 1e-4f);
        EXPECT_NEAR(grid.sample(midpoint).x(), 0.5f, 1e-4f);
    }

    TEST(GlobalIlluminationGridTest, samples_a_fully_degenerate_single_probe_grid_without_crashing)
    {
        GISettings settings = mobileGrid();
        settings.mGridSize = osg::Vec3i(1, 1, 1);
        GlobalIlluminationGrid grid(settings);
        ASSERT_EQ(grid.probeCount(), 1u);

        grid.updateProbe(0, down, white, {});
        EXPECT_NEAR(grid.sample(osg::Vec3f(5000, -3000, 2000)).x(), 1.f, 1e-4f);
    }

    TEST(GlobalIlluminationGridTest, irradiance_is_clamped_even_with_many_overlapping_bright_lights)
    {
        GISettings settings = mobileGrid();
        settings.mMaxIrradiance = 2.f;
        GlobalIlluminationGrid grid(settings);

        std::vector<GILightSample> lights;
        for (int i = 0; i < 50; ++i)
        {
            GILightSample light;
            light.mPosition = grid.probePosition(0);
            light.mDiffuse = osg::Vec4f(5, 5, 5, 1);
            light.mRadius = 1000.f;
            light.mConstantAttenuation = 1.f;
            lights.push_back(light);
        }

        grid.updateProbe(0, sideways, osg::Vec4f(), lights);
        const osg::Vec3f irradiance = grid.probeIrradiance(0);
        EXPECT_LE(irradiance.x(), 2.f);
        EXPECT_LE(irradiance.y(), 2.f);
        EXPECT_LE(irradiance.z(), 2.f);
    }
}
