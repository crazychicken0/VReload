#include "Config.h"

#include "core/common/MatrixUtils.h"

namespace
{
    const char* DEFAULT_SECTION = Version::PROJECT.data();
    constexpr auto POUCH_SECTION = "VReload_Pouch";
    constexpr auto MAG_WELL_SECTION = "VReload_MagWell";

    /**
     * The ammo pouch's defaults: a zone on the off-side hip joint of the player's body (FRIK's), turned with the pelvis,
     * where the offhand squeezes grip; drawn while tuning. ManualReload moves the node it is measured from there.
     */
    game::WandActivationConfig pouchDefaults()
    {
        auto zone = common::MatrixUtils::getTransform(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
        zone.scale = 24.0f;
        // in power armor the body is larger and the hand meets the pouch further out: a larger zone
        auto zonePA = zone;
        zonePA.scale = 32.0f;
        // forward and down from the hip joint, where the hand reaches in the suit's larger body
        zonePA.translate = RE::NiPoint3(-3.0f, 20.0f, -5.0f);
        return {
            .zone = zone,
            .zonePA = zonePA,
            .primary = { .hand = input::Hand::Offhand, .type = input::ActivationType::Press, .button = vr::k_EButton_Grip, .suppress = true },
            .primaryHaptic = input::HapticPattern::DoubleClick,
            .showSphere = game::ActivationSphereVisibility::Always,
        };
    }

    /**
     * The mag well's defaults: a zone just under the weapon's grip, measured from the weapon node, that the offhand
     * holding a magazine reaches into; drawn while a magazine is in the hand.
     */
    game::WandActivationConfig magWellDefaults()
    {
        auto zone = common::MatrixUtils::getTransform(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
        zone.scale = 14.0f;
        return {
            .zone = zone,
            .primary = input::DISABLED_BINDING,
            .entryHaptic = std::nullopt,
            .showSphere = game::ActivationSphereVisibility::Always,
        };
    }
}

namespace vreload
{
    void Config::loadConfigInternal(const toml::table& config)
    {
        // value_or gives the default for a key that is missing or of another type
        ammoLogEnabled = config[DEFAULT_SECTION]["bAmmoLogEnabled"].value_or(true);
        ammoLogIntervalSec = config[DEFAULT_SECTION]["fAmmoLogIntervalSec"].value_or(0.0f);

        logGunState = config[DEFAULT_SECTION]["bLogGunState"].value_or(true);
        vetoVanillaReload = config[DEFAULT_SECTION]["bVetoVanillaReload"].value_or(false);
        emptyMagBinding = getInputBindingValue(config, DEFAULT_SECTION, "kEmptyMagBinding", input::DISABLED_BINDING);
        fillMagBinding = getInputBindingValue(config, DEFAULT_SECTION, "kFillMagBinding", input::DISABLED_BINDING);

        manualReload = config[DEFAULT_SECTION]["bManualReload"].value_or(true);
        recordHoldsForAllGuns = config[DEFAULT_SECTION]["bRecordHoldsForAllGuns"].value_or(false);
        triggerPull = config[DEFAULT_SECTION]["bTriggerPull"].value_or(false);
        fullPull = config[DEFAULT_SECTION]["fFullPull"].value_or(0.9f);
        hairTriggerPull = config[DEFAULT_SECTION]["fHairTriggerPull"].value_or(0.5f);
        showHints = config[DEFAULT_SECTION]["bShowHints"].value_or(true);
        const auto colorText = config[DEFAULT_SECTION]["sHintColor"].value_or(std::string("green"));
        const auto color = parseHintColor(colorText);
        if (!color) {
            logger::warn("Config: sHintColor '{}' is neither a color's name nor \"#RRGGBB\"; the default is used", colorText);
        }
        hintColor = color.value_or(DEFAULT_HINT_COLOR);
        manualBolt = config[DEFAULT_SECTION]["bManualBolt"].value_or(true);
        cockRevolvers = config[DEFAULT_SECTION]["bCockRevolvers"].value_or(true);
        magFlick = config[DEFAULT_SECTION]["bMagFlick"].value_or(true);
        ignoreMagazineTable = config["Debug"]["bIgnoreMagazineTable"].value_or(false);
        loadEachRound = config[DEFAULT_SECTION]["bLoadEachRound"].value_or(true);
        learnReloads = config[DEFAULT_SECTION]["bLearnReloads"].value_or(true);
        moddedGunsExplained = config[DEFAULT_SECTION]["bModdedGunsExplained"].value_or(false);
        alignGuns = config[DEFAULT_SECTION]["bAlignGuns"].value_or(true);
        cockHammerBinding = getInputBindingValue(config, DEFAULT_SECTION, "kCockHammerBinding", DEFAULT_COCK_HAMMER_BINDING);
        rackWhenEmpty = config[DEFAULT_SECTION]["bRackWhenEmpty"].value_or(true);
        _installerChoices = config[DEFAULT_SECTION]["sInstallerChoices"].value_or(std::string());
        rockReloadButton = config[DEFAULT_SECTION]["bRockReloadButton"].value_or(true);
        testAllGuns = config[DEFAULT_SECTION]["bTestAllGuns"].value_or(false);
        testModdedGuns = config[DEFAULT_SECTION]["bTestModdedGuns"].value_or(false);
        testGunNumber = config[DEFAULT_SECTION]["iTestGunNumber"].value_or(1);
        nextTestGunBinding = getInputBindingValue(config, DEFAULT_SECTION, "kNextTestGunBinding", DEFAULT_NEXT_TEST_GUN_BINDING);
        recordHoldsPlugin = config[DEFAULT_SECTION]["sRecordHoldsPlugin"].value_or(std::string());
        autoLoadLastSave = config[DEFAULT_SECTION]["bAutoLoadLastSave"].value_or(false);
        scriptedReloads = config[DEFAULT_SECTION]["bScriptedReloads"].value_or(true);
        scriptedReloadsForMagazines = config[DEFAULT_SECTION]["bScriptedReloadsForMagazines"].value_or(false);
        flickSpeed = config[DEFAULT_SECTION]["fFlickSpeed"].value_or(400.0f);
        magReleaseBinding = getInputBindingValue(config, DEFAULT_SECTION, "kMagReleaseBinding", DEFAULT_MAG_RELEASE_BINDING);
        pouch = loadWandActivationConfig(config, POUCH_SECTION, pouchDefaults());
        pouchHipOutward = config[POUCH_SECTION]["fHipOutward"].value_or(9.0f);
        pouchHipOutwardPA = config[POUCH_SECTION]["fHipOutwardPA"].value_or(20.0f);
        magWell = loadWandActivationConfig(config, MAG_WELL_SECTION, magWellDefaults());
        magWellSetBinding = getInputBindingValue(config, DEFAULT_SECTION, "kMagWellSetBinding", DEFAULT_MAG_WELL_SET_BINDING);

        // each "x, y, z" string under [VReload_MagWells]; one that doesn't parse is skipped
        magWellOverrides.clear();
        if (const auto* wells = config[MAG_WELLS_SECTION].as_table()) {
            for (const auto& [key, value] : *wells) {
                const auto text = value.value<std::string>();
                RE::NiPoint3 offset;
                if (text && std::sscanf(text->c_str(), "%f , %f , %f", &offset.x, &offset.y, &offset.z) == 3) {
                    magWellOverrides[std::string(key.str())] = offset;
                } else {
                    logger::warn("Config: [{}] {} is not \"x, y, z\"; skipped", MAG_WELLS_SECTION, key.str());
                }
            }
        }

        magHolds.clear();
        if (const auto* holds = config[MAG_HOLDS_SECTION].as_table()) {
            for (const auto& [key, value] : *holds) {
                const auto text = value.value<std::string>();
                float v[12];
                if (text && std::sscanf(text->c_str(),
                                "%f , %f , %f , %f , %f , %f , %f , %f , %f , %f , %f , %f",
                                &v[0],
                                &v[1],
                                &v[2],
                                &v[3],
                                &v[4],
                                &v[5],
                                &v[6],
                                &v[7],
                                &v[8],
                                &v[9],
                                &v[10],
                                &v[11]) == 12) {
                    magHolds[std::string(key.str())] = common::MatrixUtils::getTransform(v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9], v[10], v[11], 1.0f);
                } else {
                    logger::warn("Config: [{}] {} is not \"x, y, z\" and a rotation's 9 numbers; skipped", MAG_HOLDS_SECTION, key.str());
                }
            }
        }
    }

    void Config::applyInstallerChoices(const std::filesystem::path& folder)
    {
        std::vector<std::filesystem::path> files;
        std::error_code error;
        for (const auto& entry : std::filesystem::directory_iterator(folder, error)) {
            if (entry.is_regular_file() && entry.path().extension() == ".toml") {
                files.push_back(entry.path());
            }
        }
        if (files.empty()) {
            // installed without the installer
            return;
        }
        std::ranges::sort(files);

        std::string choices;
        std::vector<config::ConfigEntry> changed;
        for (const auto& file : files) {
            std::ifstream stream(file);
            const std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
            const auto parsed = common::parseToml(text, file.filename().string());
            if (!parsed) {
                logger::warn("Installer choices: {}", parsed.error());
                continue;
            }
            const auto* section = (*parsed)[DEFAULT_SECTION].as_table();
            if (!section) {
                continue;
            }
            for (const auto& [key, node] : *section) {
                std::optional<config::ConfigValue> value;
                std::string shown;
                if (const auto flag = node.value_exact<bool>()) {
                    value = *flag;
                    shown = *flag ? "true" : "false";
                } else if (const auto string = node.value_exact<std::string>()) {
                    value = *string;
                    shown = *string;
                } else if (const auto number = node.value_exact<double>()) {
                    value = static_cast<float>(*number);
                    shown = std::format("{}", *number);
                } else {
                    continue;
                }
                const auto choice = std::format("{}={};", key.str(), shown);
                choices += choice;
                if (!(";" + _installerChoices).contains(";" + choice)) {
                    changed.push_back({ DEFAULT_SECTION, std::string(key.str()), *value });
                }
            }
        }
        if (changed.empty()) {
            return;
        }
        logger::info("Installer choices: {} applied ({})", changed.size(), choices);
        changed.push_back({ DEFAULT_SECTION, "sInstallerChoices", choices });
        saveConfigValues(changed);
        reload();
    }

    void Config::saveMagHold(const std::string& magazineKey, const RE::NiTransform& hold)
    {
        magHolds[magazineKey] = hold;
        const auto& r = hold.rotate.entry;
        saveConfigValue(MAG_HOLDS_SECTION,
            magazineKey.c_str(),
            std::format("{:.3f}, {:.3f}, {:.3f}, {:.4f}, {:.4f}, {:.4f}, {:.4f}, {:.4f}, {:.4f}, {:.4f}, {:.4f}, {:.4f}",
                hold.translate.x,
                hold.translate.y,
                hold.translate.z,
                // column by column, the order MatrixUtils::getTransform reads them in
                r[0].x,
                r[1].x,
                r[2].x,
                r[0].y,
                r[1].y,
                r[2].y,
                r[0].z,
                r[1].z,
                r[2].z));
    }

    void Config::saveModdedGunsExplained()
    {
        moddedGunsExplained = true;
        saveConfigValue(DEFAULT_SECTION, "bModdedGunsExplained", true);
    }

    void Config::saveMagWellOverride(const std::string& weaponKey, const RE::NiPoint3& offset)
    {
        magWellOverrides[weaponKey] = offset;
        saveConfigValue(MAG_WELLS_SECTION, weaponKey.c_str(), std::format("{:.2f}, {:.2f}, {:.2f}", offset.x, offset.y, offset.z));
    }
}
