#pragma once

#include "HintColor.h"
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
        float ammoLogIntervalSec = 0.0f;

        // Phase 1, the ammo-control spike
        bool logGunState = true;
        bool vetoVanillaReload = false;
        // debug shortcuts, unbound unless someone testing asks for them
        input::InputBinding emptyMagBinding = input::DISABLED_BINDING;
        input::InputBinding fillMagBinding = input::DISABLED_BINDING;

        // Phase 2, the manual reload: the magazine release is the game's reload button, taken from the game
        bool manualReload = true;
        static inline const input::InputBinding DEFAULT_MAG_RELEASE_BINDING{ .hand = input::Hand::Primary, .type = input::ActivationType::Press, .button = vr::k_EButton_Grip };
        input::InputBinding magReleaseBinding = DEFAULT_MAG_RELEASE_BINDING;
        // the ammo pouch, a zone on the body the offhand squeezes grip in, and the mag well, a zone on the weapon
        game::WandActivationConfig pouch;
        // how far out from the hip joint the pouch sits, in game units, level, away from the pelvis's center
        float pouchHipOutward = 9.0f;
        // the same in power armor, whose legs are wider
        float pouchHipOutwardPA = 20.0f;
        game::WandActivationConfig magWell;
        // set the mag well where the hand holding a magazine is, for the weapon drawn: its key, below
        static inline const input::InputBinding DEFAULT_MAG_WELL_SET_BINDING{ .hand = input::Hand::Offhand,
            .type = input::ActivationType::Press,
            .button = vr::k_EButton_SteamVR_Touchpad };
        input::InputBinding magWellSetBinding = DEFAULT_MAG_WELL_SET_BINDING;
        // the mag wells set by hand, by weapon key (its form ID and grip), in the weapon node's space: [VReload_MagWells]
        std::map<std::string, RE::NiPoint3> magWellOverrides;

        static constexpr auto MAG_WELLS_SECTION = "VReload_MagWells";
        // saves a mag well set by hand, and keeps it at once (the mod's own save is not loaded back)
        void saveMagWellOverride(const std::string& weaponKey, const RE::NiPoint3& offset);

        // how each magazine is held, by its shape's name without the ":n": the magazine in the offhand's hand bone's
        // space, taken from the game's own reload animation (MagazineVisuals records it): [VReload_MagHolds]
        std::map<std::string, RE::NiTransform> magHolds;

        // record how the game's reload holds the magazine of every gun, unattended (HoldSurvey); turned off when done
        bool recordHoldsForAllGuns = false;
        // only this plugin's guns, when it names one
        std::string recordHoldsPlugin;

        // try every gun at the player's own pace, each lent with ammo and taken back (GunTest); the gun it's at, from 1
        bool testAllGuns = false;
        // the same, with only the guns mods add (not the game's, the DLCs' or the Creation Club's)
        bool testModdedGuns = false;
        int testGunNumber = 1;
        static inline const input::InputBinding DEFAULT_NEXT_TEST_GUN_BINDING{ .hand = input::Hand::Offhand,
            .type = input::ActivationType::LongPress,
            .button = vr::k_EButton_SteamVR_Touchpad };
        input::InputBinding nextTestGunBinding = DEFAULT_NEXT_TEST_GUN_BINDING;

        // the step-by-step reload of a gun with a reload script (Data\F4SE\Plugins\VReload\Reloads), as the game's own
        // animation does it; and on guns whose magazine VReload knows too, in place of the magazine reload
        bool scriptedReloads = true;
        bool scriptedReloadsForMagazines = false;
        // how fast the gun has to turn, degrees a second, for a flick to close it (a break action's barrels, a cylinder)
        float flickSpeed = 400.0f;

        // realistic trigger pull: a gun fires only at a full pull of the analog trigger, one with a hair trigger sooner
        // (TriggerGate); the pulls from 0 (at rest) to 1
        bool triggerPull = false;
        float fullPull = 0.9f; // some controllers never quite read 1
        float hairTriggerPull = 0.5f;

        // the part the hand works next glows, and once it's held an arrow shows which way it goes (ReloadHints)
        bool showHints = true;
        HintColor hintColor = DEFAULT_HINT_COLOR;

        // a bolt action's bolt is worked after every shot; off, the game's own animation does it
        bool manualBolt = true;
        // a single-action revolver's hammer is cocked after every shot, by the gun hand's stick pulled back
        bool cockRevolvers = true;
        static inline const input::InputBinding DEFAULT_COCK_HAMMER_BINDING{ .hand = input::Hand::Primary,
            .type = input::ActivationType::AxisDirection,
            .axis = input::Axis::Thumbstick,
            .direction = input::Direction::Down };
        input::InputBinding cockHammerBinding = DEFAULT_COCK_HAMMER_BINDING;
        // a gun whose script allows it (an AK): the fresh magazine in hand knocks the old one out
        bool magFlick = true;
        // for testing: every magazine is measured as a modded gun's is, the table and add-ons unused ([Debug], not shipped)
        bool ignoreMagazineTable = false;
        // the double barrel and the lever action take their rounds one at a time
        bool loadEachRound = true;
        // a gun FRIK has no offset for, held by its stock, is moved until its grip lies in the palm (GunPlacement)
        bool alignGuns = true;
        // a mod's gun with no reload script gets one from the game's own reload, played once (ReloadLearner)
        bool learnReloads = true;
        // the popup about modded guns' reloads was shown (VReload::explainModdedGuns): once, ever
        bool moddedGunsExplained = false;
        void saveModdedGunsExplained();
        // a magazine gun reloaded from empty has its charging handle or slide worked before it fires
        bool rackWhenEmpty = true;

        // beside ROCK, whose reload button is A and whose grip lets go of the gun: A releases the magazine
        bool rockReloadButton = true;

        // a test run with no one at the game: load the newest save from the main menu, once a run (VReload::autoLoadLastSave)
        bool autoLoadLastSave = false;

        // the options picked in the mod's installer (the files it puts in the folder), saved into the config once: a choice
        // that was already applied is left alone, so what the player changed since stays
        void applyInstallerChoices(const std::filesystem::path& folder);

        static constexpr auto MAG_HOLDS_SECTION = "VReload_MagHolds";
        // saves a magazine's hold, and keeps it at once
        void saveMagHold(const std::string& magazineKey, const RE::NiTransform& hold);

    private:
        // the installer's choices applied last, "key=value;key=value"
        std::string _installerChoices;

    protected:
        virtual void loadConfigInternal(const toml::table& config) override;
    };

    inline Config g_config;
}
