#pragma once

#include "Resources.h"
#include "core/common/CommonUtils.h"
#include "core/config/ConfigBase.h"
#include "vr/game/WandActivationSphere.h"

namespace vreload
{
    /**
     * The mod's config: data/config/VReload.toml, embedded as the default and reloaded live from the user's copy.
     */
    class Config : public ConfigBase
    {
    public:
        Config()
            : ConfigBase(Version::PROJECT, IDR_CONFIG)
        {}

        // the values, read in loadConfigInternal with the same defaults

        // Phase 0: log the equipped weapon's loaded ammo on change, and every interval (0 = only on change)
        bool ammoLogEnabled = true;
        float ammoLogIntervalSec = 1.0f;

        // Phase 1, the ammo-control spike
        bool logGunState = true;
        bool vetoVanillaReload = false;
        static inline const input::InputBinding DEFAULT_EMPTY_MAG_BINDING{ .hand = input::Hand::Offhand, .type = input::ActivationType::LongPress, .button = vr::k_EButton_A };
        static inline const input::InputBinding DEFAULT_FILL_MAG_BINDING{ .hand = input::Hand::Offhand, .type = input::ActivationType::DoublePress, .button = vr::k_EButton_A };
        input::InputBinding emptyMagBinding = DEFAULT_EMPTY_MAG_BINDING;
        input::InputBinding fillMagBinding = DEFAULT_FILL_MAG_BINDING;

        // Phase 2, the manual reload: the magazine release is the game's reload button, taken from the game
        bool manualReload = true;
        static inline const input::InputBinding DEFAULT_MAG_RELEASE_BINDING{ .hand = input::Hand::Primary, .type = input::ActivationType::Press, .button = vr::k_EButton_Grip };
        input::InputBinding magReleaseBinding = DEFAULT_MAG_RELEASE_BINDING;
        // the ammo pouch, a zone on the body the offhand squeezes grip in, and the mag well, a zone on the weapon
        game::WandActivationConfig pouch;
        // how far out from the hip joint the pouch sits, in game units, level, away from the pelvis's center
        float pouchHipOutward = 9.0f;
        game::WandActivationConfig magWell;

    protected:
        virtual void loadConfigInternal(const toml::table& config) override;
    };

    inline Config g_config;
}
