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
        ammoLogIntervalSec = config[DEFAULT_SECTION]["fAmmoLogIntervalSec"].value_or(1.0f);

        logGunState = config[DEFAULT_SECTION]["bLogGunState"].value_or(true);
        vetoVanillaReload = config[DEFAULT_SECTION]["bVetoVanillaReload"].value_or(false);
        emptyMagBinding = getInputBindingValue(config, DEFAULT_SECTION, "kEmptyMagBinding", DEFAULT_EMPTY_MAG_BINDING);
        fillMagBinding = getInputBindingValue(config, DEFAULT_SECTION, "kFillMagBinding", DEFAULT_FILL_MAG_BINDING);

        manualReload = config[DEFAULT_SECTION]["bManualReload"].value_or(true);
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
    }

    void Config::saveMagWellOverride(const std::string& weaponKey, const RE::NiPoint3& offset)
    {
        magWellOverrides[weaponKey] = offset;
        saveConfigValue(MAG_WELLS_SECTION, weaponKey.c_str(), std::format("{:.2f}, {:.2f}, {:.2f}", offset.x, offset.y, offset.z));
    }
}
