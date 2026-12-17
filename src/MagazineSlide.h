#pragma once

#include <array>

namespace vreload
{
    /**
     * A magazine going into its gun along a straight line, as the game's reload animation slides it in: once the
     * magazine the hand carries comes near the line it locks onto it, slides along it as the hand pushes and pulls, and
     * is seated only at the line's end in the gun. Pulled off the line, or back out past its end, it is free again.
     *
     * Everything in the weapon's space, as the magazine's offset from its seat. Plain std, so it is tested without the
     * game (tests/reload/MagazineSlideTests.cpp).
     */
    class MagazineSlide
    {
    public:
        using Point = std::array<float, 3>;

        struct Tuning
        {
            // how near the line the carried magazine locks onto it, and how far off it (or out past its end) it comes free
            float captureRadius = 4.0f;
            float releaseRadius = 8.0f;
            float overshoot = 4.0f;
            // how near the seat it is seated
            float seatDistance = 0.5f;
        };

        // out: the line's direction away from the seat (unit); length: how far out it starts
        MagazineSlide(const Point& out, float length, Tuning tuning = {});

        enum class Result
        {
            Free, // not on the line
            Sliding, // on the line, along() out from the seat
            Seated,
        };

        // a frame: where the hand would hold the magazine, as its offset from the seat
        Result update(const Point& offsetFromSeat);

        // how far out from the seat the magazine is on the line, 0 to length
        [[nodiscard]] float along() const
        {
            return _along;
        }

        [[nodiscard]] bool isOn() const
        {
            return _on;
        }

        // the magazine's offset from the seat while on the line
        [[nodiscard]] Point offset() const
        {
            return { _out[0] * _along, _out[1] * _along, _out[2] * _along };
        }

        void reset()
        {
            _on = false;
            _along = 0.0f;
        }

    private:
        Point _out;
        float _length;
        Tuning _tuning;
        bool _on = false;
        float _along = 0.0f;
    };
}
