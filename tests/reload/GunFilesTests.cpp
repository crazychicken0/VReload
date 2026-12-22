#include "GunFiles.h"

#include <catch2/catch_test_macros.hpp>

using nlohmann::json;
using vreload::GunFiles;

TEST_CASE("a gun's folder is named for the gun and its mod, in any load order", "[gunfiles]")
{
    CHECK(GunFiles::folderName("Steyr AUG - A1 Preset", "CombinedArmsNV.esp", 0x0F00185B) == "Steyr AUG - A1 Preset (CombinedArmsNV 00185B)");
    CHECK(GunFiles::folderName("Steyr AUG - A1 Preset", "CombinedArmsNV.esp", 0x2200185B) == "Steyr AUG - A1 Preset (CombinedArmsNV 00185B)");
    CHECK(GunFiles::folderName("Rifle", "Light.esl", 0xFE00C801) == "Rifle (Light 801)");
}

TEST_CASE("a gun's name Windows can't take is made one it can", "[gunfiles]")
{
    CHECK(GunFiles::folderName("\"Factor\"", "Factor.esp", 0x0C001EE6) == "_Factor_ (Factor 001EE6)");
    CHECK(GunFiles::folderName("..\\..\\x", "a/b.esp", 1) == ".._.._x (a_b 000001)");
    CHECK(GunFiles::folderName("", "", 1) == "Gun (Gun 000001)");
    CHECK(GunFiles::folderName("Pistolet \xC3\xA9", "P.esp", 1) == "Pistolet __ (P 000001)");
    CHECK(GunFiles::folderName(std::string(300, 'a'), "P.esp", 1).size() < 90);
}

TEST_CASE("steps.txt says the reload in words", "[gunfiles]")
{
    const auto reload = json::parse(R"({"gun":"Rifle","plugin":"A.esp","formId":"000800","magazineReload":true,"steps":[
        {"kind":"eject","driver":"WeaponMagazine"},{"kind":"insert","driver":"WeaponMagazine"},
        {"kind":"move","driver":"WeaponBolt"},{"kind":"move","driver":"WeaponBolt","closes":true,"springs":true}]})");
    const auto text = GunFiles::describe(reload);
    CHECK(text.contains("1. The magazine release drops it out [WeaponMagazine]"));
    CHECK(text.contains("3. Move it by hand [WeaponBolt]"));
    CHECK(text.contains("4. Let go of it, and it springs back [WeaponBolt]"));
}

TEST_CASE("steps.txt says why a gun has no reload", "[gunfiles]")
{
    const auto text = GunFiles::describe(json{ { "gun", "Rifle" }, { "problem", "nothing moved" } });
    CHECK(text.contains("nothing moved"));
    CHECK_FALSE(text.contains("1."));
}

TEST_CASE("a reload put right by hand outlives a new version's rules", "[gunfiles]")
{
    CHECK(GunFiles::isCurrent(json{ { "builder", 2 } }, 2));
    CHECK_FALSE(GunFiles::isCurrent(json{ { "builder", 1 } }, 2));
    CHECK_FALSE(GunFiles::isCurrent(json::object(), 2));
    CHECK(GunFiles::isCurrent(json{ { "builder", 1 }, { "fixed", true } }, 2));
}
