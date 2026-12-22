#include "GripAlign.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <limits>
#include <vector>

using vreload::GripAlign;
using vreload::GripSettle;

// the places are measured in the game (devbench's state, grip)

TEST_CASE("a gun held by its grip is left alone", "[grip]")
{
    CHECK_FALSE(GripAlign::shift({ 2.51f, -6.99f, -3.75f }, { 0.0f, 2.87f, 0.96f })); // Assault Rifle
    CHECK_FALSE(GripAlign::shift({ 2.88f, -5.36f, -0.61f }, { 0.0f, 4.95f, -1.26f })); // Combat Rifle: a stock's grip
    CHECK_FALSE(GripAlign::shift({ 3.38f, -6.68f, -4.25f }, { 0.24f, 4.68f, 1.15f })); // 10mm
    CHECK_FALSE(GripAlign::shift({ 2.6f, -7.5f, 1.6f }, { 0.0f, 2.7f, -1.8f })); // Laser Musket: the highest in the hand
    CHECK_FALSE(GripAlign::shift({ 3.0f, -5.5f, -0.7f }, { -1.4f, 4.7f, 1.9f })); // Missile Launcher
}

TEST_CASE("a gun held by its stock moves back until the finger is at its trigger", "[grip]")
{
    const GripAlign::Point hand{ 2.63f, -3.78f, -3.39f };
    const GripAlign::Point trigger{ -0.05f, 17.14f, 0.32f }; // FACTOR
    const auto move = GripAlign::shift(hand, trigger);
    REQUIRE(move);
    CHECK((*move)[0] == 0.0f);
    CHECK((*move)[2] == 0.0f);
    CHECK(trigger[1] + (*move)[1] - hand[1] == Catch::Approx(GripAlign::USUAL[1]));
    // moved so, it is held right
    CHECK_FALSE(GripAlign::shift(hand, { trigger[0] + (*move)[0], trigger[1] + (*move)[1], trigger[2] + (*move)[2] }));
}

TEST_CASE("a trigger's node alone moves only a gun held by its stock", "[grip]")
{
    const GripAlign::Point hand{ 2.63f, -3.78f, -3.39f };
    const auto move = GripAlign::shiftByNode(hand, { -0.05f, 17.14f, 0.32f }); // FACTOR
    REQUIRE(move);
    CHECK((*move)[1] == Catch::Approx(-10.62f).margin(0.01));
    CHECK_FALSE(GripAlign::shiftByNode(hand, { 0.0f, 0.0f, -2.1f })); // the Broadsider's kind: behind the finger
    CHECK_FALSE(GripAlign::shiftByNode({ 3.1f, -7.6f, -5.7f }, { -1.8f, -8.6f, -19.3f })); // laser
    CHECK_FALSE(GripAlign::shiftByNode({ 3.0f, -8.9f, -3.4f }, { 3.4f, 2.9f, 10.8f })); // plasma
}

namespace
{
    // a block, by its sides: from and to of x, y and z
    void addBlock(std::vector<GripAlign::Point>& surface, const float y0, const float y1, const float z0, const float z1)
    {
        const auto side = [&](const GripAlign::Point& a, const GripAlign::Point& b, const GripAlign::Point& c, const GripAlign::Point& d) {
            surface.insert(surface.end(), { a, b, c, a, c, d });
        };
        for (const float x : { -0.7f, 0.7f }) {
            side({ x, y0, z0 }, { x, y1, z0 }, { x, y1, z1 }, { x, y0, z1 });
        }
        for (const float y : { y0, y1 }) {
            side({ -0.7f, y, z0 }, { 0.7f, y, z0 }, { 0.7f, y, z1 }, { -0.7f, y, z1 });
        }
    }
}

TEST_CASE("a pistol's grip goes back into the palm", "[grip]")
{
    // about the M1911: the grip ends 5.4 behind the trigger, the slide is above it
    const GripAlign::Point hand{ 2.6f, -3.8f, -3.4f };
    const GripAlign::Point trigger{ 0.0f, 2.8f, -0.1f };
    std::vector<GripAlign::Point> surface;
    addBlock(surface, -2.6f, 1.3f, -8.0f, 0.5f);
    addBlock(surface, -3.0f, 14.0f, 0.5f, 3.0f);
    const auto move = GripAlign::shiftByGrip(hand, trigger, surface);
    REQUIRE(move);
    CHECK((*move)[0] == 0.0f);
    CHECK((*move)[2] == 0.0f);
    CHECK((*move)[1] == Catch::Approx(1.75f).margin(0.1)); // by its trigger alone: 3.7, a gap behind the grip
    // a stock behind the grip, with room for the hand between them, changes nothing
    addBlock(surface, -30.0f, -7.0f, -8.0f, 3.0f);
    CHECK(GripAlign::shiftByGrip(hand, trigger, surface) == move);
    // a gun whose trigger is far too low in the hand comes up as well
    for (auto& corner : surface) {
        corner[2] -= 4.6f;
    }
    const auto up = GripAlign::shiftByGrip(hand, { 0.0f, 2.8f, -4.7f }, surface);
    REQUIRE(up);
    CHECK((*up)[2] == Catch::Approx(4.2f).margin(0.01));
}

TEST_CASE("a mesh only named a trigger isn't one", "[grip]")
{
    CHECK(GripAlign::looksLikeTrigger({ -0.3f, 2.4f, -1.5f }, { 0.1f, 5.1f, 1.1f })); // 10mm
    CHECK(GripAlign::looksLikeTrigger({ -0.6f, 16.0f, -1.7f }, { 0.6f, 21.3f, 0.7f })); // a bullpup's, with its bar
    CHECK_FALSE(GripAlign::looksLikeTrigger({ -0.7f, 10.5f, -1.2f }, { 0.7f, 16.2f, -0.7f })); // Hunting Shotgun: a flat plate
    CHECK_FALSE(GripAlign::looksLikeTrigger({ -0.8f, 14.4f, -2.0f }, { 0.7f, 22.4f, 1.9f })); // P90: half its grip
    CHECK_FALSE(GripAlign::looksLikeTrigger({ 1e9f, 1e9f, 1e9f }, { -1e9f, -1e9f, -1e9f })); // no triangles
}

TEST_CASE("a stock is no grip to go by", "[grip]")
{
    std::vector<GripAlign::Point> surface;
    addBlock(surface, -30.0f, 1.3f, -5.0f, 3.0f);
    CHECK_FALSE(GripAlign::shiftByGrip({ 2.6f, -3.8f, -3.4f }, { 0.0f, 2.8f, -0.1f }, surface));
    CHECK_FALSE(GripAlign::shiftByGrip({ 2.6f, -3.8f, -3.4f }, { 0.0f, 2.8f, -0.1f }, {}));
}

TEST_CASE("a trigger that can't be right moves nothing", "[grip]")
{
    CHECK_FALSE(GripAlign::shift({ 0.0f, 0.0f, 0.0f }, { 0.0f, 60.0f, 0.0f }));
    CHECK_FALSE(GripAlign::shift({ 0.0f, 0.0f, 0.0f }, { 0.0f, std::numeric_limits<float>::quiet_NaN(), 0.0f }));
}

TEST_CASE("a gun is measured once its hand and its trigger are still", "[grip]")
{
    const GripAlign::Point hand{ 2.63f, -3.78f, -3.39f };
    GripSettle settle;
    // the hand is still, but the trigger is on its way from the last gun's place (10mm) to this one's (FACTOR)
    for (float y = 4.7f; y < 17.0f; y += 0.4f) {
        REQUIRE_FALSE(settle.update(hand, GripAlign::Point{ 0.0f, y, 0.3f }));
    }
    int frames = 1;
    while (!settle.update(hand, GripAlign::Point{ 0.0f, 17.1f, 0.3f })) {
        REQUIRE(++frames < 60);
    }
    CHECK(frames == GripSettle::FRAMES);
    // and only once
    for (int i = 0; i < 200; ++i) {
        REQUIRE_FALSE(settle.update(hand, GripAlign::Point{ 0.0f, 17.1f, 0.3f }));
    }
}

TEST_CASE("a trigger creeping slower than a frame can tell isn't still", "[grip]")
{
    GripSettle settle;
    for (int i = 0; i < 100; ++i) {
        REQUIRE_FALSE(settle.update({}, GripAlign::Point{ 0.0f, 10.0f + static_cast<float>(i) * 0.02f, 0.0f }));
    }
}

TEST_CASE("a trigger measured too soon is measured again where it settles, a pulled one isn't", "[grip]")
{
    GripSettle settle;
    const auto countMeasured = [&settle](const float y) {
        int measured = 0;
        for (int i = 0; i < 100; ++i) {
            measured += settle.update({}, GripAlign::Point{ 0.0f, y, 0.0f }) ? 1 : 0;
        }
        return measured;
    };
    CHECK(countMeasured(12.9f) == 1);
    CHECK(countMeasured(17.1f) == 1);
    CHECK(countMeasured(16.5f) == 0); // pulled
    CHECK(countMeasured(17.1f) == 0);
}

TEST_CASE("a gun without a trigger node, or held by the other hand too", "[grip]")
{
    GripSettle settle;
    int measured = 0;
    for (int i = 0; i < 100; ++i) {
        measured += settle.update({}, std::nullopt) ? 1 : 0;
    }
    CHECK(measured == 1);
    GripSettle held;
    for (int i = 0; i < 100; ++i) {
        REQUIRE_FALSE(held.update({}, std::nullopt));
        if (i % 5 == 0) {
            held.interrupt();
        }
    }
}
