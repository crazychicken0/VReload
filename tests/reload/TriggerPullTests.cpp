#include <catch2/catch_test_macros.hpp>

#include "TriggerPull.h"

using vreload::TriggerPull;

TEST_CASE("TriggerPull: counts from its point, once")
{
    TriggerPull pull;
    CHECK_FALSE(pull.update(0.5f, 0.9f));
    CHECK_FALSE(pull.justPulled());
    CHECK(pull.update(0.9f, 0.9f));
    CHECK(pull.justPulled());
    CHECK(pull.update(1.0f, 0.9f));
    CHECK_FALSE(pull.justPulled());
}

TEST_CASE("TriggerPull: held a little below the point, let go further down")
{
    TriggerPull pull;
    CHECK(pull.update(0.95f, 0.9f));
    CHECK(pull.update(0.85f, 0.9f));
    CHECK_FALSE(pull.update(0.8f, 0.9f));
    // not again until the point is reached
    CHECK_FALSE(pull.update(0.85f, 0.9f));
    CHECK(pull.update(0.92f, 0.9f));
    CHECK(pull.justPulled());
}

TEST_CASE("TriggerPull: a hair trigger's quarter pull is let go of before the trigger is at rest")
{
    TriggerPull pull;
    CHECK(pull.update(0.3f, 0.25f));
    CHECK(pull.update(0.18f, 0.25f));
    CHECK_FALSE(pull.update(0.1f, 0.25f));
}

TEST_CASE("TriggerPull: a point out of range still needs a pull, and can be reached")
{
    TriggerPull pull;
    CHECK_FALSE(pull.update(0.0f, 0.0f));
    CHECK(pull.update(1.0f, 2.0f));
}

TEST_CASE("TriggerPull: reset forgets the pull")
{
    TriggerPull pull;
    CHECK(pull.update(1.0f, 0.9f));
    pull.reset();
    CHECK_FALSE(pull.update(0.85f, 0.9f));
}
