#ifndef OPENMW_COMPONENTS_SCENEUTIL_GLOBALILLUMINATION_H
#define OPENMW_COMPONENTS_SCENEUTIL_GLOBALILLUMINATION_H

#include <cstddef>
#include <vector>

#include <osg/Vec3f>
#include <osg/Vec3i>
#include <osg/Vec4f>

namespace SceneUtil
{
    /// @brief A single bounce-light sample used to seed nearby probes.
    /// @par Point lights only; the sun/ambient term is supplied separately since it affects every
    /// probe equally and does not need per-light attenuation.
    struct GILightSample
    {
        osg::Vec3f mPosition;
        osg::Vec4f mDiffuse;
        float mConstantAttenuation = 1.f;
        float mLinearAttenuation = 0.f;
        float mQuadraticAttenuation = 0.f;
        float mRadius = 0.f;
    };

    struct GISettings
    {
        // Probes refreshed per frame. This bounds the cost of the whole feature regardless of grid
        // size, the same trick the existing shadow map update interval uses to spread work out.
        unsigned int mProbesPerFrame = 24;
        osg::Vec3i mGridSize{ 6, 3, 6 };
        float mCellSize = 512.f;
        // Diffuse surfaces return less light than they receive; this keeps a single bounce from
        // brightening a scene instead of only softly filling in its shadows.
        float mBounceAlbedo = 0.35f;
        float mMaxIrradiance = 4.f;
    };

    /// @brief Lightweight, CPU-estimated ambient bounce grid.
    /// @par This approximates a single indirect bounce by blending the sun and nearby point lights
    /// into a sparse irradiance lattice. It is not a voxel-traced or path-traced solution, and makes
    /// no attempt to account for occlusion between a probe and a light; it exists to cheaply fill in
    /// ambient shadow areas, not to replace real global illumination.
    /// @note Probe refreshes are capped per frame and round-robin across the grid, so enabling this
    /// never costs more than mProbesPerFrame light-blends per frame no matter how large the grid is.
    class GlobalIlluminationGrid
    {
    public:
        explicit GlobalIlluminationGrid(const GISettings& settings = GISettings{});

        /// (Re)builds the lattice around origin. Rebuilding is cheap but still avoided unless the
        /// camera has drifted more than half a cell from the grid's last origin.
        void recenter(const osg::Vec3f& origin);

        /// Selects up to mProbesPerFrame probe indices to refresh this frame, advancing the
        /// round-robin cursor so every probe is eventually revisited.
        std::vector<std::size_t> selectProbesToUpdate();

        /// Blends the sun and the supplied nearby lights into the probe's stored irradiance.
        void updateProbe(std::size_t index, const osg::Vec3f& sunDirection, const osg::Vec4f& sunColor,
            const std::vector<GILightSample>& nearbyLights);

        /// Trilinearly samples the probe lattice at an arbitrary world position.
        osg::Vec3f sample(const osg::Vec3f& worldPos) const;

        std::size_t probeCount() const { return mProbes.size(); }
        const osg::Vec3f& probePosition(std::size_t index) const { return mProbes[index].mPosition; }
        const osg::Vec3f& probeIrradiance(std::size_t index) const { return mProbes[index].mIrradiance; }
        const osg::Vec3f& getOrigin() const { return mOrigin; }

    private:
        struct Probe
        {
            osg::Vec3f mPosition;
            osg::Vec3f mIrradiance;
        };

        std::size_t index(int x, int y, int z) const;
        void rebuild(const osg::Vec3f& origin);

        GISettings mSettings;
        std::vector<Probe> mProbes;
        osg::Vec3f mOrigin;
        std::size_t mCursor = 0;
    };
}

#endif
