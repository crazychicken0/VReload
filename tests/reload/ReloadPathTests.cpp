#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "ReloadPath.h"

using Catch::Approx;
using vreload::ReloadPath;

namespace
{
    // an L: 10 along x, then 10 along y
    ReloadPath lPath()
    {
        return ReloadPath({ { 0, 0, 0 }, { 10, 0, 0 }, { 10, 10, 0 } });
    }
}

TEST_CASE("a path's length is the sum of its segments", "[ReloadPath]")
{
    REQUIRE(lPath().length() == Approx(20.0f));
}

TEST_CASE("a point projects to the nearest place on the path, by length", "[ReloadPath]")
{
    const auto path = lPath();
    SECTION("on the first leg")
    {
        const auto p = path.project({ 5, 3, 0 });
        CHECK(p.progress == Approx(0.25f));
        CHECK(p.distance == Approx(3.0f));
    }
    SECTION("on the second leg")
    {
        const auto p = path.project({ 12, 5, 0 });
        CHECK(p.progress == Approx(0.75f));
        CHECK(p.distance == Approx(2.0f));
    }
    SECTION("past the end stays at the end")
    {
        const auto p = path.project({ 10, 30, 0 });
        CHECK(p.progress == Approx(1.0f));
        CHECK(p.distance == Approx(20.0f));
    }
    SECTION("before the start stays at the start")
    {
        CHECK(path.project({ -5, 0, 0 }).progress == Approx(0.0f));
    }
}

TEST_CASE("a projection from a progress on never goes before it", "[ReloadPath]")
{
    const auto path = lPath();
    // nearest is the start, but only the second half counts
    const auto p = path.project({ 0, 0, 0 }, 0.5f);
    CHECK(p.progress == Approx(0.5f));
    CHECK(p.distance == Approx(10.0f));
}

TEST_CASE("the point at a progress lies on the path", "[ReloadPath]")
{
    const auto path = lPath();
    const auto a = path.at(0.25f);
    CHECK(a[0] == Approx(5.0f));
    CHECK(a[1] == Approx(0.0f));
    const auto b = path.at(0.75f);
    CHECK(b[0] == Approx(10.0f));
    CHECK(b[1] == Approx(5.0f));
    CHECK(path.at(2.0f)[1] == Approx(10.0f));
}

TEST_CASE("an insert starts sliding where the given length of path is left", "[ReloadPath]")
{
    const auto path = lPath();
    CHECK(path.progressWithLengthLeft(5.0f) == Approx(0.75f));
    CHECK(path.progressWithLengthLeft(50.0f) == Approx(0.0f));
}

TEST_CASE("a progress is timed by the frames the points were recorded in", "[ReloadPath]")
{
    // three frames: 10 units in the first, 30 in the second: halfway by length is in the second frame
    const ReloadPath path({ { 0, 0, 0 }, { 10, 0, 0 }, { 40, 0, 0 } });
    CHECK(path.timeAt(0.25f) == Approx(0.5f));
    CHECK(path.timeAt(0.5f) == Approx(0.5f + 0.5f * (10.0f / 30.0f)));
    CHECK(path.timeAt(1.0f) == Approx(1.0f));
    CHECK(path.timeAt(0.0f) == Approx(0.0f));
}

TEST_CASE("an eject drops once the given length is travelled", "[ReloadPath]")
{
    const auto path = lPath();
    CHECK(path.progressWithLengthTravelled(5.0f) == Approx(0.25f));
    CHECK(path.progressWithLengthTravelled(50.0f) == Approx(1.0f));
}

TEST_CASE("a path of one point is always at its end", "[ReloadPath]")
{
    const ReloadPath path({ { 1, 2, 3 } });
    const auto p = path.project({ 1, 2, 4 });
    CHECK(p.progress == Approx(1.0f));
    CHECK(p.distance == Approx(1.0f));
    CHECK(path.length() == Approx(0.0f));
}
