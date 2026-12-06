#include "globalillumination.hpp"

#include <algorithm>
#include <cmath>

#include "lightmanager.hpp"

namespace SceneUtil
{
    namespace
    {
        osg::Uniform* makeUniform(const char* name, const osg::Vec3f& value)
        {
            return new osg::Uniform(name, value);
        }
    }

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

        const osg::Vec3f half((size.x() - 1) * 0.5f * mSettings.mCellSize, (size.y() - 1) * 0.5f * mSettings.mCellSize,
            (size.z() - 1) * 0.5f * mSettings.mCellSize);

        for (int z = 0; z < size.z(); ++z)
            for (int y = 0; y < size.y(); ++y)
                for (int x = 0; x < size.x(); ++x)
                {
                    Probe probe;
                    probe.mPosition = origin
                        + osg::Vec3f(x * mSettings.mCellSize, y * mSettings.mCellSize, z * mSettings.mCellSize) - half;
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

    void GlobalIlluminationGrid::updateProbe(std::size_t index, const osg::Vec4f& sunColor,
        const std::vector<LightManager::LightSourceTransform>& lights, float radiusMultiplier)
    {
        Probe& probe = mProbes.at(index);

        // The sun's contribution follows how bright the sun is. The bounce is deliberately not tied to
        // the sun's height: a low evening sun still lights the whole ground, and that is exactly when
        // warm bounced light is most visible, so weighting it by angle would fade the effect out at the
        // times of day it matters most.
        osg::Vec3f irradiance(sunColor.x(), sunColor.y(), sunColor.z());

        for (const LightManager::LightSourceTransform& transform : lights)
        {
            const Light& light = *transform.mLightSource->getLight(0);

            // Weight each light by a smooth falloff to the edge of its radius, the same reach the
            // shaders light things over. Its colour already carries its brightness, so this lets a
            // lantern tint the shadows around it in its own colour. The raw attenuation formula
            // alone falls off far too fast to be seen here.
            const float radius = transform.mLightSource->getRadius() * radiusMultiplier;
            const osg::Vec3f lightPos = transform.mWorldMatrix.getTrans();
            const float distance = (lightPos - probe.mPosition).length();
            if (radius > 0.f && distance > radius)
                continue;

            const float reach = radius > 0.f ? std::clamp(1.f - distance / radius, 0.f, 1.f) : 1.f;
            const float attenuation = reach * reach;

            irradiance
                += osg::Vec3f(light.getDiffuse().x(), light.getDiffuse().y(), light.getDiffuse().z()) * attenuation;
        }

        irradiance *= mSettings.mBounceAlbedo;
        probe.mIrradiance = osg::Vec3f(std::min(irradiance.x(), mSettings.mMaxIrradiance),
            std::min(irradiance.y(), mSettings.mMaxIrradiance), std::min(irradiance.z(), mSettings.mMaxIrradiance));
    }

    void GlobalIlluminationGrid::clearIrradiance()
    {
        for (Probe& probe : mProbes)
            probe.mIrradiance = osg::Vec3f();
    }

    std::size_t GlobalIlluminationGrid::index(int x, int y, int z) const
    {
        const osg::Vec3i& size = mSettings.mGridSize;
        return static_cast<std::size_t>((z * size.y() + y) * size.x() + x);
    }

    void GlobalIlluminationGrid::writeToArray(std::vector<float>& out) const
    {
        out.resize(mProbes.size() * 3);
        for (std::size_t i = 0; i < mProbes.size(); ++i)
        {
            out[i * 3 + 0] = mProbes[i].mIrradiance.x();
            out[i * 3 + 1] = mProbes[i].mIrradiance.y();
            out[i * 3 + 2] = mProbes[i].mIrradiance.z();
        }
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

    GlobalIlluminationManager::GlobalIlluminationManager(const GISettings& settings)
        : mSettings(settings)
        , mGrid(settings)
    {
        const osg::Vec3i& size = mSettings.mGridSize;
        const osg::Vec3f gridSize(
            static_cast<float>(size.x()), static_cast<float>(size.y()), static_cast<float>(size.z()));
        for (size_t i = 0; i < mProbesUniform.size(); ++i)
        {
            // Uploaded as plain floats (this OSG version's setArray only accepts scalar arrays) and
            // read three at a time by the shaders, so the count is three per probe.
            mProbesUniform[i]
                = new osg::Uniform(osg::Uniform::FLOAT, "giProbes", static_cast<int>(mGrid.probeCount() * 3));
            mOriginUniform[i] = makeUniform("giOrigin", osg::Vec3f());
            mGridSizeUniform[i] = makeUniform("giGridSize", gridSize);
            mCellSizeVecUniform[i]
                = makeUniform("giCellSize", osg::Vec3f(mSettings.mCellSize, mSettings.mCellSize, mSettings.mCellSize));
            mInverseViewUniform[i] = new osg::Uniform("giViewToWorld", osg::Matrixf());
        }
    }

    void GlobalIlluminationManager::setUpStateSet(osg::StateSet& stateset, size_t frame) const
    {
        const size_t frameId = frame % 2;
        stateset.addUniform(mProbesUniform[frameId]);
        stateset.addUniform(mOriginUniform[frameId]);
        stateset.addUniform(mGridSizeUniform[frameId]);
        stateset.addUniform(mCellSizeVecUniform[frameId]);
        stateset.addUniform(mInverseViewUniform[frameId]);
    }

    void GlobalIlluminationManager::update(size_t frame, const osg::Vec3f& eyePos, const osg::Vec4f& sunColor,
        const LightManager& lightManager)
    {
        const size_t frameId = frame % 2;
        if (frame == mLastFrame[frameId])
            return;
        mLastFrame[frameId] = frame;

        // The lattice moves with the player. When it does, every probe's stored light belongs to the
        // old layout, so clear the whole grid rather than leaving stale values to blend against. The
        // grid is shared by both frame buffers, so this check is not per buffer.
        const osg::Vec3f originBefore = mGrid.getOrigin();
        mGrid.recenter(eyePos);
        if (mGrid.getOrigin() != originBefore || mNeedsFullRefresh)
        {
            mGrid.clearIrradiance();
            mNeedsFullRefresh = false;
        }

        const auto& lights = lightManager.getLights();
        const float radiusMultiplier = lightManager.getPointLightRadiusMultiplier();
        for (std::size_t index : mGrid.selectProbesToUpdate())
            mGrid.updateProbe(index, sunColor, lights, radiusMultiplier);

        upload(frame);
    }

    void GlobalIlluminationManager::setInverseViewMatrix(size_t frame, const osg::Matrixf& inverseView)
    {
        const size_t frameId = frame % 2;
        mInverseViewUniform[frameId]->set(inverseView);
    }

    void GlobalIlluminationManager::upload(size_t frame)
    {
        const size_t frameId = frame % 2;
        mGrid.writeToArray(mProbeData);
        // The array constructor copies the values, so the scratch buffer can be reused next frame.
        mProbesUniform[frameId]->setArray(new osg::FloatArray(
            static_cast<unsigned int>(mProbeData.size()), static_cast<const float*>(mProbeData.data())));
        mOriginUniform[frameId]->set(mGrid.getOrigin());
    }

    void GlobalIlluminationManager::clear()
    {
        mGrid.clearIrradiance();
        mNeedsFullRefresh = true;
    }
}
