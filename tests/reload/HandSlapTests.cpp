#include <catch2/catch_test_macros.hpp>

#include "HandSlap.h"

using vreload::HandSlap;

namespace
{
    constexpr HandSlap::Point TARGET{ 0.0f, 0.0f, 0.0f };
    constexpr HandSlap::Point WAY{ 0.0f, -3.0f, 0.0f };

    // the hand going in a straight line through the target, `speed` units a second at 90 frames a second
    bool sweep(HandSlap& slap, const HandSlap::Point& direction, const float speed, const float start = -12.0f)
    {
        constexpr float FRAME = 1.0f / 90.0f;
        for (float at = start; at < 12.0f; at += speed * FRAME) {
            if (slap.update({ direction[0] * at, direction[1] * at, direction[2] * at }, TARGET, WAY, FRAME)) {
                return true;
            }
        }
        return false;
    }
}

TEST_CASE("HandSlap: a quick pass the part's way")
{
    HandSlap slap(6.0f, 0.5f);
    CHECK(sweep(slap, { 0.0f, -1.0f, 0.0f }, 100.0f));
}

TEST_CASE("HandSlap: not a slow hand, the other way or across")
{
    HandSlap slap(6.0f, 0.5f);
    CHECK_FALSE(sweep(slap, { 0.0f, -1.0f, 0.0f }, 15.0f));
    CHECK_FALSE(sweep(slap, { 0.0f, 1.0f, 0.0f }, 100.0f));
    CHECK_FALSE(sweep(slap, { 1.0f, 0.0f, 0.0f }, 100.0f));
}

TEST_CASE("HandSlap: not a hand that passes too far away, nor one that only appears")
{
    HandSlap slap(6.0f, 0.5f);
    for (int i = 0; i < 40; ++i) {
        CHECK_FALSE(slap.update({ 8.0f, 20.0f - static_cast<float>(i), 0.0f }, TARGET, WAY, 0.011f));
    }
    slap.reset();
    CHECK_FALSE(slap.update({ 0.0f, 1.0f, 0.0f }, TARGET, WAY, 0.011f));
    CHECK_FALSE(slap.update({ 0.0f, 1.0f, 0.0f }, TARGET, WAY, 0.011f));
}

TEST_CASE("HandSlap: one a swipe")
{
    HandSlap slap(6.0f, 0.5f);
    int slaps = 0;
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < 24; ++i) {
            slaps += slap.update({ 0.0f, 12.0f - static_cast<float>(i), 0.0f }, TARGET, WAY, 0.011f) ? 1 : 0;
        }
    }
    CHECK(slaps == 2);
}
