#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "MagazineSlide.h"

using Catch::Approx;
using vreload::MagazineSlide;

namespace
{
    // a magazine that slides 10 units straight down out of its gun
    MagazineSlide downSlide()
    {
        return MagazineSlide({ 0, 0, -1 }, 10.0f);
    }
}

TEST_CASE("a magazine far from the line stays free", "[MagazineSlide]")
{
    auto slide = downSlide();
    CHECK(slide.update({ 10, 0, -10 }) == MagazineSlide::Result::Free);
    CHECK(slide.update({ 0, 0, -20 }) == MagazineSlide::Result::Free);
    CHECK_FALSE(slide.isOn());
}

TEST_CASE("near the line's open end the magazine locks on and slides", "[MagazineSlide]")
{
    auto slide = downSlide();
    REQUIRE(slide.update({ 2, 0, -11 }) == MagazineSlide::Result::Sliding);
    CHECK(slide.isOn());
    // past the open end, clamped to it
    CHECK(slide.along() == Approx(10.0f));
    CHECK(slide.update({ 1, 1, -6 }) == MagazineSlide::Result::Sliding);
    CHECK(slide.along() == Approx(6.0f));
    const auto offset = slide.offset();
    CHECK(offset[0] == Approx(0.0f));
    CHECK(offset[2] == Approx(-6.0f));
}

TEST_CASE("the magazine is seated only at the line's end in the gun", "[MagazineSlide]")
{
    auto slide = downSlide();
    REQUIRE(slide.update({ 0, 0, -9 }) == MagazineSlide::Result::Sliding);
    CHECK(slide.update({ 0, 0, -1 }) == MagazineSlide::Result::Sliding);
    CHECK(slide.update({ 0, 0, -0.2f }) == MagazineSlide::Result::Seated);
    // pushed through the gun, still at the seat
    CHECK(slide.update({ 0, 0, 5 }) == MagazineSlide::Result::Seated);
    CHECK(slide.along() == Approx(0.0f));
}

TEST_CASE("pulled off the line or back out past its end the magazine comes free", "[MagazineSlide]")
{
    SECTION("sideways")
    {
        auto slide = downSlide();
        REQUIRE(slide.update({ 0, 0, -5 }) == MagazineSlide::Result::Sliding);
        // between capture and release it stays on
        CHECK(slide.update({ 6, 0, -5 }) == MagazineSlide::Result::Sliding);
        CHECK(slide.update({ 9, 0, -5 }) == MagazineSlide::Result::Free);
        CHECK_FALSE(slide.isOn());
    }
    SECTION("out the open end")
    {
        auto slide = downSlide();
        REQUIRE(slide.update({ 0, 0, -5 }) == MagazineSlide::Result::Sliding);
        CHECK(slide.update({ 0, 0, -13 }) == MagazineSlide::Result::Sliding);
        CHECK(slide.update({ 0, 0, -15 }) == MagazineSlide::Result::Free);
    }
}

TEST_CASE("a direction that isn't unit length is made so", "[MagazineSlide]")
{
    MagazineSlide slide({ 0, 0, -4 }, 10.0f);
    REQUIRE(slide.update({ 0, 0, -5 }) == MagazineSlide::Result::Sliding);
    CHECK(slide.along() == Approx(5.0f));
}
