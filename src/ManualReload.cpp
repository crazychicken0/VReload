#include "ManualReload.h"

#include "Config.h"
#include "GameSound.h"
#include "HandPlacement.h"
#include "MagazineAddons.h"
#include "MagazineTable.h"
#include "ReloadAnimBlock.h"
#include "ReloadScripts.h"
#include "ReloadSpike.h"
#include "RockCompat.h"
#include "core/common/MatrixUtils.h"
#include "core/game/PlayerNodes.h"
#include "vr/game/Skelly.h"
#include "vr/game/VRPlayerNodes.h"
#include "vr/input/VRControllersHaptic.h"
#include "vr/input/VRControllersSuppressor.h"

namespace
{
    // the activation sphere mesh's radius at a scale of 1, as WandActivationSphere measures a zone
    constexpr float SPHERE_BASE_RADIUS = 0.5f;

    // the owner key of the buttons VReload takes from the game
    constexpr std::string_view SUPPRESS_KEY = "VReload_ManualReload";

    // how long after a seat the magazine release is ignored
    constexpr auto SEAT_EJECT_LOCKOUT = std::chrono::milliseconds(500);
    // how long after a press of A a reload the game asks for is ROCK's, and not the auto-reload of the last shot
    constexpr auto ROCK_RELOAD_WAIT = std::chrono::milliseconds(600);
    // the longest a bolt action's shot waits for its round to leave the count before its bolt cycle starts
    constexpr auto BOLT_CHARGE_WAIT = std::chrono::milliseconds(250);

    // the node of the weapon's mesh the magazine mounts at, by the names the meshes give it, the attach point first
    constexpr std::array<std::string_view, 3> MAG_NODE_NAMES{ "P-Mag", "WeaponMagazine", "CON_Magazine" };

    // where the well is put on a weapon whose mesh names none of them: under the weapon node's origin, in its space
    const RE::NiPoint3 FALLBACK_MAG_WELL_OFFSET{ 0.0f, 0.0f, -6.0f };

    // the longest a magazine is taken to be, in the weapon's units: a bound larger than that is not the magazine's alone
    constexpr float MAX_MAG_LENGTH = 9.0f;

    // the sound the gun's reload animation plays as its magazine comes out (Eject) or goes in (Insert): the first of the
    // first such step's sounds in its reload script; none for a gun with no script
    void playMagazineSound(const std::uint32_t weaponFormId, const vreload::ReloadScript::Kind kind)
    {
        const auto* script = vreload::ReloadScripts::find(weaponFormId);
        if (!script) {
            return;
        }
        for (const auto& step : script->steps) {
            if (step.kind == kind && !step.sounds.empty()) {
                vreload::GameSound::play(step.sounds.front().editorId, game::getWeaponNode());
                return;
            }
        }
    }

    // CommonLibF4's NiTransform starts with a zero rotation, not the identity
    RE::NiTransform identityTransform()
    {
        RE::NiTransform t;
        t.MakeIdentity();
        return t;
    }

    // whether everything the mount holds is the magazine's shape or a round of it (a bullet or casing by its name): the
    // mount is then the magazine alone, not a node that also holds the gun's other parts (the shotgun's WeaponMagazine)
    bool onlyMagazinePieces(const RE::NiAVObject* mount, const RE::NiAVObject* magShape)
    {
        const auto* node = mount ? const_cast<RE::NiAVObject*>(mount)->IsNode() : nullptr;
        if (!node) {
            return false;
        }
        for (const auto& child : node->children) {
            if (!child || child.get() == magShape) {
                continue;
            }
            std::string name = child->name.c_str();
            std::ranges::transform(name, name.begin(), [](const unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });
            constexpr std::array<std::string_view, 6> ROUND_WORDS{ "bullet", "casing", "round", "shell", "cartridge", "ammo" };
            if (std::ranges::none_of(ROUND_WORDS, [&](const std::string_view word) {
                    return name.contains(word);
                })) {
                return false;
            }
        }
        return true;
    }

    // logs the objects under the magazine's node, a line each, with their positions and bounds in the weapon's space:
    // which way the magazine runs, to place the well on a weapon where below is wrong
    void logMagazineMesh(const RE::NiAVObject* weapon, const RE::NiAVObject* object, const int depth = 0)
    {
        if (!object || depth > 8) {
            return;
        }
        const auto p = common::MatrixUtils::worldToLocalPoint(weapon->world, object->world.translate);
        const auto c = common::MatrixUtils::worldToLocalPoint(weapon->world, object->worldBound.center);
        logger::info("  {:{}}{} {} at [{:.1f}, {:.1f}, {:.1f}], bound [{:.1f}, {:.1f}, {:.1f}] r {:.1f}",
            "",
            depth * 2,
            object->name.c_str(),
            const_cast<RE::NiAVObject*>(object)->IsNode() ? "node" : "shape",
            p.x,
            p.y,
            p.z,
            c.x,
            c.y,
            c.z,
            object->worldBound.fRadius);
        if (const auto* node = const_cast<RE::NiAVObject*>(object)->IsNode()) {
            for (const auto& child : node->children) {
                logMagazineMesh(weapon, child.get(), depth + 1);
            }
        }
    }

    // logs the nodes of the weapon's mesh, a line each, indented by depth: the names to look for on a weapon whose
    // magazine is not found
    void logWeaponNodes(const RE::NiAVObject* object, const int depth = 0)
    {
        if (!object || depth > 16) {
            return;
        }
        const auto& p = object->world.translate;
        logger::info("  {:{}}{} [{:.1f}, {:.1f}, {:.1f}]", "", depth * 2, object->name.c_str(), p.x, p.y, p.z);
        if (const auto* node = const_cast<RE::NiAVObject*>(object)->IsNode()) {
            for (const auto& child : node->children) {
                logWeaponNodes(child.get(), depth + 1);
            }
        }
    }
}

namespace vreload
{
    const char* ManualReload::stateName(const State state)
    {
        switch (state) {
        case State::Seated:
            return "seated";
        case State::Ejected:
            return "ejected";
        case State::MagInHand:
            return "mag in hand";
        }
        return "?";
    }

    void ManualReload::reset()
    {
        _hammer.clear();
        _state = State::Seated;
        _stateBeforeGrab = State::Seated;
        _weaponFormId = 0;
        // the framework resets every suppression on a load; forget ours to match
        _reloadButtonSuppressed = false;
        _triggerSuppressed = false;
        _visuals.clear();
        _scripted.clear();
        _crank.clear();
        _gunMagazine = {};
        _measuredMagazine.reset();
        _measuredFormId = 0;
        releaseMagazineHand();
    }

    void ManualReload::onSessionUnloading()
    {
        updateOffhandWorking(false);
        _hammer.clear();
        releaseMagazineHand();
        _visuals.clear();
        _scripted.clear();
        _crank.clear();
    }

    void ManualReload::setState(const State state)
    {
        if (state != _state) {
            logger::info("Manual reload: {} -> {}", stateName(_state), stateName(state));
            _state = state;
        }
    }

    void ManualReload::onFrameUpdate(const AmmoSnapshot& snap, const ReloadSpike& spike, const bool enabled)
    {
        _releasePressed = readMagazineRelease();
        updateGun(snap, spike, enabled);
        updateOffhandWorking(enabled && snap.hasWeapon && game::isWeaponDrawn() && !isMenuOpen());
    }

    bool ManualReload::readMagazineRelease()
    {
        // taken every frame, so one asked for earlier isn't seen later
        const bool requested = ReloadAnimBlock::takeReloadRequest();
        if (!RockCompat::usesRockReload()) {
            return input::controllers().check(g_config.magReleaseBinding);
        }
        // ROCK decides what A does (a door, a thing to pick up, a reload) and asks the game for the reload, whose event is
        // dropped; the auto-reload of the last shot sends the same event, with no press of A
        const auto now = std::chrono::steady_clock::now();
        const bool pressed = input::controllers().isPressed(input::Hand::Primary, vr::k_EButton_A);
        const bool released = input::controllers().isReleased(input::Hand::Primary, vr::k_EButton_A);
        if (pressed || released) {
            _rockReloadPressedAt = now;
        }
        // with its bolt still to be worked (or its hammer cocked) after a shot the game refuses to reload the gun: the
        // press itself then
        if (pressed && (_scripted.isCycling() || _hammer.isDown()) && !isMenuOpen()) {
            logger::info("Manual reload: magazine release by A, the bolt or hammer not worked yet");
            _rockReloadPressedAt = {};
            return true;
        }
        if (!requested || now - _rockReloadPressedAt > ROCK_RELOAD_WAIT) {
            return false;
        }
        _rockReloadPressedAt = {};
        logger::info("Manual reload: magazine release by ROCK's reload button");
        return true;
    }

    void ManualReload::updateOffhandWorking(const bool managed)
    {
        // until the grip is let go as well: squeezed on a seated magazine, it would take the gun at once
        const bool working = managed && (_state == State::MagInHand || _scripted.isRunning() || _scripted.isCycling() || _crank.isWorking());
        _offhandWorking = working || (managed && _offhandWorking && input::controllers().isPressHeldDown(input::Hand::Offhand, vr::k_EButton_Grip));
        RockCompat::reserveOffhand(_offhandWorking);
        // nor by the gun, when the hand comes to fan its hammer
        HandPlacement::holdAtController((_offhandWorking || (managed && _hammer.isHandNear())) && RockCompat::isHandMod());
    }

    void ManualReload::updateGun(const AmmoSnapshot& snap, const ReloadSpike& spike, const bool enabled)
    {
        const bool managed = enabled && snap.hasWeapon && snap.ammoCapacity > 0;
        // taken every frame, so a shot while unmanaged isn't seen later
        const bool boltCharged = ReloadAnimBlock::takeBoltCharge();
        // the game's own bolt animation after a shot: only on a gun with no script for the hand to work it by
        const auto* boltScript = managed && g_config.scriptedReloads ? ReloadScripts::find(snap.weaponFormId) : nullptr;
        const auto* hammer = hammerScript(boltScript);
        ReloadAnimBlock::setBlockingBoltCharge(hammer || (boltScript && g_config.manualBolt && ScriptedReload::hasBoltCycle(*boltScript)));

        // a weapon drawn keeps the count it was put away with (the spike's re-equip veto): an empty one has no magazine
        if (snap.weaponFormId != _weaponFormId) {
            _weaponFormId = snap.weaponFormId;
            _state = snap.ammoCount == 0 ? State::Ejected : State::Seated;
            _chamberEmpty = snap.ammoCount == 0;
            _boltChargedAt.reset();
            _hammer.clear();
            _scripted.showBoltLockedBack(nullptr);
        }
        // turned off with the hammer down: the gun fires again
        if (managed && !hammer) {
            _hammer.clear();
        }

        // in a menu the buttons are the menu's (grip is its back button), and the gun still counts as drawn there
        _slideStatus = {};
        if (!managed || !game::isWeaponDrawn() || isMenuOpen()) {
            _hammer.pause();
            updateSuppression(false, false);
            releaseMagazineHand();
            // a gun put away ends a reload it was in (a menu only pauses it)
            if (!managed || !game::isWeaponDrawn()) {
                _scripted.clear();
                _crank.clear();
            }
            // the manual reload off: the game plays its own reload, whose animation shows how to hold the magazine
            if (!enabled && snap.hasWeapon && snap.ammoCapacity > 0 && game::isWeaponDrawn()) {
                updateMagWellAnchor(snap);
                _visuals.recordVanillaHold(_gunMagazine, static_cast<int>(snap.ammoCount));
            }
            _gunMagazineKey = _gunMagazine.key;
            // the gun gets its magazine back to show and the hand lets go; dropped magazines still fall
            _gunMagazine = {};
            _visuals.onFrameUpdate(_gunMagazine, true, false);
            _pouchSphere.onFrameUpdate(game::WandActivationSphere::Frame{ .enabled = false }, [](const input::InputBinding&) {
                return false;
            });
            _magWellSphere.onFrameUpdate(game::WandActivationSphere::Frame{ .enabled = false }, [](const input::InputBinding&) {
                return false;
            });
            return;
        }

        if (!hammer) {
            updateBoltCycle(snap, boltCharged);
        } else if (boltCharged && !_scripted.isRunning()) {
            _hammer.onShot();
        }
        if (hammer) {
            if (_scripted.isRunning()) {
                // the reload starts with the hammer pulled back, and shows it from there
                _hammer.clear();
            } else {
                _hammer.onFrameUpdate(*hammer, snap.ammoCount > 0);
            }
        }

        // the game never sees its reload button, so it never plays its reload; and while the gun is empty it never sees
        // the trigger either, as a pull on an empty gun starts its auto-reload; nor while a bolt action's bolt is open
        updateSuppression(!RockCompat::usesRockReload(), snap.ammoCount == 0 || _scripted.isCycling() || _hammer.holdsTrigger());

        // the gun's magazine and its well this frame, before anything acts on them
        auto* magWellAnchor = updateMagWellAnchor(snap);
        _magWellWorld =
            magWellAnchor ? std::optional(common::MatrixUtils::localToWorldPoint(magWellAnchor->world, g_config.magWell.zoneFor(game::isInPowerArmor()).translate)) : std::nullopt;
        _gunMagazineKey = _gunMagazine.key;

        // a gun whose reload is worked step by step, as the game's animation does it (a cell, a breech, a cylinder)
        if (const auto* script = scriptFor(snap)) {
            releaseMagazineHand();
            updateScripted(snap, *script);
            return;
        }
        // the charging handle after a magazine seated in a gun fired dry
        if (_scripted.isRunning()) {
            if (const auto* script = ReloadScripts::find(snap.weaponFormId)) {
                releaseMagazineHand();
                updatePouchSphere(false, [] {
                    return false;
                });
                _magWellSphere.onFrameUpdate(game::WandActivationSphere::Frame{ .enabled = false }, [](const input::InputBinding&) {
                    return false;
                });
                _scripted.onFrameUpdate(snap, *script);
                _visuals.onFrameUpdate(_gunMagazine, true, false);
                return;
            }
            _scripted.clear();
            _crank.clear();
        }

        // 1. eject: the magazine release, which is the game's reload button, read here before the game would see it
        if (_releasePressed) {
            // a press just after a seat is the gun hand's grip squeezed by the reach to the well, not a release
            if (std::chrono::steady_clock::now() - _seatedAt < SEAT_EJECT_LOCKOUT) {
                logger::info("Manual reload: magazine release ignored, just after a seat");
            } else if (_state == State::Seated) {
                eject(snap, "magazine release");
            } else {
                input::haptics().trigger(input::Hand::Primary, input::HapticPattern::Tick);
            }
        }
        // a dry fire: the trigger on an empty gun, which the game doesn't see
        if (snap.ammoCount == 0 && input::controllers().isPressed(input::Hand::Primary, vr::k_EButton_SteamVR_Trigger)) {
            logger::info("Manual reload: dry fire (state {})", stateName(_state));
            input::haptics().trigger(input::Hand::Primary, input::HapticPattern::Tick);
        }
        // a refill the game still made (another input reloaded): the spike undid it; if it is the reload button we
        // didn't suppress, the log says so
        if (spike.vanillaRefillThisFrame()) {
            logger::warn("Manual reload: the game reloaded through an input VReload doesn't block (refill vetoed); check kMagReleaseBinding");
        }

        // 2. grab: grip in the pouch zone, only once the magazine is out (the grip is the game's elsewhere)
        const auto& pouch = g_config.pouch;
        const bool canGrab = _state == State::Ejected;
        auto* pouchAnchor = updatePouchSphere(canGrab, [&] {
            return grabFromPouch(snap);
        });

        // a grip squeezed with the magazine out but away from the pouch: log how far away, to place the pouch
        if (canGrab && pouchAnchor && _state == State::Ejected && input::controllers().isPressed(input::Hand::Offhand, vr::k_EButton_Grip)) {
            if (const auto* offhand = game::getOffhandWandNode()) {
                const auto center = common::MatrixUtils::localToWorldPoint(pouchAnchor->world, pouch.zoneFor(game::isInPowerArmor()).translate);
                const auto local = common::MatrixUtils::worldToLocalPoint(pouchAnchor->world, offhand->world.translate);
                const auto d = offhand->world.translate - center;
                logger::info("Manual reload: grip away from the pouch, {:.1f} units from its center (radius {:.1f}); hand at [{:.1f}, {:.1f}, {:.1f}] in the pouch's space",
                    std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z),
                    pouch.zoneFor(game::isInPowerArmor()).scale * pouchAnchor->world.scale * SPHERE_BASE_RADIUS,
                    local.x,
                    local.y,
                    local.z);
            }
        }

        // 3. insert at the mag well, or drop the magazine by letting go of grip elsewhere
        const auto& well = g_config.magWell;
        _magWellSphere.onFrameUpdate(
            game::WandActivationSphere::Frame{
                .enabled = _state == State::MagInHand && magWellAnchor != nullptr,
                .node = magWellAnchor,
                .zone = well.zoneFor(game::isInPowerArmor()),
                .bindings = {},
                .entryHaptic = std::nullopt,
                .showSphere = well.showSphere,
                .sphereStyle = &well.sphereStyle,
                .sphereOrientation = well.sphereOrientation,
                .showIcon = game::ActivationSphereVisibility::Never,
                .config = &well,
            },
            [](const input::InputBinding&) {
                return false;
            });

        const auto* hold = magazineHoldFor(snap);
        if (_state == State::MagInHand) {
            const bool gripHeld = input::controllers().isPressHeldDown(input::Hand::Offhand, vr::k_EButton_Grip);
            if (input::controllers().check(g_config.magWellSetBinding)) {
                endSlide();
                setMagWellHere(snap);
            } else if (hold && gripHeld && _visuals.heldByController()) {
                // a gun whose animation slides its magazine in: seated only when slid home
                if (updateSlide(*hold) == MagazineSlide::Result::Seated) {
                    endSlide();
                    seat(snap);
                }
            } else if ((!hold || !_visuals.heldByController()) && isOffhandAtMagWell(magWellAnchor)) {
                // the mag well zone: a gun with no slide, or a magazine VReload couldn't copy into the hand
                seat(snap);
            } else if (!gripHeld) {
                logger::info("Manual reload: magazine dropped (grip released {})", _slide && _slide->isOn() ? "on its slide, short of the seat" : "away from the mag well");
                endSlide();
                input::haptics().trigger(input::Hand::Offhand, input::HapticPattern::Stop);
                _visuals.dropFromHand();
                setState(_stateBeforeGrab);
            }
        } else {
            endSlide();
        }
        // the gun's grip is not for FRIK's two-handed hold while the offhand carries a magazine to it
        if (const bool block = _state == State::MagInHand; block != _twoHandedBlocked) {
            HandPlacement::blockTwoHandedHold(block);
            _twoHandedBlocked = block;
        }

        _visuals.onFrameUpdate(_gunMagazine, _state == State::Seated, _state == State::MagInHand);
        // a pistol fired dry: its slide stays back until it's charged. With the magazine out the count is always 0, so the
        // chamber says; just after a seat the count is still the old one
        const bool firedDry = snap.ammoCount == 0 && (_chamberEmpty || (_state == State::Seated && std::chrono::steady_clock::now() - _seatedAt > SEAT_EJECT_LOCKOUT));
        _scripted.showBoltLockedBack(g_config.scriptedReloads && g_config.rackWhenEmpty && firedDry ? ReloadScripts::find(snap.weaponFormId) : nullptr);
        updateSlideStatus(hold);
    }

    const ReloadScript* ManualReload::hammerScript(const ReloadScript* script)
    {
        // with no way to cock it the gun would never fire again
        return script && !script->hammer.empty() && g_config.cockRevolvers && g_config.cockHammerBinding.isEnabled() ? script : nullptr;
    }

    void ManualReload::updateBoltCycle(const AmmoSnapshot& snap, const bool boltCharged)
    {
        // the event can come a frame before or after the shot's round leaves the count: the cycle starts once it has
        // (else after a moment), so a reload started in between doesn't count the round
        const auto now = std::chrono::steady_clock::now();
        if (boltCharged) {
            _boltChargedAt = now;
            _boltChargedRounds = snap.ammoCount;
        }
        if (!_boltChargedAt || (snap.ammoCount >= _boltChargedRounds && now - *_boltChargedAt < BOLT_CHARGE_WAIT)) {
            return;
        }
        _boltChargedAt.reset();
        const auto* script = g_config.scriptedReloads ? ReloadScripts::find(snap.weaponFormId) : nullptr;
        if (!script || !g_config.manualBolt || !ScriptedReload::hasBoltCycle(*script) || _scripted.isRunning()) {
            return;
        }
        if (snap.ammoCount == 0) {
            // the last round: the bolt is worked when the next magazine (or rounds) goes in
            logger::info("Manual reload: '{}' fired its last round", script->gun);
            return;
        }
        _scripted.startCycling(snap, *script);
    }

    void ManualReload::updateSlideStatus(const ReloadScript::MagazineHold* hold)
    {
        _slideStatus = {};
        auto* weapon = game::getWeaponNode();
        if (!hold || !weapon) {
            return;
        }
        const auto toArray = [](const RE::NiPoint3& p) {
            return std::array{ p.x, p.y, p.z };
        };
        _slideStatus.hasSlide = true;
        _slideStatus.heldAsAnimation = _visuals.objectInWrist().has_value();
        _slideStatus.on = _slide && _slide->isOn();
        _slideStatus.along = _slide ? _slide->along() : 0.0f;
        _slideStatus.length = hold->slideLength;
        const auto& seat = _gunMagazine.inWeapon.translate;
        _slideStatus.seatWorld = toArray(common::MatrixUtils::localToWorldPoint(weapon->world, seat));
        _slideStatus.openWorld = toArray(common::MatrixUtils::localToWorldPoint(weapon->world, seat + hold->slideOut * hold->slideLength));
        if (const auto held = _visuals.heldByController()) {
            _slideStatus.heldWorld = toArray(held->translate);
        }
    }

    const ReloadScript* ManualReload::scriptFor(const AmmoSnapshot& snap) const
    {
        if (!g_config.scriptedReloads) {
            return nullptr;
        }
        const auto* script = ReloadScripts::find(snap.weaponFormId);
        // a gun with a magazine VReload knows keeps the magazine reload, unless the scripts are asked for on those too
        if (script && !_gunMagazineKey.empty() && !g_config.scriptedReloadsForMagazines) {
            return nullptr;
        }
        return script;
    }

    void ManualReload::updateScripted(const AmmoSnapshot& snap, const ReloadScript& script)
    {
        // a gun charged by its hand crank has no reload to start: the crank is always live
        if (script.crank) {
            if (_releasePressed) {
                input::haptics().trigger(input::Hand::Primary, input::HapticPattern::Tick);
            }
            updatePouchSphere(false, [] {
                return false;
            });
            _magWellSphere.onFrameUpdate(game::WandActivationSphere::Frame{ .enabled = false }, [](const input::InputBinding&) {
                return false;
            });
            _crank.onFrameUpdate(snap, script);
            _gunMagazine = {};
            _visuals.onFrameUpdate(_gunMagazine, true, false);
            return;
        }
        _crank.clear();
        // the magazine release starts the reload; with the bolt being cycled after a shot, the reload takes over from it
        if (_releasePressed) {
            if (_scripted.isCycling()) {
                _scripted.clear();
            }
            if (!_scripted.start(snap, script)) {
                input::haptics().trigger(input::Hand::Primary, input::HapticPattern::Tick);
            }
        }
        if (snap.ammoCount == 0 && input::controllers().isPressed(input::Hand::Primary, vr::k_EButton_SteamVR_Trigger)) {
            logger::info("Manual reload: dry fire ({})", _scripted.describe());
            input::haptics().trigger(input::Hand::Primary, input::HapticPattern::Tick);
        }
        updatePouchSphere(_scripted.wantsAmmoFromPouch(), [&] {
            return _scripted.takeAmmoFromPouch(snap);
        });
        _magWellSphere.onFrameUpdate(game::WandActivationSphere::Frame{ .enabled = false }, [](const input::InputBinding&) {
            return false;
        });
        _scripted.onFrameUpdate(snap, script);
        // the magazine reload's copies keep falling; nothing of it is shown
        _gunMagazine = {};
        _visuals.onFrameUpdate(_gunMagazine, true, false);
    }

    RE::NiNode* ManualReload::updatePouchSphere(const bool canGrab, const std::function<bool()>& grab)
    {
        const auto& pouch = g_config.pouch;
        auto* pouchAnchor = updatePouchAnchor();
        // the zone's middle, for devbench (a test puts the hand there)
        _pouchWorld.reset();
        if (pouchAnchor) {
            _pouchWorld = common::MatrixUtils::localToWorldPoint(pouchAnchor->world, pouch.zoneFor(game::isInPowerArmor()).translate);
        }
        _pouchSphere.onFrameUpdate(
            game::WandActivationSphere::Frame{
                // shown, and live, only while something can be taken from it
                .enabled = pouchAnchor != nullptr && canGrab,
                .node = pouchAnchor,
                .zone = pouch.zoneFor(game::isInPowerArmor()),
                .bindings = {
                    { canGrab ? pouch.primary : input::DISABLED_BINDING, pouch.primaryHaptic },
                    { canGrab ? pouch.secondary : input::DISABLED_BINDING, pouch.secondaryHaptic },
                },
                .entryHaptic = pouch.entryHaptic,
                .showSphere = pouch.showSphere,
                .sphereStyle = &pouch.sphereStyle,
                .sphereOrientation = pouch.sphereOrientation,
                .showIcon = pouch.showIcon,
                .iconStyle = &pouch.iconStyle,
                .showBindingIcon = pouch.showBindingIcon,
                .bindingIconStyle = &pouch.bindingIconStyle,
                .config = &pouch,
            },
            [&](const input::InputBinding&) { return grab(); });
        return pouchAnchor;
    }

    void ManualReload::updateSuppression(const bool reloadButton, const bool trigger)
    {
        const auto& release = g_config.magReleaseBinding;
        const bool releaseUsable = release.type != input::ActivationType::Disabled;
        if (reloadButton && releaseUsable) {
            if (!_reloadButtonSuppressed) {
                input::suppressor().suppress(SUPPRESS_KEY, release.hand, release.button);
                _reloadButtonSuppressed = true;
                _suppressedReleaseHand = release.hand;
                _suppressedReleaseButton = release.button;
            }
        } else if (_reloadButtonSuppressed) {
            input::suppressor().release(SUPPRESS_KEY, _suppressedReleaseHand, _suppressedReleaseButton);
            _reloadButtonSuppressed = false;
        }

        if (trigger != _triggerSuppressed) {
            if (trigger) {
                input::suppressor().suppress(SUPPRESS_KEY, input::Hand::Primary, vr::k_EButton_SteamVR_Trigger);
            } else {
                input::suppressor().release(SUPPRESS_KEY, input::Hand::Primary, vr::k_EButton_SteamVR_Trigger);
            }
            _triggerSuppressed = trigger;
        }
    }

    void ManualReload::eject(const AmmoSnapshot& snap, const std::string_view why)
    {
        logger::info("Manual reload: eject ({}), {} rounds back to the ammo carried", why, snap.ammoCount);
        _chamberEmpty = snap.ammoCount == 0;
        ReloadSpike::setLoadedAmmo(snap, 0, "eject");
        input::haptics().trigger(input::Hand::Primary, input::HapticPattern::Click);
        playMagazineSound(snap.weaponFormId, ReloadScript::Kind::Eject);
        // out along the line the game's animation slides it, then it falls
        RE::NiPoint3 slideOut;
        auto* weapon = game::getWeaponNode();
        if (const auto* hold = magazineHoldFor(snap); hold && weapon) {
            slideOut = common::MatrixUtils::localToWorldPoint(weapon->world, hold->slideOut * hold->slideLength) - weapon->world.translate;
        }
        _visuals.dropFromGun(_gunMagazine, slideOut);
        setState(State::Ejected);
    }

    const ReloadScript::MagazineHold* ManualReload::magazineHoldFor(const AmmoSnapshot& snap) const
    {
        // the hold's hand is the right-handed body's left: a left-handed player's offhand is the other
        if (!_gunMagazine.object || RE::VRSettings::IsLeftHandedMode()) {
            return nullptr;
        }
        const auto* script = ReloadScripts::find(snap.weaponFormId);
        return script && script->magazineHold && script->magazineHold->slideLength > 0.0f ? &*script->magazineHold : nullptr;
    }

    MagazineSlide::Result ManualReload::updateSlide(const ReloadScript::MagazineHold& hold)
    {
        auto* weapon = game::getWeaponNode();
        // pushed by the controller: the hand drawn is placed on the magazine once it's on the slide
        const auto held = _visuals.heldByController();
        if (!weapon || !held) {
            endSlide();
            return MagazineSlide::Result::Free;
        }
        if (!_slide) {
            _slide.emplace(MagazineSlide::Point{ hold.slideOut.x, hold.slideOut.y, hold.slideOut.z }, hold.slideLength);
        }
        const auto offset = common::MatrixUtils::worldToLocalPoint(weapon->world, held->translate) - _gunMagazine.inWeapon.translate;
        const bool wasOn = _slide->isOn();
        const auto result = _slide->update({ offset.x, offset.y, offset.z });
        if (!_slide->isOn()) {
            if (wasOn) {
                logger::info("Manual reload: magazine off its slide");
                HandPlacement::release();
            }
            return result;
        }
        if (!wasOn) {
            logger::info("Manual reload: magazine on its slide, {:.1f} of {:.1f} out", _slide->along(), hold.slideLength);
            input::haptics().trigger(input::Hand::Offhand, input::HapticPattern::Tick);
        }
        // the magazine where the slide has it, and the hand on it as the animation holds it
        auto magInWeapon = _gunMagazine.inWeapon;
        const auto along = _slide->offset();
        magInWeapon.translate += RE::NiPoint3(along[0], along[1], along[2]);
        _visuals.setSlide(common::MatrixUtils::localToWorldTransform(weapon->world, magInWeapon));
        if (const auto& inWrist = _visuals.objectInWrist()) {
            const auto wristFromMagazine = common::MatrixUtils::worldToLocalTransform(*inWrist, identityTransform());
            HandPlacement::place(common::MatrixUtils::localToWorldTransform(magInWeapon, wristFromMagazine));
        }
        return result;
    }

    void ManualReload::endSlide()
    {
        if (_slide && _slide->isOn()) {
            HandPlacement::release();
        }
        _slide.reset();
    }

    void ManualReload::releaseMagazineHand()
    {
        endSlide();
        if (_twoHandedBlocked) {
            HandPlacement::blockTwoHandedHold(false);
            _twoHandedBlocked = false;
        }
    }

    bool ManualReload::grabFromPouch(const AmmoSnapshot& snap)
    {
        // a magazine comes out of the pouch only once the gun's is out
        if (_state != State::Ejected) {
            return false;
        }
        const auto carried = ReloadSpike::carriedAmmo();
        // the spare rounds: those carried and not loaded
        const auto spare = carried > snap.ammoCount ? carried - snap.ammoCount : 0;
        if (spare == 0) {
            logger::info("Manual reload: pouch empty (carried={}, loaded={})", carried, snap.ammoCount);
            input::haptics().trigger(input::Hand::Offhand, input::HapticPattern::Error);
            return false;
        }
        logger::info("Manual reload: magazine taken from the pouch (spare rounds {})", spare);
        _stateBeforeGrab = _state;
        setState(State::MagInHand);
        return true;
    }

    void ManualReload::seat(const AmmoSnapshot& snap)
    {
        _seatedAt = std::chrono::steady_clock::now();
        setState(State::Seated);
        playMagazineSound(snap.weaponFormId, ReloadScript::Kind::Insert);
        // a gun fired dry: the charging handle is next, and the gun stays empty until it's worked
        if (const auto* script = g_config.scriptedReloads && g_config.rackWhenEmpty && _chamberEmpty ? ReloadScripts::find(snap.weaponFormId) : nullptr) {
            if (_scripted.startChambering(snap, *script)) {
                input::haptics().trigger(input::Hand::Offhand, input::HapticPattern::Click);
                logger::info("Manual reload: magazine seated; the chamber is empty, the charging handle is next");
                return;
            }
        }
        const auto fill = ReloadSpike::loadableAmmo(snap);
        ReloadSpike::setLoadedAmmo(snap, fill, "magazine seated");
        input::haptics().trigger(input::Hand::Offhand, input::HapticPattern::Success);
        input::haptics().trigger(input::Hand::Primary, input::HapticPattern::Click);
    }

    bool ManualReload::isMenuOpen()
    {
        const auto* ui = RE::UI::GetSingleton();
        // a scope held to the eye is a menu too, with its own buttons, and the gun is still worked while it's open: only
        // what makes any other menu take the input counts for it
        if (game::isGameMenuTakingInput(!(ui && ui->GetMenuOpen("ScopeMenu")))) {
            return true;
        }
        // the Pip-Boy on the wrist and the favorites wheel don't pause the game, but their buttons are their own (grip
        // puts the weapon away on the wheel)
        return ui && (ui->GetMenuOpen("PipboyMenu") || ui->GetMenuOpen("FavoritesMenu") || ui->GetMenuOpen("LooksMenu"));
    }

    RE::NiNode* ManualReload::updatePouchAnchor()
    {
        // the hip joint of the off side (the top of its thigh bone), turned with the pelvis, as the player's body has
        // them this frame (FRIK poses it): the leg's own turn would swing the pouch with every step
        const bool leftHanded = RE::VRSettings::IsLeftHandedMode();
        const auto hip = game::Skelly::findBoneWorldTransform(leftHanded ? "RLeg_Thigh" : "LLeg_Thigh");
        const auto pelvis = game::Skelly::findBoneWorldTransform("Pelvis");
        if (!hip || !pelvis) {
            logger::sampleWarn(10000, "Manual reload: no hip bone in the player's skeleton; the ammo pouch is off");
            return nullptr;
        }
        if (!_pouchAnchor) {
            // never attached to the scene: the zone only reads its world transform
            _pouchAnchor = RE::NiPointer<RE::NiNode>(new RE::NiNode(0));
        }
        // the joint is inside the thigh: push the pouch out to the outside of the hip, level, along the line from the
        // pelvis's center through the joint (bone positions only, so the bones' axes don't matter)
        auto outward = hip->translate - pelvis->translate;
        outward.z = 0.0f;
        const float length = std::sqrt(outward.x * outward.x + outward.y * outward.y);
        auto position = hip->translate;
        if (length > 0.001f) {
            const float hipOutward = game::isInPowerArmor() ? g_config.pouchHipOutwardPA : g_config.pouchHipOutward;
            position += outward * (hipOutward * pelvis->scale / length);
        }
        _pouchAnchor->world.translate = position;
        _pouchAnchor->world.rotate = pelvis->rotate;
        _pouchAnchor->world.scale = pelvis->scale;
        return _pouchAnchor.get();
    }

    RE::NiNode* ManualReload::updateMagWellAnchor(const AmmoSnapshot& snap)
    {
        auto* weapon = game::getWeaponNode();
        if (!weapon) {
            _gunMagazine = {};
            return nullptr;
        }
        RE::NiAVObject* magNode = nullptr;
        std::string_view magNodeName;
        for (const auto name : MAG_NODE_NAMES) {
            if ((magNode = RE::NiNodeUtils::FindObject(weapon, name))) {
                magNodeName = name;
                break;
            }
        }

        // the node is the magazine's mount, its top, inside the gun (in the grip, on a pistol): the magazine goes in at
        // its other end, below the mount by its length, which the mesh's bound radius gives (the bound is centered on
        // the mount, so it gives no direction: magazines go in from below the gun)
        RE::NiPoint3 magWellPoint;
        bool magEndFound = false;
        float magLength = 0.0f;
        if (magNode) {
            const float radius = magNode->worldBound.fRadius / (std::max)(weapon->world.scale, 0.001f);
            magEndFound = radius > 1.0f && radius < 40.0f;
            magLength = magEndFound ? (std::min)(radius, MAX_MAG_LENGTH) : 0.0f;
            const auto mountLocal = common::MatrixUtils::worldToLocalPoint(weapon->world, magNode->world.translate);
            magWellPoint = common::MatrixUtils::localToWorldPoint(weapon->world, mountLocal + RE::NiPoint3(0.0f, 0.0f, -magLength));
        } else {
            magWellPoint = common::MatrixUtils::localToWorldPoint(weapon->world, FALLBACK_MAG_WELL_OFFSET);
        }

        // a vanilla magazine's open end, measured from its mesh, through its shape's own transform
        const RE::NiAVObject* magShape = nullptr;
        if (magNode) {
            const auto end = findMagazineEnd(magNode, magShape);
            if (end) {
                magWellPoint = *end;
            }
        }

        // the magazine to show and hide: all its shapes, under the child of the mount that holds the one measured.
        // Measured while it shows; while hidden, from that measure, as the engine may leave a hidden object where it was
        _gunMagazine = {};
        if (magShape) {
            auto* magazine = const_cast<RE::NiAVObject*>(magShape);
            while (magazine->parent && magazine->parent != magNode) {
                magazine = magazine->parent;
            }
            if (!magazine->parent) {
                magazine = const_cast<RE::NiAVObject*>(magShape);
            } else if (magazine == magShape && onlyMagazinePieces(magNode, magShape)) {
                // the magazine's shapes hang from the mount itself (the pipe guns' P-Mag holds the magazine, a casing
                // and a bullet): the whole mount is the magazine, its rounds with it
                magazine = magNode;
            }
            if (!_visuals.isHidden(magazine)) {
                _measuredMagazine.reset(magazine);
                _measuredFormId = snap.weaponFormId;
                _measured.inWeapon = common::MatrixUtils::worldToLocalTransform(weapon->world, magazine->world);
                _measured.centerInMagazine = common::MatrixUtils::worldToLocalPoint(magazine->world, magShape->worldBound.center);
                _magEndInWeapon = common::MatrixUtils::worldToLocalPoint(weapon->world, magWellPoint);
            } else if (_measuredMagazine.get() == magazine && _measuredFormId == snap.weaponFormId) {
                magWellPoint = common::MatrixUtils::localToWorldPoint(weapon->world, _magEndInWeapon);
            }
            if (_measuredMagazine.get() == magazine) {
                _gunMagazine = _measured;
                _gunMagazine.object = magazine;
                _gunMagazine.formId = snap.weaponFormId;
                const std::string_view shapeName = magShape->name.c_str();
                _gunMagazine.key = std::string(shapeName.substr(0, shapeName.rfind(':')));
            }
        }

        // a well set by hand for this weapon wins over the guess
        _weaponKey = weaponKey(snap, weapon);
        const auto set = g_config.magWellOverrides.find(_weaponKey);
        if (set != g_config.magWellOverrides.end()) {
            magWellPoint = common::MatrixUtils::localToWorldPoint(weapon->world, set->second);
        }

        // once a weapon, when its mesh is there (a weapon just drawn has none yet): where its well went and, to find
        // the names of one that has none, the mesh's nodes
        if (snap.weaponFormId != _magWellLoggedFormId && !weapon->children.empty()) {
            _magWellLoggedFormId = snap.weaponFormId;
            if (set != g_config.magWellOverrides.end()) {
                logger::info("Manual reload: '{}' ({}) mag well set by hand at [{:.1f}, {:.1f}, {:.1f}] (weapon space)",
                    snap.weaponName,
                    _weaponKey,
                    set->second.x,
                    set->second.y,
                    set->second.z);
            } else if (magShape) {
                const auto local = common::MatrixUtils::worldToLocalPoint(weapon->world, magWellPoint);
                logger::info("Manual reload: '{}' mag well at the open end of its magazine '{}', from the mesh table, at [{:.1f}, {:.1f}, {:.1f}] (weapon space)",
                    snap.weaponName,
                    magShape->name.c_str(),
                    local.x,
                    local.y,
                    local.z);
            } else if (magNode) {
                const auto local = common::MatrixUtils::worldToLocalPoint(weapon->world, magWellPoint);
                const auto mountLocal = common::MatrixUtils::worldToLocalPoint(weapon->world, magNode->world.translate);
                logger::info(
                    "Manual reload: '{}' magazine at its mesh's '{}' node, mount [{:.1f}, {:.1f}, {:.1f}], bound radius {:.1f}; mag well {} {:.1f} below, at "
                    "[{:.1f}, {:.1f}, {:.1f}] (weapon space). The magazine's mesh:",
                    snap.weaponName,
                    magNodeName,
                    mountLocal.x,
                    mountLocal.y,
                    mountLocal.z,
                    magNode->worldBound.fRadius,
                    magEndFound ? "the magazine's length" : "at the mount (no usable bound),",
                    magLength,
                    local.x,
                    local.y,
                    local.z);
                logMagazineMesh(weapon, magNode);
            } else {
                logger::warn("Manual reload: '{}' has no magazine node; the mag well is a guess under the weapon. Its nodes:", snap.weaponName);
                logWeaponNodes(weapon);
            }
        }

        // a magazine that slides in seats only along its slide: the zone is where the hand is as the slide starts (the
        // magazine at the line's open end, held as the animation holds it), whatever the mesh table or a well set by hand
        // says; the magazine's middle there without the hold's bone
        if (const auto* hold = magazineHoldFor(snap)) {
            auto atOpen = _gunMagazine.inWeapon;
            atOpen.translate += hold->slideOut * hold->slideLength;
            auto point = common::MatrixUtils::localToWorldPoint(atOpen, _gunMagazine.centerInMagazine);
            // the hold the hand has the magazine by: the one in hand, else the animation's if it fits the magazine
            auto objectInWrist = _visuals.objectInWrist();
            if (!objectInWrist && _state != State::MagInHand && _lastHoldCheckedFormId != snap.weaponFormId) {
                _lastHoldCheckedFormId = snap.weaponFormId;
                _animationHold = MagazineVisuals::animationHold(weapon, _gunMagazine, *hold);
            }
            if (!objectInWrist) {
                objectInWrist = _animationHold;
            }
            const auto* wand = game::getOffhandWandNode();
            const auto drawnWrist = game::Skelly::findBoneWorldTransform("LArm_Hand");
            if (objectInWrist) {
                const auto wrist = common::MatrixUtils::localToWorldTransform(atOpen, common::MatrixUtils::worldToLocalTransform(*objectInWrist, identityTransform()));
                // the controller, not the wrist FRIK draws a few units from it: as the controller is in the drawn wrist's
                // space while FRIK draws the hand at it
                if (wand && drawnWrist && !HandPlacement::isPlacing()) {
                    _wandInWrist = common::MatrixUtils::worldToLocalPoint(*drawnWrist, wand->world.translate);
                }
                point = _wandInWrist ? common::MatrixUtils::localToWorldPoint(wrist, *_wandInWrist) : wrist.translate;
            } else if (const auto knuckle = game::Skelly::findBoneWorldTransform("LArm_Finger31"); wand && drawnWrist && knuckle) {
                // held in the palm: the controller is as far from the magazine's middle as it is from the palm
                const auto palm = (drawnWrist->translate + knuckle->translate) * 0.5f;
                point += common::MatrixUtils::worldToLocalPoint(weapon->world, wand->world.translate) - common::MatrixUtils::worldToLocalPoint(weapon->world, palm);
            }
            magWellPoint = common::MatrixUtils::localToWorldPoint(weapon->world, point);

            // once a gun: how its magazine and the animation's bone line up, to check a hold that lands off the gun
            if (snap.weaponFormId != _slideLoggedFormId) {
                _slideLoggedFormId = snap.weaponFormId;
                std::string chain;
                for (const RE::NiAVObject* up = _gunMagazine.object; up && up != weapon; up = up->parent) {
                    const auto p = common::MatrixUtils::worldToLocalPoint(weapon->world, up->world.translate);
                    chain += std::format("{}'{}' [{:.1f}, {:.1f}, {:.1f}]", chain.empty() ? "" : " < ", up->name.c_str(), p.x, p.y, p.z);
                }
                const auto* bone = RE::NiNodeUtils::FindNode(weapon, "WeaponMagazine");
                const auto boneAt = bone ? common::MatrixUtils::worldToLocalPoint(weapon->world, bone->world.translate) : RE::NiPoint3();
                const auto inBone = MagazineVisuals::inMagazineBone(weapon, _gunMagazine);
                logger::info(
                    "Manual reload: '{}' slide: magazine {}; WeaponMagazine bone {} at [{:.1f}, {:.1f}, {:.1f}], the animation's rest [{:.1f}, {:.1f}, {:.1f}]; magazine in the "
                    "bone [{:.1f}, {:.1f}, {:.1f}]; zone at [{:.1f}, {:.1f}, {:.1f}] (weapon space)",
                    snap.weaponName,
                    chain,
                    bone ? "found" : "missing",
                    boneAt.x,
                    boneAt.y,
                    boneAt.z,
                    hold->slideRest.x,
                    hold->slideRest.y,
                    hold->slideRest.z,
                    inBone ? inBone->translate.x : 0.0f,
                    inBone ? inBone->translate.y : 0.0f,
                    inBone ? inBone->translate.z : 0.0f,
                    point.x,
                    point.y,
                    point.z);
            }
        }

        if (!_magWellAnchor) {
            // never attached to the scene: the zone only reads its world transform
            _magWellAnchor = RE::NiPointer<RE::NiNode>(new RE::NiNode(0));
        }
        // turned with the weapon, whose axes the zone's offset is in; at the magazine's open end if the mesh has one
        _magWellAnchor->world.rotate = weapon->world.rotate;
        _magWellAnchor->world.scale = weapon->world.scale;
        _magWellAnchor->world.translate = magWellPoint;
        return _magWellAnchor.get();
    }

    std::optional<RE::NiPoint3> ManualReload::findMagazineEnd(const RE::NiAVObject* object, const RE::NiAVObject*& shape)
    {
        if (!object) {
            return std::nullopt;
        }
        // an add-on's magazine first, then the built-in table
        auto end = MagazineAddons::find(object->name.c_str());
        if (!end) {
            end = vreload::findMagazineEnd(object->name.c_str());
        }
        if (end && !const_cast<RE::NiAVObject*>(object)->IsNode()) {
            shape = object;
            return common::MatrixUtils::localToWorldPoint(object->world, *end);
        }
        if (const auto* node = const_cast<RE::NiAVObject*>(object)->IsNode()) {
            for (const auto& child : node->children) {
                if (auto found = findMagazineEnd(child.get(), shape)) {
                    return found;
                }
            }
        }
        return std::nullopt;
    }

    std::string ManualReload::weaponKey(const AmmoSnapshot& snap, RE::NiNode* weapon)
    {
        // the form ID, and the grip's mesh, which tells apart a weapon's builds (the pipe pistol from the pipe rifle); as a
        // bare TOML key: letters, digits, '_' and '-'
        std::string key = std::format("{:08X}", snap.weaponFormId);
        if (const auto* grip = RE::NiNodeUtils::GetFirstChild(RE::NiNodeUtils::FindNode(weapon, "P-Grip"))) {
            key += '_';
            for (const char c : std::string_view(grip->name.c_str())) {
                key += std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' ? c : '_';
            }
        }
        return key;
    }

    void ManualReload::setMagWellHere(const AmmoSnapshot& snap)
    {
        auto* weapon = game::getWeaponNode();
        const auto* offhand = game::getOffhandWandNode();
        if (!weapon || !offhand || _weaponKey.empty()) {
            return;
        }
        const auto local = common::MatrixUtils::worldToLocalPoint(weapon->world, offhand->world.translate);
        g_config.saveMagWellOverride(_weaponKey, local);
        logger::info("Manual reload: mag well of '{}' ({}) set by hand at [{:.1f}, {:.1f}, {:.1f}] (weapon space)", snap.weaponName, _weaponKey, local.x, local.y, local.z);
        // the hand is at the well: the magazine goes in
        seat(snap);
    }

    bool ManualReload::isOffhandAtMagWell(const RE::NiNode* parent)
    {
        const auto* offhand = game::getOffhandWandNode();
        if (!parent || !offhand) {
            return false;
        }
        const auto& zone = g_config.magWell.zoneFor(game::isInPowerArmor());
        const auto center = common::MatrixUtils::localToWorldPoint(parent->world, zone.translate);
        const float radius = zone.scale * parent->world.scale * SPHERE_BASE_RADIUS;
        const auto delta = offhand->world.translate - center;
        return delta.x * delta.x + delta.y * delta.y + delta.z * delta.z <= radius * radius;
    }
}
