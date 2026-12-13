#ifndef OPENMW_COMPONENTS_SCENEUTIL_CLUSTEREDLIGHTSHADOWS_H
#define OPENMW_COMPONENTS_SCENEUTIL_CLUSTEREDLIGHTSHADOWS_H

#include <unordered_map>
#include <vector>

namespace SceneUtil
{
    /// @brief A single frame's worth of information about one clustered point light, used to rank it
    /// for a shadow-casting slot.
    struct ShadowCasterCandidate
    {
        int mLightId = -1;
        float mDistance = 0.f;
        float mRadius = 0.f;
        float mBrightness = 1.f;
    };

    struct ShadowCasterSettings
    {
        // Hard cap on simultaneous point-light shadow maps. This is the knob that keeps clustered
        // light shadows from scaling with light count the way clustered lighting itself does.
        unsigned int mMaxShadowCasters = 4;
        // A light keeps its slot for at least this many frames once granted, so shadows do not pop
        // on and off every frame when two lights have similar importance.
        unsigned int mMinHoldFrames = 15;
        // An incumbent is only evicted once a challenger's importance exceeds it by this margin,
        // adding hysteresis on top of mMinHoldFrames.
        float mSwapMargin = 1.15f;
    };

    /// @brief Chooses which of the scene's clustered point lights cast shadows this frame.
    /// @par Rendering a shadow map per point light does not scale the way clustered lighting itself
    /// does, so this picks a fixed-size, importance-ranked subset each frame and holds onto that
    /// choice for a few frames to avoid flicker, instead of re-ranking and swapping every frame.
    class ClusteredLightShadowBudget
    {
    public:
        explicit ClusteredLightShadowBudget(const ShadowCasterSettings& settings = ShadowCasterSettings{});

        /// Ranks the candidates, ages held slots by one frame, frees slots for lights that are no
        /// longer candidates, and swaps in stronger challengers once the hold time and margin allow.
        void update(const std::vector<ShadowCasterCandidate>& candidates);

        bool isShadowCaster(int lightId) const;
        const std::vector<int>& getActiveCasters() const { return mActive; }

    private:
        static float importance(const ShadowCasterCandidate& candidate);

        ShadowCasterSettings mSettings;
        std::vector<int> mActive;
        std::unordered_map<int, unsigned int> mHeldFrames;
    };
}

#endif
