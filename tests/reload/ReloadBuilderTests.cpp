#include "ReloadBuilder.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <functional>
#include <map>
#include <sstream>
#include <vector>

using nlohmann::json;
using vreload::ReloadBuilder;

namespace
{
    constexpr float SECONDS = 4.0f;

    // a part's place at a time: moved by, and turned about its x axis (degrees)
    struct Place
    {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        float turn = 0.0f;
        bool hidden = false;
    };

    using Motion = std::function<Place(float)>;

    // 0 before a, 1 after b, straight between
    float ramp(const float t, const float a, const float b)
    {
        return t <= a ? 0.0f : t >= b ? 1.0f : (t - a) / (b - a);
    }

    // a reload as ReloadRecorder writes it, 60 frames a second
    std::string recording(const std::map<std::string, Motion>& parts, const std::map<int, std::string>& sounds = {}, const std::string& end = "refilled",
        const std::string& magazine = "mag_01")
    {
        json header{ { "gun", "Test Gun" },
            { "formId", "0C001EE6" },
            { "plugin", "Test.esp" },
            { "ammo", "5.56" },
            { "capacity", 30 },
            { "magazine", magazine },
            { "tree", json::array({ json::array({ "Weapon", "", 0, 0, 0, 30 }) }) } };
        for (const auto& [name, motion] : parts) {
            header["tree"].push_back({ name, "Weapon", 0.0, 6.0, 0.0, 5.0 });
        }
        std::ostringstream out;
        out << header.dump() << "\n";
        for (int f = 0; f <= static_cast<int>(SECONDS * 60); ++f) {
            const float t = static_cast<float>(f) / 60.0f;
            json nodes;
            for (const auto& [name, motion] : parts) {
                const auto p = motion(t);
                const float r = p.turn * 3.14159265f / 180.0f;
                nodes[name] = { { "t", { p.x, p.y, p.z, 1, 0, 0, 0, std::cos(r), std::sin(r), 0, -std::sin(r), std::cos(r) } }, { "h", p.hidden ? 1 : 0 } };
            }
            json line{ { "f", f }, { "ms", f * 1000 / 60 }, { "ammo", t > 2.5f ? 30 : 0 }, { "n", nodes } };
            if (const auto sound = sounds.find(f); sound != sounds.end()) {
                line["ev"] = { "SoundPlay|" + sound->second };
            }
            out << line.dump() << "\n";
        }
        out << json{ { "end", end }, { "frames", 1 } }.dump() << "\n";
        return out.str();
    }

    ReloadBuilder::Result build(const std::string& text)
    {
        std::istringstream in(text);
        return ReloadBuilder::build(in);
    }

    std::vector<std::string> steps(const json& script)
    {
        std::vector<std::string> out;
        for (const auto& s : script.at("steps")) {
            out.push_back(s.at("kind").get<std::string>() + ":" + s.at("driver").get<std::string>() + (s.value("closes", false) ? " closes" : "") +
                          (s.value("springs", false) ? " springs" : "") + (s.value("opens", false) ? " opens" : ""));
        }
        return out;
    }

    // down out of the gun from 0.5 s to 1 s, back up from 1.5 s to 2 s
    Place magazine(const float t)
    {
        return { .y = 10.0f, .z = -30.0f * (ramp(t, 0.5f, 1.0f) - ramp(t, 1.5f, 2.0f)) };
    }
}

TEST_CASE("a magazine gun: the magazine out and in, then its bolt, which a spring closes", "[builder]")
{
    const auto bolt = [](const float t) {
        return Place{ .y = 5.0f - 6.0f * (ramp(t, 2.5f, 2.8f) - ramp(t, 2.8f, 2.95f)), .z = 3.0f };
    };
    const auto result = build(recording({ { "WeaponMagazine", magazine }, { "WeaponBolt", bolt } }, { { 35, "GunMagout" }, { 119, "GunMagIn" }, { 155, "GunBoltOpen" } }));
    REQUIRE(result.script);
    const auto& script = *result.script;
    CHECK(steps(script) == std::vector<std::string>{ "eject:WeaponMagazine", "insert:WeaponMagazine", "move:WeaponBolt", "move:WeaponBolt closes springs" });
    CHECK(script.at("plugin") == "Test.esp");
    CHECK(script.at("formId") == "001EE6");
    CHECK(script.at("magazineReload") == true);
    // a mod writes its sounds' names in any case
    CHECK(script.at("steps")[0].at("sounds")[0].at("sound") == "GunMagout");
    CHECK(script.at("steps")[1].at("sounds")[0].at("sound") == "GunMagIn");
    // the way in: straight down out of the gun
    const auto& slide = script.at("holds").at("magazine").at("slide");
    CHECK(slide.at("out")[2].get<float>() == Catch::Approx(-1.0f));
    CHECK(slide.at("length").get<float>() > 9.0f);
}

TEST_CASE("a magazine VReload can't show is changed step by step", "[builder]")
{
    const auto result = build(recording({ { "WeaponMagazine", magazine } }, {}, "refilled", ""));
    REQUIRE(result.script);
    CHECK_FALSE(result.script->contains("magazineReload"));
    CHECK(steps(*result.script) == std::vector<std::string>{ "eject:WeaponMagazine", "insert:WeaponMagazine" });
}

TEST_CASE("a sight that jumps about isn't a step, a latch that opens first and closes last is", "[builder]")
{
    const auto latch = [](const float t) {
        return Place{ .x = 2.0f, .turn = 70.0f * (ramp(t, 0.3f, 0.45f) - ramp(t, 2.6f, 2.75f)) };
    };
    const auto result = build(recording({ { "WeaponMagazine", magazine }, { "WeaponExtra1", latch }, { "WeaponOptics1", magazine } }));
    REQUIRE(result.script);
    CHECK(steps(*result.script) == std::vector<std::string>{ "move:WeaponExtra1", "eject:WeaponMagazine", "insert:WeaponMagazine", "move:WeaponExtra1 closes" });
}

// the guns below are Combined Arms' and the Service Rifle, as they were recorded
TEST_CASE("a magazine swapped so fast that it jumps is still one", "[builder]")
{
    const auto swapped = [](const float t) {
        // out to 25 units, then the new one at once on the other side
        return t < 0.8f ? Place{ .y = 10.0f, .z = -25.0f * ramp(t, 0.5f, 0.75f) } : Place{ .x = -20.0f * (1.0f - ramp(t, 0.8f, 1.5f)), .y = 10.0f };
    };
    const auto result = build(recording({ { "WeaponMagazine", swapped } }, { { 30, "WPNKrebsMagout" } }));
    REQUIRE(result.script);
    CHECK(steps(*result.script) == std::vector<std::string>{ "eject:WeaponMagazine", "insert:WeaponMagazine" });
    CHECK(result.script->value("magazineReload", false));
}

TEST_CASE("a pistol's magazine leaves by less, the new one a part of its own shown for a while", "[builder]")
{
    const auto old = [](const float t) {
        return t < 2.0f ? Place{ .y = -1.0f, .z = -18.0f * ramp(t, 1.2f, 1.6f), .hidden = t > 1.95f } : Place{ .y = -1.0f };
    };
    const auto fresh = [](const float t) {
        return Place{ .y = -1.0f, .z = -16.0f * (1.0f - ramp(t, 0.5f, 1.9f) + ramp(t, 2.0f, 2.3f)), .hidden = t < 0.4f || t > 1.95f };
    };
    const auto slide = [](const float t) {
        return Place{ .y = 4.0f - 4.8f * (ramp(t, 2.6f, 2.8f) - ramp(t, 2.8f, 2.95f)), .z = 4.0f };
    };
    const auto result = build(recording({ { "WeaponMagazine", old }, { "WeaponExtra2", fresh }, { "WeaponBolt", slide } }, { { 72, "WPNDeagleMagOut" } }));
    REQUIRE(result.script);
    CHECK(steps(*result.script) == std::vector<std::string>{ "eject:WeaponMagazine", "insert:WeaponMagazine", "move:WeaponBolt", "move:WeaponBolt closes springs" });
    CHECK(result.script->value("magazineReload", false));
    // put back out of sight: its line is the one it left along
    CHECK(result.script->at("holds").at("magazine").at("slide").at("out")[2].get<float>() == Catch::Approx(-1.0f));
}

TEST_CASE("a clip laid on top of the gun and pushed down goes in from above", "[builder]")
{
    // thrown out sideways out of sight, brought back from the side to above the gun, then down
    const auto clip = [](const float t) {
        const float away = ramp(t, 0.9f, 1.2f) - ramp(t, 1.3f, 1.7f);
        return Place{ .x = 24.0f * away, .z = 5.0f * (ramp(t, 1.2f, 1.25f) - ramp(t, 2.2f, 2.4f)), .hidden = t > 0.4f && t < 1.28f };
    };
    const auto result = build(recording({ { "WeaponMagazine", clip } }));
    REQUIRE(result.script);
    const auto& slide = result.script->at("holds").at("magazine").at("slide");
    CHECK(slide.at("out")[2].get<float>() > 0.9f);
    CHECK(slide.at("length").get<float>() == Catch::Approx(5.0f).margin(1.5f));
}

TEST_CASE("a magazine on a child of the magazine's part", "[builder]")
{
    const auto bolt = [](const float t) {
        return Place{ .y = 9.0f * (ramp(t, 3.0f, 3.1f) - ramp(t, 0.2f, 0.35f)) };
    };
    const auto result = build(recording({ { "WeaponMagazineChild1", magazine }, { "WeaponBolt", bolt } }, { { 31, "WPNRifleAUG9mmMagOut" } }));
    REQUIRE(result.script);
    CHECK(steps(*result.script) == std::vector<std::string>{ "move:WeaponBolt", "eject:WeaponMagazineChild1", "insert:WeaponMagazineChild1", "move:WeaponBolt closes springs" });
    // the hand locks the bolt back first, and the magazine drops after it
    CHECK_FALSE(result.script->contains("magazineReload"));

    const auto alone = build(recording({ { "WeaponMagazineChild1", magazine } }, { { 31, "WPNRifleAUG9mmMagOut" } }));
    REQUIRE(alone.script);
    CHECK(alone.script->value("magazineReload", false));
    CHECK(alone.script->contains("holds"));
}

TEST_CASE("a bolt under another name is told by how it moves", "[builder]")
{
    const auto bolt = [](const float t) {
        return Place{ .y = 5.7f * (ramp(t, 2.5f, 2.65f) - ramp(t, 0.1f, 0.3f)) };
    };
    // slides as far, but across the gun: a latch
    const auto cover = [](const float t) {
        return Place{ .x = 5.8f * (ramp(t, 0.1f, 0.3f) - ramp(t, 2.8f, 2.95f)) };
    };
    const auto result = build(recording({ { "WeaponMagazine", magazine }, { "WeaponExtra2", bolt }, { "WeaponExtra3", cover } }));
    REQUIRE(result.script);
    CHECK(steps(*result.script) == std::vector<std::string>{ "move:WeaponExtra2",
                                       "move:WeaponExtra3",
                                       "eject:WeaponMagazine",
                                       "insert:WeaponMagazine",
                                       "move:WeaponExtra2 closes springs",
                                       "move:WeaponExtra3 closes" });
    // back from the start: the gun is empty, no one pulled it
    CHECK(result.script->value("magazineReload", false));
    for (const auto& s : result.script->at("steps")) {
        CHECK(s.value("cycles", false) == (s.at("driver") == "WeaponExtra2"));
    }
}

TEST_CASE("shells brought one after another are loaded one at a time, the pump worked after them", "[builder]")
{
    // four trips of 0.6 s: up from below, then forward into the tube, out of sight on its way back
    const auto shell = [](const float t) {
        const float trip = std::fmod(t - 0.3f, 0.6f);
        if (t < 0.3f || t >= 2.7f) {
            return Place{ .y = 20.0f };
        }
        return Place{ .y = 12.0f + 8.0f * ramp(trip, 0.4f, 0.5f), .z = -25.0f * (1.0f - ramp(trip, 0.1f, 0.35f)), .hidden = trip < 0.1f || trip > 0.5f };
    };
    const auto flap = [](const float t) {
        const float trip = std::fmod(t, 0.6f);
        return Place{ .y = 10.0f, .z = t < 0.3f || t >= 2.7f ? 0.0f : 4.0f * (ramp(trip, 0.1f, 0.2f) - ramp(trip, 0.3f, 0.4f)) };
    };
    const auto pump = [](const float t) {
        return Place{ .y = 30.0f - 8.0f * (ramp(t, 3.0f, 3.2f) - ramp(t, 3.3f, 3.5f)) };
    };
    const auto result = build(recording({ { "WeaponMagazine", shell }, { "WeaponExtra1", flap }, { "WeaponExtra2", pump } }));
    REQUIRE(result.script);
    const auto& script = *result.script;
    CHECK(steps(script) == std::vector<std::string>{ "insert:", "move:WeaponExtra2", "move:WeaponExtra2 closes" });
    CHECK_FALSE(script.contains("magazineReload"));
    const auto& load = script.at("steps")[0];
    CHECK(load.at("each") == true);
    CHECK(load.at("round") == "WeaponMagazine");
    // at the port, where it stops before it's pushed forward (the part's middle is 6 ahead of it)
    CHECK(load.at("path")[0][1].get<float>() == Catch::Approx(18.0f).margin(1.0f));
    CHECK(script.at("steps")[1].at("cycles") == true);
}

TEST_CASE("a flap that shells put in fast never let rest is no step", "[builder]")
{
    const auto shell = [](const float t) {
        const float trip = std::fmod(t - 0.3f, 0.6f);
        if (t < 0.3f || t >= 2.7f) {
            return Place{ .y = 20.0f };
        }
        return Place{ .y = 12.0f + 8.0f * ramp(trip, 0.4f, 0.5f), .z = -25.0f * (1.0f - ramp(trip, 0.1f, 0.35f)), .hidden = trip < 0.1f || trip > 0.5f };
    };
    // on the move from the first shell until it falls shut after the last
    const auto flap = [](const float t) {
        const float trip = std::fmod(t, 0.6f) / 0.6f;
        const float swing = t < 0.4f ? 0.0f : t < 2.7f ? 1.0f + 3.0f * std::abs(2.0f * trip - 1.0f) : 2.5f * (1.0f - ramp(t, 2.7f, 2.9f));
        return Place{ .y = 10.0f, .z = swing };
    };
    const auto pump = [](const float t) {
        return Place{ .y = 30.0f - 8.0f * (ramp(t, 3.1f, 3.2f) - ramp(t, 3.3f, 3.5f)) };
    };
    const auto result = build(recording({ { "WeaponMagazine", shell }, { "WeaponExtra1", flap }, { "WeaponBolt", pump } }));
    REQUIRE(result.script);
    CHECK(steps(*result.script) == std::vector<std::string>{ "insert:", "move:WeaponBolt", "move:WeaponBolt closes springs" });
}

TEST_CASE("the pump opened and shut before the shells: one goes straight into the chamber", "[builder]")
{
    const auto shell = [](const float t) {
        const float start = t < 1.6f ? 0.6f : t < 2.6f ? 2.0f : 2.6f;
        const float trip = t - start;
        const bool brought = (t >= 0.6f && t < 1.2f) || (t >= 2.0f && t < 3.2f);
        if (!brought) {
            return Place{ .y = 20.0f, .hidden = t > 0.4f && t < 3.4f };
        }
        return Place{ .y = 12.0f + 8.0f * ramp(trip, 0.4f, 0.5f), .z = -25.0f * (1.0f - ramp(trip, 0.1f, 0.35f)), .hidden = trip < 0.1f || trip > 0.5f };
    };
    const auto pump = [](const float t) {
        return Place{ .y = 30.0f - 8.0f * (ramp(t, 0.3f, 0.45f) - ramp(t, 1.4f, 1.55f)) };
    };
    const auto result = build(recording({ { "WeaponMagazineChild1", shell }, { "WeaponBolt", pump } }));
    REQUIRE(result.script);
    const auto& script = *result.script;
    CHECK(steps(script) == std::vector<std::string>{ "move:WeaponBolt", "insert:", "move:WeaponBolt closes", "insert:" });
    CHECK_FALSE(script.at("steps")[1].value("each", false));
    CHECK(script.at("steps")[3].at("each") == true);
}

TEST_CASE("a handful of shells, a part each, are loaded one at a time", "[builder]")
{
    // all in the hand from 0.5 s, each pushed in on its own and gone there
    const auto shell = [](const float in) {
        return [in](const float t) {
            return Place{ .y = 12.0f + 8.0f * ramp(t, in - 0.1f, in), .z = -25.0f * (1.0f - ramp(t, in - 0.4f, in - 0.15f)), .hidden = t < 0.5f || t > in };
        };
    };
    const auto pump = [](const float t) {
        return Place{ .y = 30.0f - 8.0f * (ramp(t, 3.0f, 3.2f) - ramp(t, 3.3f, 3.5f)) };
    };
    const auto result =
        build(recording({ { "WeaponMagazineChild3", shell(2.4f) }, { "WeaponMagazineChild4", shell(1.8f) }, { "WeaponMagazineChild5", shell(1.2f) }, { "WeaponBolt", pump } }));
    REQUIRE(result.script);
    const auto& script = *result.script;
    CHECK(steps(script) == std::vector<std::string>{ "insert:", "move:WeaponBolt", "move:WeaponBolt closes springs" });
    CHECK_FALSE(script.contains("magazineReload"));
    CHECK(script.at("steps")[0].at("each") == true);
    CHECK(script.at("steps")[0].at("round") == "WeaponMagazineChild5");

    // gone at one moment: a magazine and what is in it
    const auto whole = build(recording({ { "WeaponMagazineChild3", shell(1.8f) }, { "WeaponMagazineChild4", shell(1.8f) }, { "WeaponBolt", pump } }));
    if (whole.script) {
        for (const auto& s : whole.script->at("steps")) {
            CHECK_FALSE(s.value("each", false));
        }
    }
}

TEST_CASE("parts the hand moves together are one step", "[builder]")
{
    const auto slides = [](const float reach) {
        return [reach](const float t) {
            return Place{ .y = reach * (ramp(t, 2.6f, 2.75f) - ramp(t, 0.1f, 0.3f)) };
        };
    };
    const auto result = build(recording({ { "WeaponMagazine", magazine }, { "WeaponBolt", slides(6.0f) }, { "WeaponExtra1", slides(8.0f) } }));
    REQUIRE(result.script);
    CHECK(steps(*result.script) == std::vector<std::string>{ "move:WeaponBolt", "eject:WeaponMagazine", "insert:WeaponMagazine", "move:WeaponBolt closes springs" });
}

TEST_CASE("a handle that unfolds a little before it pulls the bolt is one step with it", "[builder]")
{
    const auto bolt = [](const float t) {
        return Place{ .y = 7.0f * (ramp(t, 2.75f, 3.1f) - ramp(t, 0.1f, 0.3f)) };
    };
    const auto handle = [](const float t) {
        return Place{ .y = 7.0f * (ramp(t, 2.6f, 3.2f) - ramp(t, 0.1f, 0.3f)), .turn = 80.0f * (ramp(t, 0.1f, 0.3f) - ramp(t, 2.6f, 3.2f)) };
    };
    const auto result = build(recording({ { "WeaponMagazine", magazine }, { "WeaponBolt", bolt }, { "WeaponExtra1", handle } }));
    REQUIRE(result.script);
    CHECK(steps(*result.script) == std::vector<std::string>{ "move:WeaponBolt", "eject:WeaponMagazine", "insert:WeaponMagazine", "move:WeaponBolt closes springs" });
    CHECK(result.script->value("magazineReload", false));
}

TEST_CASE("a cover that swings open before the belt comes out is worked first", "[builder]")
{
    const auto cover = [](const float t) {
        return Place{ .y = 5.0f, .z = 4.0f, .turn = 80.0f * (ramp(t, 0.15f, 0.35f) - ramp(t, 2.6f, 2.8f)) };
    };
    const auto result = build(recording({ { "WeaponMagazine", magazine }, { "WeaponExtra2", cover } }));
    REQUIRE(result.script);
    CHECK(steps(*result.script).front() == "move:WeaponExtra2");
    CHECK_FALSE(result.script->contains("magazineReload"));
}

TEST_CASE("a cylinder swings open, is loaded and closes", "[builder]")
{
    const auto cylinder = [](const float t) {
        return Place{ .turn = 80.0f * (ramp(t, 0.5f, 0.8f) - ramp(t, 2.4f, 2.6f)) };
    };
    const auto result = build(recording({ { "WeaponMagazine", cylinder } }));
    REQUIRE(result.script);
    CHECK(steps(*result.script) == std::vector<std::string>{ "move:WeaponMagazine opens", "insert:", "move:WeaponMagazine closes" });
    CHECK_FALSE(result.script->contains("magazineReload"));
}

TEST_CASE("a reload that can't be made into a script says why", "[builder]")
{
    CHECK_FALSE(build("").script);
    CHECK_FALSE(build("not json\n").script);
    CHECK(build(recording({ { "WeaponMagazine", magazine } }, {}, "stopped")).problem == "the reload didn't finish");
    const auto still = build(recording({ { "WeaponBolt", [](float) {
                                              return Place{ .y = 5.0f };
                                          } } }));
    CHECK_FALSE(still.script);
    CHECK_FALSE(still.problem.empty());
}
