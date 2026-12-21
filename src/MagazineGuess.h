#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <span>
#include <vector>

namespace vreload
{
    /**
     * Where a magazine VReload doesn't know (a modded gun's) goes into its gun from, by its mesh: its open end, the one
     * away from the gun. Points are in the weapon's space (x right, z up, game units: one is about 1.4 cm), where a magazine
     * goes in from below, or from the side when it lies across the gun. Plain std, so it is unit tested.
     */
    struct MagazineGuess
    {
        using Point = std::array<float, 3>;

        Point end{};
        Point center{};

        // a magazine's longest side: less is a lone round or a mark, more has the gun in it too
        static constexpr float SHORTEST = 2.0f;
        static constexpr float LONGEST = 32.0f;
        // how much of its height, from the bottom, is its end
        static constexpr float END_PART = 0.12f;
        // how much longer across the gun than any other way one from the side is
        static constexpr float SIDE_RATIO = 1.3f;
        // the farthest the end's outline reaches from the middle of its vertices
        static constexpr float END_REACH = 8.0f;

        static std::optional<MagazineGuess> measure(const std::span<const Point> points)
        {
            if (points.size() < 4) {
                return std::nullopt;
            }
            Point low = points.front();
            Point high = low;
            for (const auto& p : points) {
                for (std::size_t i = 0; i < 3; ++i) {
                    low[i] = (std::min)(low[i], p[i]);
                    high[i] = (std::max)(high[i], p[i]);
                }
            }
            const float longest = (std::max)({ high[0] - low[0], high[1] - low[1], high[2] - low[2] });
            if (longest < SHORTEST || longest > LONGEST) {
                return std::nullopt;
            }
            // across the gun: longest to one side of it, and nearly all of it there
            const float wide = high[0] - low[0];
            const bool isSide = wide > SIDE_RATIO * (std::max)(high[1] - low[1], high[2] - low[2]) && std::abs(high[0] + low[0]) > wide * 0.5f;
            const std::size_t axis = isSide ? 0 : 2;
            const bool isHigh = isSide && high[0] + low[0] > 0.0f;
            const float tip = isHigh ? high[axis] : low[axis];
            const float depth = (high[axis] - low[axis]) * END_PART;
            // the middle of the end's outline, not of its vertices, which crowd where the mesh has detail; what lies far from
            // most of them (a stray vertex, a part beside it) not in it
            std::vector<Point> end;
            for (const auto& p : points) {
                if (std::abs(p[axis] - tip) <= depth) {
                    end.push_back(p);
                }
            }
            Point median{};
            for (std::size_t i = 0; i < 3; ++i) {
                std::vector<float> values;
                for (const auto& p : end) {
                    values.push_back(p[i]);
                }
                std::ranges::nth_element(values, values.begin() + values.size() / 2);
                median[i] = values[values.size() / 2];
            }
            Point endLow = high;
            Point endHigh = low;
            for (const auto& p : end) {
                if (std::abs(p[0] - median[0]) <= END_REACH && std::abs(p[1] - median[1]) <= END_REACH && std::abs(p[2] - median[2]) <= END_REACH) {
                    for (std::size_t i = 0; i < 3; ++i) {
                        endLow[i] = (std::min)(endLow[i], p[i]);
                        endHigh[i] = (std::max)(endHigh[i], p[i]);
                    }
                }
            }
            MagazineGuess guess;
            for (std::size_t i = 0; i < 3; ++i) {
                guess.end[i] = (endLow[i] + endHigh[i]) * 0.5f;
            }
            guess.end[axis] = tip;
            for (std::size_t i = 0; i < 3; ++i) {
                guess.center[i] = (low[i] + high[i]) * 0.5f;
            }
            return guess;
        }
    };
}
