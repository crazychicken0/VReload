#pragma once

#include <algorithm>

namespace vreload
{
    /**
     * A lever action's lever, worked by the gun hand while the other hand holds the gun still: pushed forward, toward the
     * other hand, to open it, and pulled back to close it. Follows the distance between the hands, in game units (one is
     * about 1.4 cm), so it works however the gun is turned. Plain std, so it is unit tested.
     */
    class LeverPush
    {
    public:
        // how far the gun hand pushes to open the lever all the way
        static constexpr float THROW = 6.0f;

        // a frame of the hands this far apart: how far the lever has come, 0 to 1, opening or closing
        float update(const float distance, const bool closing)
        {
            if (!_following) {
                _following = true;
                _rest = distance;
                _in = distance;
            }
            _in = closing ? (std::min)(_in, distance) : distance;
            if (!closing) {
                _rest = (std::max)(_rest, distance);
                return std::clamp((_rest - distance - SLACK) / (THROW - SLACK), 0.0f, 1.0f);
            }
            // all but the last of the way back is enough: the hands needn't find where they began
            // (nor come back further than a throw, however far in they went)
            const float back = std::clamp(_rest - _in, SLACK, THROW) * CLOSED_AT;
            return std::clamp((distance - _in) / back, 0.0f, 1.0f);
        }

        // the hand back on the gun with the lever open: it closes from where the hands are now
        void holdOpen(const float distance)
        {
            _following = true;
            _in = distance;
            _rest = distance + THROW;
        }

        // how far the gun hand is ahead of where it held the gun: the gun itself stays with the other hand
        [[nodiscard]] float ahead(const float distance) const
        {
            return _following ? std::clamp(_rest - distance, 0.0f, 2.0f * THROW) : 0.0f;
        }

        // the hands not on the gun, or a new lever
        void reset()
        {
            _following = false;
        }

    private:
        // the hands' own sway, which doesn't move the lever
        static constexpr float SLACK = 1.0f;
        static constexpr float CLOSED_AT = 0.8f;

        bool _following = false;
        float _rest = 0.0f;
        float _in = 0.0f;
    };
}
