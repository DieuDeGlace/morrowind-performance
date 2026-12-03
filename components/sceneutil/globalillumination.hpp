#ifndef OPENMW_COMPONENTS_SCENEUTIL_GLOBALILLUMINATION_H
#define OPENMW_COMPONENTS_SCENEUTIL_GLOBALILLUMINATION_H

#include <array>
#include <cstddef>
#include <vector>

#include <components/sceneutil/gisettings.hpp>
#include <components/sceneutil/lightmanager.hpp>
#include <osg/Vec3f>
#include <osg/Vec3i>
#include <osg/Vec4f>

namespace osg
{
    class StateSet;
    class Uniform;
}

namespace SceneUtil
{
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

        /// Blends the sun and the supplied lights into the probe's stored irradiance. Lights are read
        /// straight from the LightManager's list for this frame; no copies are made.
        void updateProbe(std::size_t index, const osg::Vec3f& sunDirection, const osg::Vec4f& sunColor,
            const std::vector<LightManager::LightSourceTransform>& lights, float radiusMultiplier);

        /// Trilinearly samples the probe lattice at an arbitrary world position.
        osg::Vec3f sample(const osg::Vec3f& worldPos) const;

        /// Writes the lattice into a float array laid out as the shader expects: one probe is three
        /// consecutive floats, ordered the same way as the grid indices.
        void writeToArray(std::vector<float>& out) const;

        /// Resets every probe's stored light to zero, so a cell change cannot carry light across.
        void clearIrradiance();

        std::size_t probeCount() const { return mProbes.size(); }
        const osg::Vec3f& probePosition(std::size_t index) const { return mProbes[index].mPosition; }
        const osg::Vec3f& probeIrradiance(std::size_t index) const { return mProbes[index].mIrradiance; }
        const osg::Vec3f& getOrigin() const { return mOrigin; }
        const GISettings& getSettings() const { return mSettings; }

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

    /// @brief Owns the scene's GlobalIlluminationGrid and its shader uniforms.
    /// @par The grid is refreshed from the LightManager's cull callback, on the cull thread, where the
    /// frame's light list is complete and the uniforms are safe to write ahead of the draw thread.
    /// Uniforms are double buffered per traversal parity for the same reason the light manager's own
    /// state is: one buffer may still be in use by the previous frame's draw traversal.
    class GlobalIlluminationManager
    {
    public:
        explicit GlobalIlluminationManager(const GISettings& settings = GISettings{});

        /// Adds the uniforms to a state set. Call once, for each buffer, before the first frame.
        void setUpStateSet(osg::StateSet& stateset, size_t frame) const;

        /// Refreshes this frame's probe budget and uploads the lattice. The caller supplies the
        /// eye position to centre the grid on and the sun's direction and colour as the shaders see
        /// them. Pass the cull visitor's traversal number as the frame.
        void update(size_t frame, const osg::Vec3f& eyePos, const osg::Vec3f& sunDirection, const osg::Vec4f& sunColor,
            const LightManager& lightManager);

        /// Supplies the camera-to-world transform the shaders use to locate a surface in the lattice.
        void setInverseViewMatrix(size_t frame, const osg::Matrixf& inverseView);

        /// Discards every probe's stored light, so a cell change cannot carry light across.
        void clear();

        const GISettings& getSettings() const { return mSettings; }

    private:
        void upload(size_t frame);

        GISettings mSettings;
        GlobalIlluminationGrid mGrid;
        std::vector<float> mProbeData;
        std::array<osg::ref_ptr<osg::Uniform>, 2> mProbesUniform;
        std::array<osg::ref_ptr<osg::Uniform>, 2> mOriginUniform;
        std::array<osg::ref_ptr<osg::Uniform>, 2> mGridSizeUniform;
        std::array<osg::ref_ptr<osg::Uniform>, 2> mCellSizeVecUniform;
        std::array<osg::ref_ptr<osg::Uniform>, 2> mInverseViewUniform;
        std::array<size_t, 2> mLastFrame = { 0, 0 };
        bool mNeedsFullRefresh = true;
    };
}

#endif
