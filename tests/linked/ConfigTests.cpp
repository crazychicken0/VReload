#include <catch2/catch_test_macros.hpp>

#include "Config.h"
#include "core/common/CommonUtils.h"

// The mod's config as it ships: data/config/VReload.toml, embedded in this executable as in the mod's DLL.

TEST_CASE("Config: the shipped config loads with its values")
{
    vreload::Config config;

    // the embedded default alone, with no file in the user's Documents read or written
    config.loadEmbeddedDefaultOnly();

    CHECK(config.ammoLogEnabled);
    CHECK(f4cf::common::fEqual(config.ammoLogIntervalSec, 0.0f));
    CHECK(config.rockReloadButton);
    CHECK(config.hintColor == vreload::DEFAULT_HINT_COLOR);
    CHECK(config.manualBolt);
    CHECK(config.cockRevolvers);
    CHECK(config.cockHammerBinding == vreload::Config::DEFAULT_COCK_HAMMER_BINDING);
    CHECK(config.rackWhenEmpty);
    CHECK(config.alignGuns);
    CHECK(config.learnReloads);
    CHECK_FALSE(config.triggerPull);
    CHECK(f4cf::common::fEqual(config.fullPull, 0.9f));
    CHECK(f4cf::common::fEqual(config.hairTriggerPull, 0.5f));
}
