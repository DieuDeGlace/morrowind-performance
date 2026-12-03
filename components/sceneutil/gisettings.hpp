#ifndef OPENMW_COMPONENTS_SCENEUTIL_GISETTINGS_H
#define OPENMW_COMPONENTS_SCENEUTIL_GISETTINGS_H

#include <osg/Vec3i>

namespace SceneUtil
{
    /// @brief Settings for the ambient bounce grid, see GlobalIlluminationGrid.
    /// @par Kept in its own header so that both LightManager and GlobalIlluminationGrid can refer to
    /// it without including each other.
    struct GISettings
    {
        // Probes refreshed per frame. This bounds the cost of the whole feature regardless of grid
        // size, the same trick the existing shadow map update interval uses to spread work out.
        unsigned int mProbesPerFrame = 8;
        osg::Vec3i mGridSize{ 4, 2, 4 };
        float mCellSize = 512.f;
        // Diffuse surfaces return less light than they receive; this keeps a single bounce from
        // brightening a scene instead of only softly filling in its shadows.
        float mBounceAlbedo = 0.35f;
        float mMaxIrradiance = 4.f;
    };
}

#endif
