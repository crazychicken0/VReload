#include "VReload.h"

#include "MagazineAddons.h"
#include "ReloadAnimBlock.h"

#include "core/devbench/DevBench.h"
#include "core/game/PlayerNodes.h"

// F4SE's entry points, which hand its calls to the mod: the framework sets up logging and the config, then calls onModLoaded
F4CF_PLUGIN_EXPORTS()

namespace
{
    /**
     * The mod's state in the devbench tool's `state` answer, copied each frame: plain values only, as a snapshot outlives
     * its frame.
     */
    struct VReloadState
    {
        bool hasWeapon = false;
        std::string weapon;
        std::string ammo;
        std::uint32_t loaded = 0;
        std::uint32_t capacity = 0;
        std::uint32_t gunState = 0;
        bool reloading = false;
        std::uint32_t vetoes = 0;
        std::string manualState;
    };
}

namespace vreload
{
    /**
     * F4SE load, before the game's data loads: register Papyrus functions and install hooks, and describe the mod to its
     * devbench tool.
     */
    void VReload::onModLoaded(const F4SE::LoadInterface*)
    {
        // an agent picks the mod's tool by this line, so name the features someone would ask about
        devbench::setToolDescription("VReload: manual (physical) reloading for Fallout 4 VR - equipped weapon, loaded ammo, magazine capacity");

        devbench::setStateProvider<VReloadState>(
            "weapon: the equipped weapon's name, its ammo type, and the rounds loaded out of the magazine capacity",
            [this](VReloadState& state) {
                const auto& snap = _ammoProbe.last();
                state.hasWeapon = snap.hasWeapon;
                state.weapon = snap.weaponName;
                state.ammo = snap.ammoName;
                state.loaded = snap.ammoCount;
                state.capacity = snap.ammoCapacity;
                state.gunState = _reloadSpike.lastGunState();
                state.reloading = _reloadSpike.isReloading();
                state.vetoes = _reloadSpike.vetoCount();
                state.manualState = ManualReload::stateName(_manualReload.state());
            },
            [](const VReloadState& state) -> nlohmann::json {
                return {
                    { "weapon", { { "equipped", state.hasWeapon }, { "name", state.weapon }, { "ammo", state.ammo }, { "loaded", state.loaded }, { "capacity", state.capacity } } },
                    { "reload",
                        { { "gunState", state.gunState }, { "reloading", state.reloading }, { "vanillaRefillsVetoed", state.vetoes }, { "manualReloadState", state.manualState } } }
                };
            });
    }

    /**
     * Once, when the game finishes loading: set up what lives for the whole run, such as the VR UI.
     */
    void VReload::onGameLoaded()
    {
        _menus.init();
        MagazineAddons::load();
        logger::info("VReload loaded - logging the equipped weapon's loaded ammo");
    }

    /**
     * On a new game and on every save load: reset the state of the session before.
     */
    void VReload::onGameSessionLoaded()
    {
        _ammoProbe.reset();
        _reloadSpike.reset();
        _manualReload.reset();
        _holdSurvey.reset();
        _sessionReady = true;
        _framesSinceLoading = 0;
        _probeLoggedActive = false;
        logger::info("Session loaded - ammo probe waits for the loading screen to close");
    }

    /**
     * Before a save loads or a new game starts: stop reading the player until the load finishes.
     */
    void VReload::onGameSessionUnloading()
    {
        _sessionReady = false;
        _manualReload.onSessionUnloading();
        logger::info("Session unloading - ammo probe paused");
    }

    /**
     * Every frame, from the game's main loop.
     */
    void VReload::onFrameUpdate()
    {
        // every frame, at the main menu and while a game loads too, where there is no player to read
        // and not while a save loads, when the player's process data is being rebuilt off the main thread
        if (!_sessionReady || !game::isPlayerLoaded()) {
            return;
        }

        // a new game sends its F4SE message before the world loads: wait out the loading screen, then a few more frames
        if (_menus.isLoadingMenuOpen()) {
            _framesSinceLoading = 0;
            return;
        }
        if (_framesSinceLoading < SETTLE_FRAMES) {
            ++_framesSinceLoading;
            return;
        }
        if (!_probeLoggedActive) {
            _probeLoggedActive = true;
            logger::info("Loading screen closed - ammo probe active");
            ReloadAnimBlock::install();
        }
        // the hold survey steps aside the manual reload while it plays the game's reloads, one gun after another
        _holdSurvey.onFrameUpdate(AmmoProbe::read(), _manualReload.gunMagazineKey());
        const bool manualReload = g_config.manualReload && !_holdSurvey.isRunning();

        // the game's reload animation never plays while the manual reload runs the gun (its auto-reload on the last shot)
        ReloadAnimBlock::setBlocking(manualReload);

        if (g_config.ammoLogEnabled) {
            _ammoProbe.onFrameUpdate(g_config.ammoLogIntervalSec);
        }
        // the spike vetoes every refill the game makes while the manual reload is on; then the manual reload runs on the
        // count the veto left, and the spike takes whatever it set as VReload's own
        _reloadSpike.onFrameUpdate(AmmoProbe::read(), manualReload, _holdSurvey.isRunning());
        _manualReload.onFrameUpdate(AmmoProbe::read(), _reloadSpike, manualReload);
        _reloadSpike.syncCount();
    }
}
