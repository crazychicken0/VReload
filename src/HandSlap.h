#pragma once

#include <array>
#include <cmath>

namespace vreload
{
    /**
     * Whether an open hand slaps a part of the gun: passes near it, fast enough, the way it goes. Positions in the gun's
     * space and game units (one is about 1.4 cm). Plain std, so it is unit tested.
     */
    class HandSlap
    {
    public:
        using Point = std::array<float, 3>;

        // how near the palm passes, and the least of its way that has to be the part's (1 is straight along it)
        constexpr explicit HandSlap(const float radius, const float along)
            : _radius(radius),
              _along(along)
        {}

        // a frame of the hand: true on the one that completes a slap of the part at `target`, which goes `way` (any length)
        bool update(const Point& hand, const Point& target, const Point& way, const float seconds)
        {
            const auto last = _last;
            const bool hadLast = _hasLast;
            _last = hand;
            _hasLast = true;
            if (!hadLast || seconds <= 0.0f || length(minus(hand, target)) > _radius) {
                _travelled = 0.0f;
                _done = false;
                return false;
            }
            const auto moved = minus(hand, last);
            const float distance = length(moved);
            const float wayLength = length(way);
            const float forward = wayLength > 0.0f ? (moved[0] * way[0] + moved[1] * way[1] + moved[2] * way[2]) / wayLength : 0.0f;
            if (distance < SPEED * seconds || forward < _along * distance) {
                _travelled = 0.0f;
                _done = false;
                return false;
            }
            _travelled += distance;
            if (_done || _travelled < TRAVEL) {
                return false;
            }
            _done = true; // once a swipe: the hand stops, turns or leaves before the next
            return true;
        }

        // the hand not followed for a while: its next position is not a move
        void reset()
        {
            _hasLast = false;
            _travelled = 0.0f;
            _done = false;
        }

    private:
        // units a second, about half a meter, and how far it has to keep that up
        static constexpr float SPEED = 35.0f;
        static constexpr float TRAVEL = 2.0f;

        static Point minus(const Point& a, const Point& b)
        {
            return { a[0] - b[0], a[1] - b[1], a[2] - b[2] };
        }

        static float length(const Point& v)
        {
            return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        }

        float _radius;
        float _along;
        Point _last{};
        bool _hasLast = false;
        float _travelled = 0.0f;
        bool _done = false;
    };
}
