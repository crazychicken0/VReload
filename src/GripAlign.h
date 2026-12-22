#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace vreload
{
    /**
     * How far a gun is held off its grip, by its trigger: the index finger reaches the trigger from the same place of the
     * hand on every gun, so a trigger far from there is a gun held by its stock (many modded guns in VR). Points are in the
     * weapon's space (x right, y along the barrel, z up, game units: one is about 1.4 cm). Plain std, so it is unit tested.
     */
    struct GripAlign
    {
        using Point = std::array<float, 3>;

        // the trigger from the gun hand's wrist on the game's own guns, as FRIK holds them (22 measured: x -4.4 to -2.6, y 8.8
        // to 11.9, z -3.5 to 4.5): the usual place, and how far to each side of it a gun is left alone. A rifle stock's grip
        // is higher in the hand than a pistol's, so z says little
        static constexpr Point USUAL{ -2.9f, 10.3f, 1.0f };
        static constexpr Point SLACK{ 2.5f, 3.0f, 6.0f };
        // more than this isn't a gun held wrong but a trigger that isn't where its node says
        static constexpr float FARTHEST = 28.0f;

        /**
         * Whether a mesh named a trigger is one, by its low and high corners: a finger's height, and not long. A mod's shotgun
         * has a flat plate of that name well ahead of its trigger, another gun half its grip.
         */
        static bool looksLikeTrigger(const Point& low, const Point& high)
        {
            return high[2] - low[2] >= 1.0f && high[1] - low[1] <= 6.0f;
        }

        /**
         * How far to move the gun, in its own space, for its trigger to come to the finger; none for a gun held right, or
         * whose trigger can't be trusted. A direction that is about right is left as it is.
         */
        static std::optional<Point> shift(const Point& hand, const Point& trigger)
        {
            Point move{};
            float length = 0.0f;
            for (std::size_t i = 0; i < 3; ++i) {
                const float off = trigger[i] - hand[i] - USUAL[i];
                if (!std::isfinite(off)) {
                    return std::nullopt;
                }
                if (std::abs(off) > SLACK[i]) {
                    move[i] = -off;
                }
                length += move[i] * move[i];
            }
            length = std::sqrt(length);
            if (length == 0.0f || length > FARTHEST) {
                return std::nullopt;
            }
            return move;
        }

        /**
         * The same by the trigger's node, for a gun with no trigger mesh to go by. The node of a gun whose trigger doesn't move
         * may be anywhere, so it is believed only in line with the finger and too far ahead of it: a gun held by its stock.
         */
        static std::optional<Point> shiftByNode(const Point& hand, const Point& node)
        {
            const auto move = shift(hand, node);
            return move && (*move)[0] == 0.0f && (*move)[1] < 0.0f && (*move)[2] == 0.0f ? move : std::nullopt;
        }

        // where the back of a grip lies in the palm: its height from the wrist, and how far ahead of the wrist it is. The same
        // on the game's own guns with a grip of their own, within half a unit
        struct Palm
        {
            float height;
            float ahead;
        };

        static constexpr std::array<Palm, 3> PALM{ { { 2.3f, 3.4f }, { 1.3f, 2.95f }, { 0.3f, 2.5f } } };
        // the trigger from the wrist on those guns: how high, and how far ahead at least and at most
        static constexpr float LOWEST = 2.9f;
        static constexpr float HIGHEST = 4.5f;
        static constexpr float NEAREST = 8.4f;
        static constexpr float FURTHEST = 11.6f;
        // the three heights are of one grip when they'd move the gun alike
        static constexpr float ALIKE = 1.0f;
        // a trigger's node is about this much above the middle of its mesh
        static constexpr float NODE_ABOVE = 1.0f;

        /**
         * How far behind the trigger the back of the grip is, at a height, from the gun's surface (three corners a triangle);
         * none where there's no grip that ends before the stock.
         */
        static std::optional<float> gripBack(const std::span<const Point> triangles, const Point& trigger, const float height)
        {
            // the gun's middle, and the gap in it (a hollow grip's) that is still one part
            constexpr float MIDDLE = 1.5f;
            constexpr float GAP = 1.2f;
            std::vector<std::pair<float, float>> parts;
            for (std::size_t i = 0; i + 2 < triangles.size(); i += 3) {
                float from = 1e9f;
                float to = -1e9f;
                float aside = 1e9f;
                for (std::size_t k = 0; k < 3; ++k) {
                    const auto& a = triangles[i + k];
                    const auto& b = triangles[i + (k + 1) % 3];
                    if (a[2] == b[2] || (a[2] - height) * (b[2] - height) > 0.0f) {
                        continue;
                    }
                    const float along = (height - a[2]) / (b[2] - a[2]);
                    const float behind = trigger[1] - (a[1] + (b[1] - a[1]) * along);
                    from = (std::min)(from, behind);
                    to = (std::max)(to, behind);
                    aside = (std::min)(aside, std::abs(a[0] + (b[0] - a[0]) * along - trigger[0]));
                }
                if (from <= to && aside < MIDDLE) {
                    parts.emplace_back(from, to);
                }
            }
            std::ranges::sort(parts);
            for (std::size_t i = 0; i < parts.size();) {
                auto [from, to] = parts[i++];
                while (i < parts.size() && parts[i].first <= to + GAP) {
                    to = (std::max)(to, parts[i++].second);
                }
                const float thick = to - (std::max)(from, 0.0f);
                if (to >= 2.5f && to <= 9.5f && thick >= 1.2f && thick <= 7.5f) {
                    return to;
                }
            }
            return std::nullopt;
        }

        /**
         * How far to move a gun with a grip of its own (a pistol, most modern rifles) for the back of the grip to lie in the
         * palm: real pistols have it nearer the trigger than the game's, so by the trigger alone there'd be a gap behind it.
         * None for a gun with no such grip.
         */
        static std::optional<Point> shiftByGrip(const Point& hand, const Point& trigger, const std::span<const Point> triangles)
        {
            const float up = trigger[2] - hand[2];
            const float ahead = trigger[1] - hand[1];
            if (!std::isfinite(up) || !std::isfinite(ahead) || !(std::abs(trigger[0] - hand[0] - USUAL[0]) <= SLACK[0])) {
                return std::nullopt;
            }
            const float raise = std::clamp(up, LOWEST, HIGHEST) - up;
            std::array<float, PALM.size()> moves{};
            for (std::size_t i = 0; i < PALM.size(); ++i) {
                const auto back = gripBack(triangles, trigger, hand[2] + PALM[i].height - raise);
                if (!back) {
                    return std::nullopt;
                }
                moves[i] = PALM[i].ahead + *back - ahead;
            }
            std::ranges::sort(moves);
            if (moves.back() - moves.front() > ALIKE) {
                return std::nullopt;
            }
            // the finger still has to reach the trigger
            const float move = std::clamp(ahead + moves[PALM.size() / 2], NEAREST, FURTHEST) - ahead;
            if (std::hypot(move, raise) > FARTHEST) {
                return std::nullopt;
            }
            return Point{ 0.0f, move, raise };
        }
    };

    /**
     * Whether a gun just drawn has settled, for GripAlign to measure it: as it is drawn, the game blends from the last gun's
     * pose into this one's, and its trigger is somewhere between the two. The hand and the trigger have to be still together,
     * and a trigger that settles elsewhere after all is measured again. Plain std, so it is unit tested.
     */
    class GripSettle
    {
    public:
        using Point = GripAlign::Point;

        // frames both are still before the first measurement, and before one is made again
        static constexpr int FRAMES = 10;
        static constexpr int FRAMES_AGAIN = 30;
        // still: no further than this from where they were when the count began, so a slow drift counts as moving
        static constexpr float STILL = 0.05f;
        // a trigger this far from where it was measured was measured too soon; a pulled one goes less far
        static constexpr float ELSEWHERE = 1.0f;

        /**
         * Once a frame, with nothing holding the gun but its hand. The trigger is its node's place, none for a gun without
         * one. True when the gun is to be measured now.
         */
        bool update(const Point& hand, const std::optional<Point>& trigger)
        {
            if (_frames == 0 || !isNear(hand, _hand, STILL) || trigger.has_value() != _trigger.has_value() || (trigger && !isNear(*trigger, *_trigger, STILL))) {
                _hand = hand;
                _trigger = trigger;
                _frames = 1;
                return false;
            }
            ++_frames;
            if (_measured ? _frames < FRAMES_AGAIN || !trigger || (_measuredTrigger && isNear(*trigger, *_measuredTrigger, ELSEWHERE)) : _frames < FRAMES) {
                return false;
            }
            _measured = true;
            _measuredTrigger = trigger;
            return true;
        }

        // the gun isn't free this frame: the count starts over
        void interrupt()
        {
            _frames = 0;
        }

    private:
        static bool isNear(const Point& a, const Point& b, const float distance)
        {
            for (std::size_t i = 0; i < 3; ++i) {
                if (!(std::abs(a[i] - b[i]) < distance)) {
                    return false;
                }
            }
            return true;
        }

        int _frames = 0;
        Point _hand{};
        std::optional<Point> _trigger;
        bool _measured = false;
        std::optional<Point> _measuredTrigger;
    };
}
