#include "LeverPush.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using Catch::Approx;
using vreload::LeverPush;

TEST_CASE("VReload: reload: LeverPush: opens as the gun hand pushes, closes as it comes back")
{
    LeverPush lever;
    CHECK(lever.update(30.0f, false) == 0.0f);
    CHECK(lever.update(29.5f, false) == 0.0f); // sway
    CHECK(lever.update(26.5f, false) == Approx(0.5f));
    CHECK(lever.ahead(26.5f) == Approx(3.5f));
    CHECK(lever.update(23.0f, false) == 1.0f);
    CHECK(lever.update(23.0f, true) == 0.0f);
    CHECK(lever.update(22.0f, true) == 0.0f); // pushed on: still open
    CHECK(lever.update(24.4f, true) == Approx(0.5f)); // pushed 8, but a throw back closes it
    CHECK(lever.update(28.5f, true) == 1.0f); // a little short of where it began
}

TEST_CASE("VReload: reload: LeverPush: the arms stretched first don't count as a pull")
{
    LeverPush lever;
    lever.update(25.0f, false);
    CHECK(lever.update(32.0f, false) == 0.0f);
    CHECK(lever.update(25.9f, false) == 1.0f);
}

TEST_CASE("VReload: reload: LeverPush: pushed far in, it closes after a throw back")
{
    LeverPush lever;
    lever.update(40.0f, false);
    CHECK(lever.update(15.0f, false) == 1.0f);
    CHECK(lever.update(15.0f, true) == 0.0f);
    CHECK(lever.update(20.0f, true) == 1.0f);
}

TEST_CASE("VReload: reload: LeverPush: held open again, it closes from there")
{
    LeverPush lever;
    lever.update(30.0f, false);
    lever.update(22.0f, true);
    lever.holdOpen(28.0f);
    CHECK(lever.update(28.0f, true) == 0.0f);
    CHECK(lever.update(33.0f, true) == 1.0f);
}

TEST_CASE("VReload: reload: LeverPush: a new hold starts from where the hands are")
{
    LeverPush lever;
    lever.update(30.0f, false);
    lever.reset();
    CHECK(lever.ahead(20.0f) == 0.0f);
    CHECK(lever.update(20.0f, false) == 0.0f);
}
