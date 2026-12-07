#include "clusteredlightshadows.hpp"

#include <algorithm>

namespace SceneUtil
{
    namespace
    {
        // Keeps importance finite for a light sitting almost exactly on top of the camera, without
        // meaningfully changing the ranking of anything further away.
        constexpr float sDistanceEpsilon = 1.f;
    }

    float ClusteredLightShadowBudget::importance(const ShadowCasterCandidate& candidate)
    {
        return candidate.mBrightness * candidate.mRadius
            / (candidate.mDistance * candidate.mDistance + sDistanceEpsilon);
    }

    ClusteredLightShadowBudget::ClusteredLightShadowBudget(const ShadowCasterSettings& settings)
        : mSettings(settings)
    {
    }

    void ClusteredLightShadowBudget::update(const std::vector<ShadowCasterCandidate>& candidates)
    {
        std::unordered_map<int, float> scores;
        scores.reserve(candidates.size());
        for (const ShadowCasterCandidate& candidate : candidates)
            scores[candidate.mLightId] = importance(candidate);

        // A light that is no longer a candidate (destroyed, or culled out of the cluster volume)
        // frees its slot immediately; there is nothing worth holding onto.
        for (auto it = mActive.begin(); it != mActive.end();)
        {
            if (!scores.contains(*it))
            {
                mHeldFrames.erase(*it);
                it = mActive.erase(it);
            }
            else
            {
                ++mHeldFrames[*it];
                ++it;
            }
        }

        auto isActive = [this](int id) { return std::find(mActive.begin(), mActive.end(), id) != mActive.end(); };

        // Fill any free slots with the strongest remaining candidates before considering swaps.
        std::vector<int> ranked;
        ranked.reserve(candidates.size());
        for (const ShadowCasterCandidate& candidate : candidates)
            if (!isActive(candidate.mLightId))
                ranked.push_back(candidate.mLightId);
        std::sort(ranked.begin(), ranked.end(),
            [&scores](int left, int right) { return scores.at(left) > scores.at(right); });

        std::size_t next = 0;
        while (mActive.size() < mSettings.mMaxShadowCasters && next < ranked.size())
        {
            mActive.push_back(ranked[next]);
            mHeldFrames[ranked[next]] = 0;
            ++next;
        }

        if (next >= ranked.size() || mActive.size() < mSettings.mMaxShadowCasters)
            return;

        // The budget is full: only now consider evicting a long-held, weak incumbent in favour of a
        // meaningfully stronger challenger, weakest incumbent first.
        std::vector<int> eligible;
        for (int id : mActive)
            if (mHeldFrames[id] >= mSettings.mMinHoldFrames)
                eligible.push_back(id);
        std::sort(eligible.begin(), eligible.end(),
            [&scores](int left, int right) { return scores.at(left) < scores.at(right); });

        for (int incumbent : eligible)
        {
            if (next >= ranked.size())
                break;
            const int challenger = ranked[next];
            // ranked is sorted descending, so once a challenger fails to clear the margin, no later
            // (weaker) challenger could clear it either; stop checking entirely.
            if (scores.at(challenger) <= scores.at(incumbent) * mSettings.mSwapMargin)
                break;

            *std::find(mActive.begin(), mActive.end(), incumbent) = challenger;
            mHeldFrames.erase(incumbent);
            mHeldFrames[challenger] = 0;
            ++next;
        }
    }

    bool ClusteredLightShadowBudget::isShadowCaster(int lightId) const
    {
        return std::find(mActive.begin(), mActive.end(), lightId) != mActive.end();
    }
}
