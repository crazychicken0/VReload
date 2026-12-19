#include <catch2/catch_test_macros.hpp>

#include "HintColor.h"

using vreload::HintColor;
using vreload::parseHintColor;

TEST_CASE("HintColor: a name or #RRGGBB, nothing else")
{
    CHECK(parseHintColor("green") == vreload::DEFAULT_HINT_COLOR);
    CHECK(parseHintColor("amber").has_value());
    CHECK(parseHintColor("#1aFF80") == HintColor{ 26, 255, 128 });
    CHECK(parseHintColor("#000000") == HintColor{ 0, 0, 0 });
    CHECK_FALSE(parseHintColor("").has_value());
    CHECK_FALSE(parseHintColor("#12345").has_value());
    CHECK_FALSE(parseHintColor("#12345g").has_value());
    CHECK_FALSE(parseHintColor("teal").has_value());
}
