#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "MagazineGuess.h"

using Catch::Matchers::WithinAbs;
using vreload::MagazineGuess;

namespace
{
    // the corners of a box section at a height
    void addRing(std::vector<MagazineGuess::Point>& points, const float x, const float y, const float z, const float half)
    {
        for (const float dx : { -half, half }) {
            for (const float dy : { -half, half }) {
                points.push_back({ x + dx, y + dy, z });
            }
        }
    }
}

TEST_CASE("The open end of a straight magazine is the middle of its bottom", "[magazine-guess]")
{
    std::vector<MagazineGuess::Point> points;
    addRing(points, 1.0f, 10.0f, 2.0f, 0.8f);
    addRing(points, 1.0f, 10.0f, -8.0f, 0.8f);
    const auto guess = MagazineGuess::measure(points);
    REQUIRE(guess);
    CHECK_THAT(guess->end[0], WithinAbs(1.0f, 0.001f));
    CHECK_THAT(guess->end[1], WithinAbs(10.0f, 0.001f));
    CHECK_THAT(guess->end[2], WithinAbs(-8.0f, 0.001f));
    CHECK_THAT(guess->center[2], WithinAbs(-3.0f, 0.001f));
}

TEST_CASE("The open end of a curved magazine is where it curves to", "[magazine-guess]")
{
    std::vector<MagazineGuess::Point> points;
    for (int i = 0; i <= 20; ++i) {
        const float t = static_cast<float>(i) / 20.0f;
        addRing(points, 0.0f, 5.0f * t * t, -12.0f * t, 0.8f);
    }
    // detail crowded on one side of the bottom doesn't move it
    for (int i = 0; i < 200; ++i) {
        points.push_back({ 0.8f, 5.0f, -12.0f });
    }
    const auto guess = MagazineGuess::measure(points);
    REQUIRE(guess);
    CHECK_THAT(guess->end[0], WithinAbs(0.0f, 0.001f));
    CHECK_THAT(guess->end[1], WithinAbs(4.5f, 0.6f));
    CHECK_THAT(guess->end[2], WithinAbs(-12.0f, 0.001f));
}

TEST_CASE("A stray vertex beside the end doesn't move it", "[magazine-guess]")
{
    std::vector<MagazineGuess::Point> points;
    addRing(points, 0.0f, 0.0f, 0.0f, 3.0f);
    addRing(points, 0.0f, 0.0f, -6.0f, 3.0f);
    addRing(points, 0.0f, 0.5f, -6.0f, 2.0f);
    points.push_back({ 0.0f, -25.0f, -6.0f });
    const auto guess = MagazineGuess::measure(points);
    REQUIRE(guess);
    CHECK_THAT(guess->end[1], WithinAbs(0.0f, 0.001f));
}

TEST_CASE("The open end of a magazine in the gun's side is the one out there", "[magazine-guess]")
{
    for (const float side : { -1.0f, 1.0f }) {
        std::vector<MagazineGuess::Point> points;
        addRing(points, side * 1.0f, 6.0f, 1.0f, 0.8f);
        addRing(points, side * 12.0f, 6.0f, 0.0f, 0.8f);
        const auto guess = MagazineGuess::measure(points);
        REQUIRE(guess);
        CHECK_THAT(guess->end[0], WithinAbs(side * 12.8f, 0.001f));
        CHECK_THAT(guess->end[1], WithinAbs(6.0f, 0.001f));
        CHECK_THAT(guess->end[2], WithinAbs(0.0f, 0.001f));
    }
}

TEST_CASE("What isn't the size of a magazine isn't one", "[magazine-guess]")
{
    std::vector<MagazineGuess::Point> round;
    addRing(round, 0.0f, 0.0f, 0.0f, 0.3f);
    CHECK_FALSE(MagazineGuess::measure(round));
    std::vector<MagazineGuess::Point> gun;
    addRing(gun, 0.0f, 0.0f, 0.0f, 0.8f);
    addRing(gun, 0.0f, 45.0f, 0.0f, 0.8f);
    CHECK_FALSE(MagazineGuess::measure(gun));
    CHECK_FALSE(MagazineGuess::measure({}));
}
