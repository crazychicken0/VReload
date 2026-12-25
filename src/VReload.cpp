#include "VReload.h"

#include "GunFiles.h"
#include "GunPlacement.h"
#include "HandPlacement.h"

#include "MagazineAddons.h"
#include "ReloadAnimBlock.h"
#include "ReloadHints.h"
#include "ReloadRecorder.h"
#include "ReloadScripts.h"
#include "RockCompat.h"

#include "AnimGuard.h"
#include "core/common/MatrixUtils.h"
#include "core/config/ConfigBase.h"
#include "core/devbench/DevBench.h"
#include "core/game/Console.h"
#include "core/game/PlayerNodes.h"
#include "vr/game/Skelly.h"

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
        bool oldMagIn = false;
        vreload::ScriptedReload::Status scripted;
        vreload::CrankCharge::Status crank;
        vreload::ManualReload::SlideStatus slide;
        std::optional<vreload::MagazineVisuals::HeldStatus> heldMagazine;
        std::map<std::string, RE::NiTransform> leftFingers;
        vreload::GunTest::Status gunTest;
        vreload::ReloadLearner::Status learner;
        bool hasScript = false;
        bool frik = false;
        bool handPlaced = false;
        bool heldByBoth = false;
        vreload::HammerCock::Status hammer;
        vreload::TriggerGate::Status trigger;
        bool rockReserved = false;
        bool heisenbergOff = false;
        bool rockReload = false;
        bool pointsAtTarget = false;
        bool hasPouch = false;
        std::array<float, 3> pouchWorld{};
        bool hasMagWell = false;
        std::array<float, 3> magWellWorld{};
        std::optional<RE::NiTransform> gunHandInWeapon;
        std::optional<RE::NiTransform> triggerInWeapon;
        vreload::GunPlacement::Status placement;
    };

    // a place in devbench's state, as an add-on's hold is written
    nlohmann::json placeJson(const RE::NiTransform& place)
    {
        const auto toArray = [](const auto& p) {
            return std::array{ p.x, p.y, p.z };
        };
        return { { "position", toArray(place.translate) }, { "rotation", { toArray(place.rotate.entry[0]), toArray(place.rotate.entry[1]), toArray(place.rotate.entry[2]) } } };
    }

    nlohmann::json pointJson(const std::optional<vreload::GripAlign::Point>& point)
    {
        return point ? nlohmann::json(*point) : nlohmann::json();
    }

    nlohmann::json heldMagazineJson(const std::optional<vreload::MagazineVisuals::HeldStatus>& held)
    {
        if (!held) {
            return nullptr;
        }
        auto json = placeJson(held->shapeInWrist);
        json["shape"] = held->key;
        return json;
    }

    // the gun hand's wrist (as drawn) and the gun's trigger in the weapon node's space: how the gun sits in the hand
    void gripPlaces(std::optional<RE::NiTransform>& hand, std::optional<RE::NiTransform>& trigger)
    {
        auto* weapon = game::getWeaponNode();
        if (!weapon) {
            return;
        }
        if (const auto wrist = game::Skelly::findBoneWorldTransform(RE::VRSettings::IsLeftHandedMode() ? "LArm_Hand" : "RArm_Hand")) {
            hand = common::MatrixUtils::worldToLocalTransform(weapon->world, *wrist);
        }
        if (const auto* node = RE::NiNodeUtils::FindNode(weapon, "WeaponTrigger")) {
            trigger = common::MatrixUtils::worldToLocalTransform(weapon->world, node->world);
        }
    }

    // the left hand's finger bones in its wrist's space, as FRIK draws them: the pose VReload Magazine Aligner shows
    std::map<std::string, RE::NiTransform> leftFingers()
    {
        std::map<std::string, RE::NiTransform> fingers;
        if (const auto wrist = game::Skelly::findBoneWorldTransform("LArm_Hand")) {
            for (int bone = 0; bone < 15; ++bone) {
                const auto name = std::format("LArm_Finger{}{}", bone / 3 + 1, bone % 3 + 1);
                if (const auto world = game::Skelly::findBoneWorldTransform(name)) {
                    fingers[name] = common::MatrixUtils::worldToLocalTransform(*wrist, *world);
                }
            }
        }
        return fingers;
    }
}

namespace vreload
{
    /**
     * F4SE load, before the game's data loads: register Papyrus functions and install hooks, and describe the mod to its
     * devbench tool.
     */
    void VReload::onModLoaded(const F4SE::LoadInterface*)
    {
        AnimGuard::install();

        // an agent picks the mod's tool by this line, so name the features someone would ask about
        devbench::setToolDescription("VReload: manual (physical) reloading for Fallout 4 VR - equipped weapon, loaded ammo, magazine capacity");

        devbench::setStateProvider<VReloadState>(
            "weapon: the equipped weapon's name, its ammo type, and the rounds loaded out of the magazine capacity; scriptedReload: the step-by-step reload's step, its progress, "
            "whether it is a bolt action's bolt worked after a shot (cycling: the trigger is held back until it closes), "
            "and in world space where the offhand should go (targetWorld) and where its palm is (palmWorld); crank: a hand-cranked gun's (the laser musket's) crank, always live: "
            "its pivot, axis and handle in world space, whether held, its angle, the winding toward the next charge and the charges wound; magazineSlide: the line a gun's "
            "magazine "
            "slides in along (its reload animation's): whether on it, how far out, the magazine's seat and the line's open end in world space, and where the controller holds the "
            "magazine in hand (heldWorld: move the offhand by openWorld - heldWorld to put it on the line); magazineInHand: the magazine in the offhand, its main shape in the "
            "drawn wrist's space as an add-on's hold has it (null with none); scriptedReload.gunHand: the gun hand works this step (a lever), pushed toward the offhand and back "
            "once steadied says the offhand is on the gun (targetWorld); eachRound: rounds go in one at a time, canFire: and the gun can fire meanwhile; reload.oldMagIn: a fresh "
            "magazine is in hand with the old one still in the gun, to flick it out; "
            "leftFingers: the left hand's finger bones in its wrist's space, as drawn; hammer: a revolver's "
            "hammer to be cocked (the gun hand's stick back, inputHidden: kept from the game, "
            "or the offhand's palm swiped from spurWorld toward cockedWorld); rock: whether the offhand is reserved with ROCK (heisenbergGrabOff: kept from taking objects with "
            "Heisenberg) and A releases the "
            "magazine, and whether the gun hand points at something A would open or pick up (pointsAtTarget); handPlacement: whether FRIK's API places the offhand on a part it "
            "holds (the crank's knob, a magazine on its slide), and whether it does now, and whether both hands hold the gun (FRIK's or ROCK's hold); gunTest: bTestAllGuns, the "
            "gun lent to be tried (number of count) and whether it is in "
            "hand; grip: the gun hand's wrist as drawn and the gun's trigger node, in the weapon node's space (how the gun sits in the hand); gunPlacement: the drawn gun as "
            "measured before VReload moves it, in the weapon's space: whether FRIK has an offset for it (it is left alone), the hand, the trigger's node and its mesh, and shift, "
            "what a modded gun is moved by (null: it isn't; byGrip: by the back of its grip, into the palm); learner: bLearnReloads, a mod's gun's first reload played by the game "
            "and made into its script "
            "(step idle, empty, reload or build; result: how the last one ended), and whether the drawn gun has a script; triggerPull: realistic trigger pull (bTriggerPull), "
            "whether it gates the trigger now (gating: a gun drawn, no menu) and keeps it from the game (blocked), the pull it has to reach (pullPoint, lower with a hairTrigger), "
            "the controller's pull, and the pull as the controller's trigger button last went down (gameSawPressAt; the game itself fires by the axis, from 0.5)",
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
                state.oldMagIn = _manualReload.isOldMagIn();
                state.scripted = _manualReload.scriptedStatus();
                state.crank = _manualReload.crankStatus();
                state.slide = _manualReload.slideStatus();
                state.heldMagazine = _manualReload.heldMagazine();
                state.leftFingers = leftFingers();
                state.gunTest = _gunTest.status();
                state.learner = _learner.status();
                state.hasScript = ReloadScripts::find(snap.weaponFormId) != nullptr;
                state.frik = HandPlacement::hasFrik();
                state.handPlaced = HandPlacement::isPlacing();
                state.heldByBoth = HandPlacement::isGunHeldByBoth();
                state.hammer = _manualReload.hammerStatus();
                state.trigger = _manualReload.triggerStatus();
                state.rockReserved = RockCompat::isReserved();
                state.heisenbergOff = RockCompat::isHeisenbergOff();
                state.rockReload = RockCompat::usesRockReload();
                state.pointsAtTarget = ManualReload::isActivateTargeted();
                if (const auto pouch = _manualReload.pouchWorld()) {
                    state.hasPouch = true;
                    state.pouchWorld = { pouch->x, pouch->y, pouch->z };
                }
                gripPlaces(state.gunHandInWeapon, state.triggerInWeapon);
                state.placement = GunPlacement::status();
                if (const auto well = _manualReload.magWellWorld()) {
                    state.hasMagWell = true;
                    state.magWellWorld = { well->x, well->y, well->z };
                }
            },
            [](const VReloadState& state) -> nlohmann::json {
                nlohmann::json fingers;
                for (const auto& [name, place] : state.leftFingers) {
                    fingers[name] = placeJson(place);
                }
                return { { "pouchWorld", state.hasPouch ? nlohmann::json(state.pouchWorld) : nlohmann::json() },
                    { "magWellWorld", state.hasMagWell ? nlohmann::json(state.magWellWorld) : nlohmann::json() },
                    { "grip",
                        { { "gunHandInWeapon", state.gunHandInWeapon ? placeJson(*state.gunHandInWeapon) : nlohmann::json() },
                            { "triggerInWeapon", state.triggerInWeapon ? placeJson(*state.triggerInWeapon) : nlohmann::json() } } },
                    { "gunPlacement",
                        { { "gun", state.placement.gun },
                            { "measured", state.placement.measured },
                            { "frikHasOffset", state.placement.hasOffset },
                            { "hand", pointJson(state.placement.hand) },
                            { "triggerNode", pointJson(state.placement.triggerNode) },
                            { "triggerMesh", pointJson(state.placement.triggerMesh) },
                            { "triggerShape", state.placement.triggerShape },
                            { "shift", pointJson(state.placement.shift) },
                            { "byGrip", state.placement.byGrip } } },
                    { "weapon", { { "equipped", state.hasWeapon }, { "name", state.weapon }, { "ammo", state.ammo }, { "loaded", state.loaded }, { "capacity", state.capacity } } },
                    { "reload",
                        { { "gunState", state.gunState },
                            { "reloading", state.reloading },
                            { "vanillaRefillsVetoed", state.vetoes },
                            { "manualReloadState", state.manualState },
                            { "oldMagIn", state.oldMagIn } } },
                    { "hammer",
                        { { "down", state.hammer.down },
                            { "inputHidden", state.hammer.inputHidden },
                            { "spurWorld", state.hammer.spurWorld },
                            { "cockedWorld", state.hammer.cockedWorld },
                            { "palmWorld", state.hammer.palmWorld } } },
                    { "triggerPull",
                        { { "on", state.trigger.on },
                            { "gating", state.trigger.gating },
                            { "blocked", state.trigger.blocked },
                            { "pullPoint", state.trigger.pullPoint },
                            { "pull", state.trigger.pull },
                            { "hairTrigger", state.trigger.hairTrigger },
                            { "gameSawPressAt", state.trigger.gameSawPressAt ? nlohmann::json(*state.trigger.gameSawPressAt) : nlohmann::json() } } },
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
                            { "gunHand", state.scripted.gunHand },
                            { "steadied", state.scripted.steadied },
                            { "eachRound", state.scripted.eachRound },
                            { "canFire", state.scripted.canFire },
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
                    { "magazineInHand", heldMagazineJson(state.heldMagazine) },
                    { "leftFingers", fingers },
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
                    { "learner", { { "step", state.learner.step }, { "gun", state.learner.gun }, { "result", state.learner.result }, { "gunHasScript", state.hasScript } } },
                    { "handPlacement", { { "frik", state.frik }, { "placing", state.handPlaced }, { "gunHeldByBoth", state.heldByBoth } } },
                    { "rock",
                        { { "reserved", state.rockReserved },
                            { "heisenbergGrabOff", state.heisenbergOff },
                            { "reloadsWithA", state.rockReload },
                            { "pointsAtTarget", state.pointsAtTarget } } } };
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
        if (g_config.learnReloads) {
            ReloadLearner::writeReadme();
        }
        HandPlacement::initialize();
        GunPlacement::initialize();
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
        _learner.reset();
        _gunTest.reset();
        _sessionReady = true;
        _framesSinceLoading = 0;
        _framesBeforePopup = 0;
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

    /**
     * Once ever, some seconds into play with a mod's guns on: how their reloads are learned, and what to do with a wrong one.
     */
    void VReload::explainModdedGuns()
    {
        if (g_config.moddedGunsExplained || !g_config.manualReload || !g_config.learnReloads || !g_config.scriptedReloads || ++_framesBeforePopup != POPUP_FRAMES) {
            return;
        }
        if (ReloadLearner::hasModdedGuns()) {
            game::showMessagebox(GunFiles::popup());
            g_config.saveModdedGunsExplained();
        }
    }

    void VReload::updateFrame()
    {
        // a test run with no one at the game: the newest save loads from the main menu
        autoLoadLastSave();

        // every frame, at the main menu and while a game loads too, where there is no player to read
        // and not while a save loads, when the player's process data is being rebuilt off the main thread
        if (!_sessionReady || !game::isPlayerLoaded()) {
            _manualReload.releaseTrigger();
            return;
        }

        // a new game sends its F4SE message before the world loads: wait out the loading screen, then a few more frames
        if (_menus.isLoadingMenuOpen()) {
            _framesSinceLoading = 0;
            _manualReload.releaseTrigger();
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
        explainModdedGuns();
        // the hold survey steps aside the manual reload while it plays the game's reloads, one gun after another
        _holdSurvey.onFrameUpdate(AmmoProbe::read(), _manualReload.gunMagazineKey());
        // so does the first reload of a mod's gun, which its script is made of
        _learner.onFrameUpdate(AmmoProbe::read());
        if (_learner.takeDone()) {
            _manualReload.takeUpGun();
        }
        const bool gameReloads = _holdSurvey.isRunning() || _learner.isRunning();
        const bool manualReload = g_config.manualReload && !gameReloads;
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
        _reloadSpike.onFrameUpdate(AmmoProbe::read(), manualReload, gameReloads);
        _manualReload.onFrameUpdate(AmmoProbe::read(), _reloadSpike, manualReload);
        if (_manualReload.takeLearnRequest()) {
            _learner.start(AmmoProbe::read(), _manualReload.gunMagazineKey());
        }
        _reloadSpike.syncCount();
    }
}
