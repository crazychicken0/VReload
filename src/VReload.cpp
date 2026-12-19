#include "VReload.h"

#include "HandPlacement.h"

#include "MagazineAddons.h"
#include "ReloadAnimBlock.h"
#include "ReloadHints.h"
#include "ReloadRecorder.h"
#include "ReloadScripts.h"
#include "RockCompat.h"

#include "core/config/ConfigBase.h"
#include "core/devbench/DevBench.h"
#include "core/game/Console.h"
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
        vreload::ScriptedReload::Status scripted;
        vreload::CrankCharge::Status crank;
        vreload::ManualReload::SlideStatus slide;
        vreload::GunTest::Status gunTest;
        bool frik = false;
        bool handPlaced = false;
        vreload::HammerCock::Status hammer;
        bool rockReserved = false;
        bool rockReload = false;
        bool hasPouch = false;
        std::array<float, 3> pouchWorld{};
        bool hasMagWell = false;
        std::array<float, 3> magWellWorld{};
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
            "weapon: the equipped weapon's name, its ammo type, and the rounds loaded out of the magazine capacity; scriptedReload: the step-by-step reload's step, its progress, "
            "whether it is a bolt action's bolt worked after a shot (cycling: the trigger is held back until it closes), "
            "and in world space where the offhand should go (targetWorld) and where its palm is (palmWorld); crank: a hand-cranked gun's (the laser musket's) crank, always live: "
            "its pivot, axis and handle in world space, whether held, its angle, the winding toward the next charge and the charges wound; magazineSlide: the line a gun's "
            "magazine "
            "slides in along (its reload animation's): whether on it, how far out, the magazine's seat and the line's open end in world space, and where the controller holds the "
            "magazine in hand (heldWorld: move the offhand by openWorld - heldWorld to put it on the line); hammer: a revolver's hammer to be cocked (the gun hand's stick back, "
            "or the offhand's palm swiped from spurWorld toward cockedWorld); rock: whether the offhand is reserved with ROCK and A releases the "
            "magazine; handPlacement: whether FRIK's API places the offhand on a part it "
            "holds (the crank's knob, a magazine on its slide), and whether it does now; gunTest: bTestAllGuns, the gun lent to be tried (number of count) and whether it is in "
            "hand",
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
                state.scripted = _manualReload.scriptedStatus();
                state.crank = _manualReload.crankStatus();
                state.slide = _manualReload.slideStatus();
                state.gunTest = _gunTest.status();
                state.frik = HandPlacement::hasFrik();
                state.handPlaced = HandPlacement::isPlacing();
                state.hammer = _manualReload.hammerStatus();
                state.rockReserved = RockCompat::isReserved();
                state.rockReload = RockCompat::usesRockReload();
                if (const auto pouch = _manualReload.pouchWorld()) {
                    state.hasPouch = true;
                    state.pouchWorld = { pouch->x, pouch->y, pouch->z };
                }
                if (const auto well = _manualReload.magWellWorld()) {
                    state.hasMagWell = true;
                    state.magWellWorld = { well->x, well->y, well->z };
                }
            },
            [](const VReloadState& state) -> nlohmann::json {
                return { { "pouchWorld", state.hasPouch ? nlohmann::json(state.pouchWorld) : nlohmann::json() },
                    { "magWellWorld", state.hasMagWell ? nlohmann::json(state.magWellWorld) : nlohmann::json() },
                    { "weapon", { { "equipped", state.hasWeapon }, { "name", state.weapon }, { "ammo", state.ammo }, { "loaded", state.loaded }, { "capacity", state.capacity } } },
                    { "reload",
                        { { "gunState", state.gunState },
                            { "reloading", state.reloading },
                            { "vanillaRefillsVetoed", state.vetoes },
                            { "manualReloadState", state.manualState } } },
                    { "hammer",
                        { { "down", state.hammer.down },
                            { "spurWorld", state.hammer.spurWorld },
                            { "cockedWorld", state.hammer.cockedWorld },
                            { "palmWorld", state.hammer.palmWorld } } },
                    { "scriptedReload",
                        { { "running", state.scripted.running },
                            { "step", state.scripted.step },
                            { "steps", state.scripted.steps },
                            { "kind", state.scripted.kind },
                            { "driver", state.scripted.driver },
                            { "progress", state.scripted.progress },
                            { "grabbed", state.scripted.grabbed },
                            { "ammoInHand", state.scripted.ammoInHand },
                            { "wantsPouch", state.scripted.wantsPouch },
                            { "closes", state.scripted.closes },
                            { "cycling", state.scripted.cycling },
                            { "letGo", state.scripted.letGo },
                            { "boltLockedBack", state.scripted.boltLockedBack },
                            { "targetWorld", state.scripted.targetWorld },
                            { "palmWorld", state.scripted.palmWorld } } },
                    { "crank",
                        { { "active", state.crank.active },
                            { "atHandle", state.crank.atHandle },
                            { "grabbed", state.crank.grabbed },
                            { "angle", state.crank.angle },
                            { "toCharge", state.crank.toCharge },
                            { "charges", state.crank.charges },
                            { "pivotWorld", state.crank.pivotWorld },
                            { "axisWorld", state.crank.axisWorld },
                            { "handleWorld", state.crank.handleWorld },
                            { "palmWorld", state.crank.palmWorld } } },
                    { "magazineSlide",
                        { { "hasSlide", state.slide.hasSlide },
                            { "heldAsAnimation", state.slide.heldAsAnimation },
                            { "on", state.slide.on },
                            { "along", state.slide.along },
                            { "length", state.slide.length },
                            { "seatWorld", state.slide.seatWorld },
                            { "openWorld", state.slide.openWorld },
                            { "heldWorld", state.slide.heldWorld ? nlohmann::json(*state.slide.heldWorld) : nlohmann::json() } } },
                    { "gunTest",
                        { { "running", state.gunTest.running },
                            { "number", state.gunTest.number },
                            { "count", state.gunTest.count },
                            { "gun", state.gunTest.gun },
                            { "ready", state.gunTest.ready } } },
                    { "handPlacement", { { "frik", state.frik }, { "placing", state.handPlaced } } },
                    { "rock", { { "reserved", state.rockReserved }, { "reloadsWithA", state.rockReload } } } };
            });
    }

    /**
     * Once, when the game finishes loading: set up what lives for the whole run, such as the VR UI.
     */
    void VReload::onGameLoaded()
    {
        _menus.init();
        g_config.applyInstallerChoices(std::filesystem::path("Data") / "F4SE" / "Plugins" / "VReload" / "Installer");
        MagazineAddons::load();
        ReloadScripts::load();
        HandPlacement::initialize();
        RockCompat::initialize();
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
        _gunTest.reset();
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
     * bAutoLoadLastSave: once a run of the game, a while after the main menu opens, loads the newest save in the saves
     * folder through the console's load, so a test runs with no one at the game (devbench drives it from there).
     */
    void VReload::autoLoadLastSave()
    {
        if (!g_config.autoLoadLastSave || _autoLoadDone) {
            return;
        }
        const auto* ui = RE::UI::GetSingleton();
        if (!ui || !ui->GetMenuOpen("MainMenu") || ui->GetMenuOpen("LoadingMenu")) {
            _mainMenuSince = {};
            return;
        }
        const auto now = std::chrono::steady_clock::now();
        if (_mainMenuSince == std::chrono::steady_clock::time_point{}) {
            _mainMenuSince = now;
            return;
        }
        // the main menu settles (its save list built) before a load
        if (now - _mainMenuSince < std::chrono::seconds(2)) {
            return;
        }
        _autoLoadDone = true;

        const auto saves = std::filesystem::path(config::myGamesPath()) / "Saves";
        std::filesystem::path newest;
        std::filesystem::file_time_type newestTime{};
        std::error_code error;
        for (const auto& entry : std::filesystem::directory_iterator(saves, error)) {
            if (entry.is_regular_file() && entry.path().extension() == ".fos" && (newest.empty() || entry.last_write_time() > newestTime)) {
                newest = entry.path();
                newestTime = entry.last_write_time();
            }
        }
        if (newest.empty()) {
            logger::warn("Auto load: no save in '{}'", saves.string());
            return;
        }
        logger::info("Auto load: loading the newest save, '{}'", newest.stem().string());
        game::console::executeCommand(std::format("load \"{}\"", newest.stem().string()));
    }

    /**
     * Every frame, from the game's main loop.
     */
    void VReload::onFrameUpdate()
    {
        updateFrame();
        // what this frame had to show, and nothing on one that stopped early
        ReloadHints::publish();
    }

    void VReload::updateFrame()
    {
        // a test run with no one at the game: the newest save loads from the main menu
        autoLoadLastSave();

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
            ReloadRecorder::installEventHook();
        }
        // the hold survey steps aside the manual reload while it plays the game's reloads, one gun after another
        _holdSurvey.onFrameUpdate(AmmoProbe::read(), _manualReload.gunMagazineKey());
        const bool manualReload = g_config.manualReload && !_holdSurvey.isRunning();
        // a gun lent to be tried, with the manual reload on as in play
        if (!_holdSurvey.isRunning()) {
            _gunTest.onFrameUpdate(AmmoProbe::read());
        }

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
