#pragma once

#include <array>
#include <vector>

namespace vreload
{
    /**
     * A step's path: the points a part's grab point passes through in the game's reload animation, in the weapon's
     * space. The hand moves the part along it: the point of the path nearest the hand says how far along the step is.
     *
     * Plain std, so it is tested without the game (tests/reload/ReloadPathTests.cpp).
     */
    class ReloadPath
    {
    public:
        using Point = std::array<float, 3>;

        explicit ReloadPath(std::vector<Point> points);

        struct Projection
        {
            // how far along the path the nearest point is, 0 at its start to 1 at its end, by length
            float progress = 0.0f;
            // how far the point is from the path
            float distance = 0.0f;
        };

        // the point of the path nearest p, from progress `from` on (an insert slides only along the path's end)
        [[nodiscard]] Projection project(const Point& p, float from = 0.0f) const;

        // the point at a progress, 0 to 1
        [[nodiscard]] Point at(float progress) const;

        // the share of the step's time at a progress: the path's points are a frame apart, so the time is where between them
        // the progress falls (a part that slows down covers less length in the same time)
        [[nodiscard]] float timeAt(float progress) const;

        // the progress at which `length` of the path has been travelled (1 when the path is shorter): where an eject drops
        [[nodiscard]] float progressWithLengthTravelled(float length) const;

        // the progress at which `length` of the path is left (0 when the path is shorter): where an insert starts sliding
        [[nodiscard]] float progressWithLengthLeft(float length) const;

        [[nodiscard]] float length() const
        {
            return _length;
        }

        [[nodiscard]] bool empty() const
        {
            return _points.empty();
        }

    private:
        std::vector<Point> _points;
        // the length from the start to each point
        std::vector<float> _cumulative;
        float _length = 0.0f;
    };
}
