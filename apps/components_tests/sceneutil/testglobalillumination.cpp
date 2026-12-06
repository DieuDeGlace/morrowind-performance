#include <components/sceneutil/globalillumination.hpp>

#include <array>
#include <cmath>
#include <gtest/gtest.h>
#include <unordered_set>

namespace
{
    using namespace SceneUtil;

    GISettings smallGrid()
    {
        GISettings settings;
        settings.mGridSize = osg::Vec3i(2, 2, 2);
        settings.mCellSize = 100.f;
        settings.mProbesPerFrame = 3;
        settings.mBounceAlbedo = 1.f; // keep the arithmetic easy to reason about in these tests
        settings.mMaxIrradiance = 100.f;
        return settings;
    }

    const osg::Vec4f white(1, 1, 1, 1);

    // A point light as the LightManager hands them to the grid: a LightSource with its world matrix.
    // Position is baked into the matrix, colour and attenuation into the light itself.
    LightManager::LightSourceTransform pointLight(const osg::Vec3f& position, const osg::Vec4f& diffuse, float radius,
        float constantAttenuation = 1.f, float linearAttenuation = 0.f)
    {
        osg::ref_ptr<LightSource> source = new LightSource;
        source->setRadius(radius);
        source->getLight(0)->setDiffuse(diffuse);
        source->getLight(0)->setConstantAttenuation(constantAttenuation);
        source->getLight(0)->setLinearAttenuation(linearAttenuation);

        LightManager::LightSourceTransform transform;
        transform.mLightSource = source;
        transform.mWorldMatrix = osg::Matrixf::translate(position);
        return transform;
    }

    // The grid reads the light list through pointers held by the caller, so keep the list alive.
    using LightList = std::vector<LightManager::LightSourceTransform>;

    TEST(GlobalIlluminationGridTest, recentres_only_after_drifting_past_half_a_cell)
    {
        GlobalIlluminationGrid grid(smallGrid());
        const osg::Vec3f firstProbe = grid.probePosition(0);

        grid.recenter(osg::Vec3f(10, 0, 0)); // well under half of the 100-unit cell
        EXPECT_EQ(grid.probePosition(0), firstProbe);

        grid.recenter(osg::Vec3f(200, 0, 0)); // comfortably past half a cell
        EXPECT_NE(grid.probePosition(0), firstProbe);
    }

    TEST(GlobalIlluminationGridTest, round_robins_through_every_probe_within_its_frame_budget)
    {
        GlobalIlluminationGrid grid(smallGrid());
        ASSERT_EQ(grid.probeCount(), 8u);

        std::unordered_set<std::size_t> seen;
        for (int frame = 0; frame < 3; ++frame)
        {
            const auto selected = grid.selectProbesToUpdate();
            EXPECT_LE(selected.size(), 3u);
            seen.insert(selected.begin(), selected.end());
        }
        EXPECT_EQ(seen.size(), 8u) << "every probe should have been revisited within three budgeted frames";
    }

    TEST(GlobalIlluminationGridTest, never_updates_more_than_the_configured_budget_regardless_of_grid_size)
    {
        GISettings settings = smallGrid();
        settings.mGridSize = osg::Vec3i(20, 20, 20); // 8000 probes
        settings.mProbesPerFrame = 32;
        GlobalIlluminationGrid grid(settings);
        ASSERT_EQ(grid.probeCount(), 8000u);

        for (int frame = 0; frame < 5; ++frame)
            EXPECT_EQ(grid.selectProbesToUpdate().size(), 32u)
                << "the per-frame cost must stay fixed, not grow with the grid";
    }

    TEST(GlobalIlluminationGridTest, sun_bounce_follows_brightness_and_not_the_suns_height)
    {
        // A low evening sun still lights the whole ground, and that is when bounced light is most
        // visible, so the bounce must not fade out with the sun's height. Only its brightness counts.
        GlobalIlluminationGrid grid(smallGrid());
        grid.updateProbe(0, osg::Vec4f(0.5f, 0.4f, 0.3f, 1.f), {}, 1.f);
        EXPECT_FLOAT_EQ(grid.probeIrradiance(0).x(), 0.5f);
        EXPECT_FLOAT_EQ(grid.probeIrradiance(0).y(), 0.4f);
        EXPECT_FLOAT_EQ(grid.probeIrradiance(0).z(), 0.3f);

        grid.updateProbe(0, osg::Vec4f(), {}, 1.f); // night: no sun, no bounce
        EXPECT_EQ(grid.probeIrradiance(0), osg::Vec3f());
    }

    TEST(GlobalIlluminationGridTest, a_point_light_reaches_to_its_radius_and_no_further)
    {
        GISettings settings = smallGrid();
        settings.mBounceAlbedo = 1.f;
        GlobalIlluminationGrid grid(settings);
        const osg::Vec3f probePos = grid.probePosition(0);

        // Right beside the probe the light contributes its full colour.
        LightList touching{ pointLight(probePos + osg::Vec3f(1, 0, 0), white, 100.f) };
        grid.updateProbe(0, osg::Vec4f(), touching, 1.f);
        EXPECT_NEAR(grid.probeIrradiance(0).x(), 1.f, 0.02f);

        // At a quarter of its radius the contribution has fallen to roughly nine sixteenths, and at
        // three quarters to roughly one sixteenth: a smooth fade towards the edge of the radius.
        LightList quarter{ pointLight(probePos + osg::Vec3f(25, 0, 0), white, 100.f) };
        grid.updateProbe(0, osg::Vec4f(), quarter, 1.f);
        EXPECT_NEAR(grid.probeIrradiance(0).x(), 0.75f * 0.75f, 1e-4f);

        LightList threeQuarters{ pointLight(probePos + osg::Vec3f(75, 0, 0), white, 100.f) };
        grid.updateProbe(0, osg::Vec4f(), threeQuarters, 1.f);
        EXPECT_NEAR(grid.probeIrradiance(0).x(), 0.25f * 0.25f, 1e-4f);

        // Just beyond the radius it contributes nothing at all.
        LightList outside{ pointLight(probePos + osg::Vec3f(101, 0, 0), white, 100.f) };
        grid.updateProbe(0, osg::Vec4f(), outside, 1.f);
        EXPECT_EQ(grid.probeIrradiance(0), osg::Vec3f());
    }

    TEST(GlobalIlluminationGridTest, nearby_point_lights_contribute_more_than_distant_ones)
    {
        GlobalIlluminationGrid grid(smallGrid());
        const osg::Vec3f probePos = grid.probePosition(0);

        // Both lights share the same radius, so only distance tells them apart.
        LightList nearLights{ pointLight(probePos + osg::Vec3f(20, 0, 0), white, 1000.f) };
        LightList farLights{ pointLight(probePos + osg::Vec3f(800, 0, 0), white, 1000.f) };

        grid.updateProbe(0, osg::Vec4f(), nearLights, 1.f);
        const float nearContribution = grid.probeIrradiance(0).x();

        grid.updateProbe(0, osg::Vec4f(), farLights, 1.f);
        const float farContribution = grid.probeIrradiance(0).x();

        EXPECT_GT(nearContribution, farContribution);
    }

    TEST(GlobalIlluminationGridTest, lights_outside_their_radius_do_not_contribute)
    {
        GlobalIlluminationGrid grid(smallGrid());

        // The light is 500 units away with a 50 unit radius, so the probe is well outside it.
        LightList lights{ pointLight(grid.probePosition(0) + osg::Vec3f(500, 0, 0), white, 50.f) };

        grid.updateProbe(0, osg::Vec4f(), lights, 1.f);
        EXPECT_EQ(grid.probeIrradiance(0), osg::Vec3f());
    }

    TEST(GlobalIlluminationGridTest, the_radius_multiplier_extends_how_far_a_light_reaches)
    {
        GlobalIlluminationGrid grid(smallGrid());
        // 300 units away with a 200 unit radius: out of range at the default multiplier, in range at 2x.
        LightList lights{ pointLight(grid.probePosition(0) + osg::Vec3f(300, 0, 0), white, 200.f) };

        grid.updateProbe(0, osg::Vec4f(), lights, 1.f);
        EXPECT_EQ(grid.probeIrradiance(0), osg::Vec3f());

        grid.updateProbe(0, osg::Vec4f(), lights, 2.f);
        EXPECT_GT(grid.probeIrradiance(0).x(), 0.f);
    }

    TEST(GlobalIlluminationGridTest, irradiance_is_clamped_even_with_many_overlapping_bright_lights)
    {
        GISettings settings = smallGrid();
        settings.mMaxIrradiance = 2.f;
        GlobalIlluminationGrid grid(settings);

        LightList lights;
        for (int i = 0; i < 50; ++i)
            lights.push_back(pointLight(grid.probePosition(0), osg::Vec4f(5, 5, 5, 1), 1000.f));

        grid.updateProbe(0, osg::Vec4f(), lights, 1.f);
        const osg::Vec3f irradiance = grid.probeIrradiance(0);
        EXPECT_LE(irradiance.x(), 2.f);
        EXPECT_LE(irradiance.y(), 2.f);
        EXPECT_LE(irradiance.z(), 2.f);
    }

    TEST(GlobalIlluminationGridTest, sun_and_point_lights_combine_additively)
    {
        GlobalIlluminationGrid grid(smallGrid());
        LightList lights{ pointLight(grid.probePosition(0), osg::Vec4f(0.2f, 0.2f, 0.2f, 1.f), 1000.f) };

        grid.updateProbe(0, osg::Vec4f(), lights, 1.f); // point light only
        const float pointOnly = grid.probeIrradiance(0).x();

        grid.updateProbe(0, osg::Vec4f(0.3f, 0.3f, 0.3f, 1.f), {}, 1.f); // sun only
        const float sunOnly = grid.probeIrradiance(0).x();

        grid.updateProbe(0, osg::Vec4f(0.3f, 0.3f, 0.3f, 1.f), lights, 1.f); // both
        const float combined = grid.probeIrradiance(0).x();

        EXPECT_NEAR(combined, pointOnly + sunOnly, 1e-4f);
    }

    TEST(GlobalIlluminationGridTest, interpolates_correctly_across_a_flat_single_layer_grid)
    {
        GISettings settings = smallGrid();
        settings.mGridSize = osg::Vec3i(2, 1, 2); // a flat outdoor slab: one probe layer in height
        GlobalIlluminationGrid grid(settings);
        ASSERT_EQ(grid.probeCount(), 4u);

        // Light only probe 0 (x=0,z=0); its x-neighbour (probe 1, x=1,z=0) stays unlit.
        grid.updateProbe(0, white, {}, 1.f);

        const osg::Vec3f litProbe = grid.probePosition(0);
        const osg::Vec3f unlitProbe = grid.probePosition(1);
        const osg::Vec3f midpoint = (litProbe + unlitProbe) * 0.5f;

        EXPECT_NEAR(grid.sample(litProbe).x(), 1.f, 1e-4f);
        EXPECT_NEAR(grid.sample(unlitProbe).x(), 0.f, 1e-4f);
        EXPECT_NEAR(grid.sample(midpoint).x(), 0.5f, 1e-4f)
            << "the degenerate height axis must not block interpolation along x/z";

        // The degenerate height axis has only one probe layer, so moving far along it (instead of
        // along x/z) must keep resolving to the same layer rather than reading out of bounds.
        const osg::Vec3f farAboveTheSingleLayer = grid.sample(litProbe + osg::Vec3f(0, 5000, 0));
        EXPECT_EQ(farAboveTheSingleLayer, grid.sample(litProbe));
    }

    TEST(GlobalIlluminationGridTest, samples_a_fully_degenerate_single_probe_grid_without_crashing)
    {
        GISettings settings = smallGrid();
        settings.mGridSize = osg::Vec3i(1, 1, 1);
        GlobalIlluminationGrid grid(settings);
        ASSERT_EQ(grid.probeCount(), 1u);

        grid.updateProbe(0, white, {}, 1.f);
        EXPECT_NEAR(grid.sample(grid.probePosition(0)).x(), 1.f, 1e-4f);
        // Any position should resolve to the single probe rather than crash.
        EXPECT_NEAR(grid.sample(osg::Vec3f(5000, -3000, 2000)).x(), 1.f, 1e-4f);
    }

    TEST(GlobalIlluminationGridTest, sampling_between_two_probes_blends_their_irradiance)
    {
        GlobalIlluminationGrid grid(smallGrid());

        // Light only the x=0 plane of probes (indices 0,2,4,6 in a 2x2x2 grid) so the x=100 plane
        // stays at zero, giving a known gradient to sample across.
        for (std::size_t index : { 0u, 2u, 4u, 6u })
            grid.updateProbe(index, white, {}, 1.f);

        const osg::Vec3f litProbe = grid.probePosition(0);
        const osg::Vec3f unlitProbe = grid.probePosition(1);
        const osg::Vec3f midpoint = (litProbe + unlitProbe) * 0.5f;

        EXPECT_NEAR(grid.sample(litProbe).x(), 1.f, 1e-4f);
        EXPECT_NEAR(grid.sample(unlitProbe).x(), 0.f, 1e-4f);
        EXPECT_NEAR(grid.sample(midpoint).x(), 0.5f, 1e-4f);
    }

    TEST(GlobalIlluminationGridTest, written_array_matches_the_probe_irradiance_in_grid_order)
    {
        GlobalIlluminationGrid grid(smallGrid());
        for (std::size_t index = 0; index < grid.probeCount(); ++index)
            grid.updateProbe(index, osg::Vec4f(float(index), float(index), float(index), 1.f), {}, 1.f);

        std::vector<float> array;
        grid.writeToArray(array);
        ASSERT_EQ(array.size(), grid.probeCount() * 3);
        for (std::size_t index = 0; index < grid.probeCount(); ++index)
        {
            // The shader reads one probe as three consecutive floats; a mismatch here would scramble
            // the bounce light, so check the exact layout the shader relies on.
            EXPECT_FLOAT_EQ(array[index * 3 + 0], grid.probeIrradiance(index).x());
            EXPECT_FLOAT_EQ(array[index * 3 + 1], grid.probeIrradiance(index).y());
            EXPECT_FLOAT_EQ(array[index * 3 + 2], grid.probeIrradiance(index).z());
        }
    }

    TEST(GlobalIlluminationGridTest, clearing_drops_every_probes_stored_light)
    {
        GlobalIlluminationGrid grid(smallGrid());
        for (std::size_t index = 0; index < grid.probeCount(); ++index)
            grid.updateProbe(index, white, {}, 1.f);
        ASSERT_GT(grid.sample(grid.probePosition(3)).x(), 0.f);

        grid.clearIrradiance();
        EXPECT_EQ(grid.sample(grid.probePosition(3)), osg::Vec3f());
    }

    // The manager owns the grid and the uniforms the shaders read. A probe count other than the
    // shader's compiled array size would read past the uniform, so check the two agree.
    TEST(GlobalIlluminationManagerTest, probe_uniform_is_sized_for_three_floats_per_probe)
    {
        GISettings settings;
        settings.mGridSize = osg::Vec3i(4, 2, 4); // the default lattice
        GlobalIlluminationManager manager(settings);
        osg::ref_ptr<osg::StateSet> stateset = new osg::StateSet;
        manager.setUpStateSet(*stateset, 0);

        const osg::Uniform* probes = stateset->getUniform("giProbes");
        ASSERT_NE(probes, nullptr);
        EXPECT_EQ(probes->getNumElements(), 4u * 2u * 4u * 3u);
        EXPECT_EQ(probes->getType(), osg::Uniform::FLOAT);

        // Every uniform the shader declares must be supplied, or the lookup would read garbage.
        for (const char* name : { "giOrigin", "giGridSize", "giCellSize", "giViewToWorld" })
            EXPECT_NE(stateset->getUniform(name), nullptr) << name;
    }
}
