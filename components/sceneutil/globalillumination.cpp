#include "globalillumination.hpp"

#include <algorithm>
#include <cmath>

namespace SceneUtil
{
    GlobalIlluminationGrid::GlobalIlluminationGrid(const GISettings& settings)
        : mSettings(settings)
    {
        rebuild(osg::Vec3f());
    }

    void GlobalIlluminationGrid::rebuild(const osg::Vec3f& origin)
    {
        mOrigin = origin;
        mCursor = 0;

        const osg::Vec3i& size = mSettings.mGridSize;
        mProbes.clear();
        mProbes.reserve(static_cast<std::size_t>(size.x()) * size.y() * size.z());

        const osg::Vec3f half((size.x() - 1) * 0.5f * mSettings.mCellSize,
            (size.y() - 1) * 0.5f * mSettings.mCellSize, (size.z() - 1) * 0.5f * mSettings.mCellSize);

        for (int z = 0; z < size.z(); ++z)
            for (int y = 0; y < size.y(); ++y)
                for (int x = 0; x < size.x(); ++x)
                {
                    Probe probe;
                    probe.mPosition = origin
                        + osg::Vec3f(x * mSettings.mCellSize, y * mSettings.mCellSize, z * mSettings.mCellSize)
                        - half;
                    mProbes.push_back(probe);
                }
    }

    void GlobalIlluminationGrid::recenter(const osg::Vec3f& origin)
    {
        const float halfCell = mSettings.mCellSize * 0.5f;
        if ((origin - mOrigin).length2() > halfCell * halfCell)
            rebuild(origin);
    }

    std::vector<std::size_t> GlobalIlluminationGrid::selectProbesToUpdate()
    {
        std::vector<std::size_t> selected;
        if (mProbes.empty())
            return selected;

        const std::size_t budget = std::min<std::size_t>(mSettings.mProbesPerFrame, mProbes.size());
        selected.reserve(budget);
        for (std::size_t i = 0; i < budget; ++i)
        {
            selected.push_back(mCursor);
            mCursor = (mCursor + 1) % mProbes.size();
        }
        return selected;
    }

    void GlobalIlluminationGrid::updateProbe(std::size_t index, const osg::Vec3f& sunDirection,
        const osg::Vec4f& sunColor, const std::vector<GILightSample>& nearbyLights)
    {
        Probe& probe = mProbes.at(index);

        // The sun's contribution assumes an upward-facing hemisphere, the common case for the ground
        // and roofs that make up most bounce surfaces, keeping the estimate to a single dot product.
        const float skyFacing = std::clamp(-sunDirection.z(), 0.f, 1.f);
        osg::Vec3f irradiance(sunColor.x() * skyFacing, sunColor.y() * skyFacing, sunColor.z() * skyFacing);

        for (const GILightSample& light : nearbyLights)
        {
            const osg::Vec3f offset = light.mPosition - probe.mPosition;
            const float distance2 = offset.length2();
            if (light.mRadius > 0.f && distance2 > light.mRadius * light.mRadius)
                continue;

            const float distance = std::sqrt(distance2);
            const float attenuation = 1.f
                / std::max(0.0001f,
                    light.mConstantAttenuation + light.mLinearAttenuation * distance
                        + light.mQuadraticAttenuation * distance2);

            irradiance += osg::Vec3f(light.mDiffuse.x(), light.mDiffuse.y(), light.mDiffuse.z()) * attenuation;
        }

        irradiance *= mSettings.mBounceAlbedo;
        probe.mIrradiance = osg::Vec3f(std::min(irradiance.x(), mSettings.mMaxIrradiance),
            std::min(irradiance.y(), mSettings.mMaxIrradiance), std::min(irradiance.z(), mSettings.mMaxIrradiance));
    }

    std::size_t GlobalIlluminationGrid::index(int x, int y, int z) const
    {
        const osg::Vec3i& size = mSettings.mGridSize;
        return static_cast<std::size_t>((z * size.y() + y) * size.x() + x);
    }

    osg::Vec3f GlobalIlluminationGrid::sample(const osg::Vec3f& worldPos) const
    {
        if (mProbes.empty())
            return osg::Vec3f();

        const osg::Vec3f& base = mProbes.front().mPosition;
        const osg::Vec3f local = (worldPos - base) / mSettings.mCellSize;

        // Each axis degenerates independently: an axis with only one layer of probes (a flat outdoor
        // area, or a 1x1x1 grid entirely) has nothing to interpolate against, so its step collapses to
        // zero (reusing the same probe instead of indexing past the end) and its weight to zero. This
        // keeps the same eight-corner blend correct for any mix of thin and thick axes without having
        // to bail out of interpolating the non-degenerate ones.
        auto axis = [](float v, int count, int& index0, int& step, float& weight) {
            if (count < 2)
            {
                index0 = 0;
                step = 0;
                weight = 0.f;
                return;
            }
            index0 = std::clamp(static_cast<int>(std::floor(v)), 0, count - 2);
            step = 1;
            weight = std::clamp(v - index0, 0.f, 1.f);
        };

        int x0, y0, z0, xStep, yStep, zStep;
        float tx, ty, tz;
        axis(local.x(), mSettings.mGridSize.x(), x0, xStep, tx);
        axis(local.y(), mSettings.mGridSize.y(), y0, yStep, ty);
        axis(local.z(), mSettings.mGridSize.z(), z0, zStep, tz);

        auto at = [&](int dx, int dy, int dz) {
            return mProbes[index(x0 + dx * xStep, y0 + dy * yStep, z0 + dz * zStep)].mIrradiance;
        };

        const osg::Vec3f c00 = at(0, 0, 0) * (1 - tx) + at(1, 0, 0) * tx;
        const osg::Vec3f c10 = at(0, 1, 0) * (1 - tx) + at(1, 1, 0) * tx;
        const osg::Vec3f c01 = at(0, 0, 1) * (1 - tx) + at(1, 0, 1) * tx;
        const osg::Vec3f c11 = at(0, 1, 1) * (1 - tx) + at(1, 1, 1) * tx;
        const osg::Vec3f c0 = c00 * (1 - ty) + c10 * ty;
        const osg::Vec3f c1 = c01 * (1 - ty) + c11 * ty;
        return c0 * (1 - tz) + c1 * tz;
    }
}
