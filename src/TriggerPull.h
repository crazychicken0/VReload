#pragma once

#include <algorithm>

namespace vreload
{
    /**
     * When an analog trigger counts as pulled: from its pull point until it's let back a little below it, so a finger
     * resting at the point doesn't flicker and automatic fire keeps going. Plain std, so it is unit tested.
     */
    class TriggerPull
    {
    public:
        // how far below the pull point the trigger is let go of again
        static constexpr float HYSTERESIS = 0.08f;

        // one frame: the trigger's pull (0 to 1) and the point it has to reach; true while it counts as pulled
        bool update(const float pull, const float point)
        {
            const float at = std::clamp(point, 0.05f, 1.0f);
            const bool was = _pulled;
            // a very light point still needs the finger to come back toward rest
            _pulled = pull >= (was ? (std::max)(at - HYSTERESIS, at * 0.5f) : at);
            _justPulled = _pulled && !was;
            return _pulled;
        }

        // whether it reached the pull point on the last update
        [[nodiscard]] bool justPulled() const
        {
            return _justPulled;
        }

        void reset()
        {
            _pulled = false;
            _justPulled = false;
        }

    private:
        bool _pulled = false;
        bool _justPulled = false;
    };
}
