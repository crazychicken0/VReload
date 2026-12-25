#include "ScriptedReload.h"

#include "Config.h"
#include "GameSound.h"
#include "HandPlacement.h"
#include "ReloadHints.h"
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
    // how near the part's grab point the palm squeezes grip to take it, and how far from its path it lets go
    constexpr float GRAB_RADIUS = 9.0f;
    constexpr float LOSE_DISTANCE = 30.0f;
    // a hand already holding the gun by the part (a pump) as it fires: taken this much further along it, as it is long
    constexpr float HELD_LONGEST = 12.0f;
    // a part that goes this much of its way along the barrel slides on the gun, as a pump
    constexpr float ALONG_BARREL = 0.9f;
    // the gun turns back to the gun hand when another mod's two-handed hold ends: the hand's way counts from after it
    constexpr std::chrono::milliseconds HELD_SETTLE{ 80 };
    // a step is done this near its path's end
    constexpr float DONE = 0.95f;
    // an insert: the last stretch of its path the ammo slides along, and how near its start the ammo is taken onto it
    constexpr float ENTRY_LENGTH = 10.0f;
    constexpr float ENTRY_RADIUS = 9.0f;
    // the shortest an eject or a short move plays, seconds
    constexpr float SHORTEST_PLAY = 0.25f;
    // how far an ejected part slides out before it falls (the rest of its path is the animation's hand carrying it away)
    constexpr float EJECT_LENGTH = 8.0f;
    // a move shorter than this (a latch, a lever's click) plays by itself once the hand takes the part
    constexpr float SHORT_MOVE = 1.5f;
    // how far a slide locked back is pulled to free it, and how far until it slips out of the hand
    constexpr float PULL_TO_FREE = 1.2f;
    constexpr float PULL_SLIPS = 6.0f;
    // a load step (loose rounds, no part) takes them at the chamber from this near
    constexpr float LOAD_RADIUS = 12.0f;
    // a closing step (the barrels up, the cylinder in) plays by itself in this long once the gun is flicked
    constexpr float FLICK_PLAY = 0.15f;

    // where the offhand holds a gun still, in the weapon's space: ahead of the gun hand, this near the barrel
    constexpr float STEADY_FROM = 8.0f;
    constexpr float STEADY_TO = 50.0f;
    constexpr float STEADY_RADIUS = 11.0f;
    const RE::NiPoint3 STEADY_AT(0.0f, 24.0f, -2.0f);
    // once it holds the gun, how much further off it may be before it has let go
    constexpr float STEADY_LOOSE = 8.0f;
    // the offhand comes to rest on the gun this long before the hands' distance counts
    constexpr std::chrono::milliseconds STEADY_SETTLE{ 200 };
    // with rounds in, the lever pushed this far ends the loading
    constexpr float LEVER_MOVES_ON = 0.3f;
    // a gun with more rounds than this (a legendary that never runs out) takes several at a time
    constexpr std::uint32_t MOST_ROUNDS_ONE_BY_ONE = 10;

    using Kind = vreload::ReloadScript::Kind;

    // the offhand's grip, hidden from the game and other mods while a reload runs: it works the gun's parts, and FRIK
    // would take it for holding the gun with both hands (the gun would turn to the hand, and the part with it)
    constexpr auto SUPPRESS_KEY = "VReload_ScriptedReload";

    void suppressOffhandGrip(const bool suppress)
    {
        if (suppress) {
            f4cf::input::suppressor().suppress(SUPPRESS_KEY, f4cf::input::Hand::Offhand, vr::k_EButton_Grip);
        } else {
            f4cf::input::suppressor().release(SUPPRESS_KEY);
        }
    }

    const char* kindName(const Kind kind)
    {
        switch (kind) {
        case Kind::Move:
            return "move";
        case Kind::Eject:
            return "eject";
        case Kind::Insert:
            return "insert";
        }
        return "?";
    }

    RE::NiPoint3 toPoint(const vreload::ReloadPath::Point& p)
    {
        return RE::NiPoint3(p[0], p[1], p[2]);
    }

    vreload::ReloadPath::Point fromPoint(const RE::NiPoint3& p)
    {
        return { p.x, p.y, p.z };
    }

    float distanceBetween(const RE::NiPoint3& a, const RE::NiPoint3& b)
    {
        const auto d = a - b;
        return std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    }

    // the part's node on the gun: a recorded name "Name#2" is the second of that name, which isn't looked for
    RE::NiAVObject* findPart(RE::NiNode* weapon, const std::string& name)
    {
        if (name.find('#') != std::string::npos) {
            return nullptr;
        }
        return RE::NiNodeUtils::FindNode(weapon, name);
    }

    // an object under another by its name, without a shape's ":n"
    RE::NiAVObject* findNamed(RE::NiAVObject* object, const std::string_view name)
    {
        const std::string_view own = object->name.c_str() ? object->name.c_str() : "";
        if (own.substr(0, own.find(':')) == name) {
            return object;
        }
        if (auto* node = object->IsNode()) {
            for (auto& child : node->children) {
                if (auto* found = child ? findNamed(child.get(), name) : nullptr) {
                    return found;
                }
            }
        }
        return nullptr;
    }

    // the first shape of an object, itself one or a node
    RE::NiAVObject* firstShape(RE::NiAVObject* object)
    {
        if (object->IsGeometry()) {
            return object;
        }
        if (auto* node = object->IsNode()) {
            for (auto& child : node->children) {
                if (auto* found = child ? firstShape(child.get()) : nullptr) {
                    return found;
                }
            }
        }
        return nullptr;
    }

    bool gripDown()
    {
        return input::controllers().isPressHeldDown(input::Hand::Offhand, vr::k_EButton_Grip);
    }

    // a step of the bolt (a bolt action's handle, a charging handle, a slide), or of what works it (a lever)
    bool isBoltMove(const vreload::ReloadScript::Step& step)
    {
        return step.kind == Kind::Move && (step.driver == "WeaponBolt" || step.cycles);
    }
}

namespace vreload
{
    const ReloadScript::Step* ScriptedReload::eachStep(const ReloadScript& script)
    {
        const auto step = std::ranges::find_if(script.steps, [](const auto& s) {
            return s.kind == Kind::Insert && s.each;
        });
        return g_config.loadEachRound && step != script.steps.end() ? &*step : nullptr;
    }

    bool ScriptedReload::hasLoadingGate(const ReloadScript& script)
    {
        const auto* each = eachStep(script);
        if (!each) {
            return false;
        }
        // or after an empty gun's bolt was worked, its first round put into the chamber: shut again, it is a gate too
        const std::span before(script.steps.data(), each);
        return before.empty() || (isBoltMove(before.back()) && before.back().closes && std::ranges::all_of(before, [](const auto& s) {
            return s.kind == Kind::Insert || (isBoltMove(s) && !s.opens);
        }));
    }

    bool ScriptedReload::takesRoundAnytime(const AmmoSnapshot& snap, const ReloadScript& script)
    {
        return hasLoadingGate(script) && snap.ammoCount < ReloadSpike::loadableAmmo(snap);
    }

    bool ScriptedReload::start(const AmmoSnapshot& snap, const ReloadScript& script)
    {
        // with rounds left, a gun with a loading gate needs only more of them
        const bool more = snap.ammoCount > 0 && hasLoadingGate(script);
        return startAt(snap, script, more ? static_cast<std::size_t>(eachStep(script) - script.steps.data()) : 0);
    }

    std::optional<std::size_t> ScriptedReload::chamberingStep(const ReloadScript& script)
    {
        std::size_t lastInsert = script.steps.size();
        for (std::size_t i = 0; i < script.steps.size(); ++i) {
            if (script.steps[i].kind == Kind::Insert) {
                lastInsert = i;
            }
        }
        if (lastInsert == script.steps.size()) {
            return std::nullopt;
        }
        for (std::size_t i = lastInsert + 1; i < script.steps.size(); ++i) {
            if (isBoltMove(script.steps[i])) {
                return i;
            }
        }
        return std::nullopt;
    }

    bool ScriptedReload::startChambering(const AmmoSnapshot& snap, const ReloadScript& script)
    {
        const auto step = chamberingStep(script);
        if (!step || !startAt(snap, script, *step)) {
            return false;
        }
        _chamberStep = step;
        return true;
    }

    void ScriptedReload::showBoltLockedBack(const ReloadScript* script)
    {
        const auto step = script ? chamberingStep(*script) : std::nullopt;
        auto* weapon = game::getWeaponNode();
        auto* parent = MagazineVisuals::copiesParent();
        // a charge that opens the bolt first (the submachine gun's) starts with it forward
        // the WeaponBolt, or on some modded guns the part that does its work
        const auto name = step ? script->steps[*step].driver : std::string();
        auto* original = step && script->steps[*step].closes && weapon && parent && script->parts.contains(name) ? findPart(weapon, name) : nullptr;
        if (_boltLockedBack && (!original || name != _lockedBolt || _shown[_lockedBolt].original.get() != original)) {
            auto& shown = _shown[_lockedBolt];
            if (shown.original) {
                RE::NiNodeUtils::SetVisible(shown.original.get(), !shown.keptHidden);
            }
            MagazineVisuals::detach(shown.copy.get());
            _shown.erase(_lockedBolt);
            _boltLockedBack = false;
            _status.boltLockedBack = false;
        }
        if (!original) {
            return;
        }
        auto& shown = _shown[name];
        if (!shown.original) {
            shown.original.reset(original);
            shown.copy = MagazineVisuals::copy(original, false);
        }
        if (!shown.copy) {
            return;
        }
        if (!_boltLockedBack) {
            _boltLockedBack = true;
            _lockedBolt = name;
            _status.boltLockedBack = true;
            logger::info("Scripted reload: '{}' is empty, its slide locked back", script->gun);
        }
        // where the charge takes it from, so it doesn't jump when the magazine seats
        RE::NiNodeUtils::SetVisible(original, false);
        MagazineVisuals::place(shown.copy.get(), parent, common::MatrixUtils::localToWorldTransform(weapon->world, script->parts.at(name).at(script->steps[*step].t0).pose));
    }

    bool ScriptedReload::hasBoltCycle(const ReloadScript& script)
    {
        // the pipe revolver sends the bolt's event for its hammer, and its WeaponBolt is the cylinder, which opens
        return std::ranges::any_of(script.steps, isBoltMove) && std::ranges::none_of(script.steps, [](const auto& step) {
            return isBoltMove(step) && step.opens;
        });
    }

    bool ScriptedReload::startCycling(const AmmoSnapshot& snap, const ReloadScript& script)
    {
        const auto first = std::ranges::find_if(script.steps, isBoltMove);
        if (_running || first == script.steps.end()) {
            return false;
        }
        logger::info("Scripted reload: '{}' fired; the bolt is to be worked before the next shot ({} rounds left)", script.gun, snap.ammoCount);
        return startAt(snap, script, static_cast<std::size_t>(first - script.steps.begin()), true);
    }

    bool ScriptedReload::startAt(const AmmoSnapshot& snap, const ReloadScript& script, const std::size_t firstStep, const bool cycling)
    {
        if (_running || firstStep >= script.steps.size()) {
            return false;
        }
        clear();
        _cycling = cycling;
        _running = true;
        _formId = snap.weaponFormId;
        _step = firstStep;
        _progress = 0.0f;
        _soundsPlayed = 0;
        _flicked = false;
        _slap.reset();
        _pulled = false;
        _grabOffset.reset();
        _grabbed = false;
        // neither is followed while no reload runs: a grip still squeezed (on the magazine just seated) is not a new
        // press, and the gun's turn since the last reload is not a flick
        _gripWasDown = true;
        _hasLastRotation = false;
        _ammoInHand = false;
        _ammoEngaged = false;
        _startedWithRounds = snap.ammoCount > 0;
        _stepStart = std::chrono::steady_clock::now();
        _inserted = false;
        _ammoOut = false;
        _waitingOnInsert = script.steps[_step].kind == Kind::Insert;
        // a bolt cycled keeps its rounds: ManualReload holds the trigger back until it closes
        const auto* each = _cycling ? nullptr : eachStep(script);
        _each = each != nullptr;
        _canFire = _each && _startedWithRounds && each == &script.steps[_step];
        // rounds one at a time: the gun keeps the ones it has
        if (!_cycling && !_each) {
            ReloadSpike::setLoadedAmmo(snap, 0, "reload started");
        }
        _lever.reset();
        _steadied = false;
        _gunHeld = HandPlacement::isGunHeldByBoth();
        if (auto* weapon = game::getWeaponNode(); _gunHeld && weapon && RockCompat::isHandMod()) {
            const auto palm = offhandInWeapon(weapon);
            if (const auto* wand = game::getOffhandWandNode(); wand && palm) {
                _palmInWand = common::MatrixUtils::worldToLocalPoint(wand->world, common::MatrixUtils::localToWorldPoint(weapon->world, *palm));
            }
        }
        if (_cycling) {
            takeHeldPart(script);
        }
        updateGunHandStep(script);
        input::haptics().trigger(input::Hand::Primary, input::HapticPattern::Click);

        // the ammo part, for its copy in hand and the ones that fall: the driver of the eject or insert
        _ammoPart = {};
        for (const auto& step : script.steps) {
            if (step.kind != Kind::Move && !step.driver.empty()) {
                const auto part = script.parts.find(step.driver);
                if (auto* weapon = game::getWeaponNode(); weapon && part != script.parts.end() && !part->second.keys.empty()) {
                    _ammoPart.object = findPart(weapon, step.driver);
                    _ammoPart.inWeapon = part->second.keys.front().pose;
                    _ammoPart.centerInMagazine = part->second.point;
                    if (step.kind == Kind::Insert || script.ammoInWrist) {
                        _ammoPart.inWrist = script.ammoInWrist;
                    }
                }
                break;
            }
        }
        // one round, as the gun's own mesh of it
        if (auto* weapon = game::getWeaponNode(); weapon && each && !each->round.empty()) {
            if (auto* round = findNamed(weapon, each->round)) {
                _ammoPart.object = round;
                _ammoPart.key = each->round;
                _ammoPart.inWeapon = common::MatrixUtils::worldToLocalTransform(weapon->world, round->world);
                if (auto* shape = firstShape(round)) {
                    const auto center = common::MatrixUtils::localToWorldPoint(shape->world, shape->IsGeometry()->GetRuntimeData().modelBound.center);
                    _ammoPart.centerInMagazine = common::MatrixUtils::worldToLocalPoint(round->world, center);
                }
            } else {
                logger::warn("Scripted reload: '{}' has no '{}' to show in the hand", script.gun, each->round);
            }
        }
        logger::info("Scripted reload: '{}' started at step {} of {} ({} rounds left), {}", script.gun, _step + 1, script.steps.size(), snap.ammoCount, describe());
        return true;
    }

    void ScriptedReload::takeHeldPart(const ReloadScript& script)
    {
        const auto& step = script.steps[_step];
        auto* weapon = game::getWeaponNode();
        const auto palm = weapon ? offhandInWeapon(weapon) : std::nullopt;
        // the gun held by both hands, its grip may be a toggle: not squeezed now
        if (!palm || !(gripDown() || _gunHeld) || step.gunHand || step.degrees > 0.0f) {
            return;
        }
        // a bolt's handle is lifted aside: only a hand on the handle has it, not one that holds the gun ahead of it, and the
        // gun is let go by that hand, as it would turn along with it
        const auto way = toPoint(step.path.at(1.0f)) - toPoint(step.path.at(0.0f));
        const bool alongBarrel = std::abs(way.y) >= ALONG_BARREL * way.Length();
        if (!alongBarrel && _gunHeld && (_palmInWand || !gripDown())) {
            return; // ROCK's hold, or a toggled one, is the gun's, however near the handle the hand is
        }
        float reach = 0.0f;
        if (const auto* part = alongBarrel ? findPart(weapon, step.driver) : nullptr) {
            reach = (std::min)(HELD_LONGEST, part->worldBound.fRadius / (std::max)(weapon->world.scale, 1e-3f));
        }
        auto away = *palm - toPoint(step.path.at(0.0f));
        away.y -= std::clamp(away.y, -reach, reach);
        if (away.Length() >= GRAB_RADIUS) {
            return;
        }
        _grabbed = true;
        _gunHeld = _gunHeld && alongBarrel;
        if (_gunHeld && _palmInWand) {
            // both as drawn: ROCK turns the gun late in the frame, so the weapon now and the wrist may not belong together
            if (const auto& wrist = HandPlacement::drawnWristInWeapon(); wrist && !RE::VRSettings::IsLeftHandedMode()) {
                _heldWrist = *wrist;
                _heldPartAt = toPoint(step.path.at(0.0f));
            }
        }
        _heldFrom = std::chrono::steady_clock::now() + (_gunHeld ? std::chrono::milliseconds(0) : HELD_SETTLE);
        logger::info("Scripted reload: the {} is in the hand already{}", step.driver, _gunHeld ? ", the gun held by both" : "");
    }

    void ScriptedReload::updateGunHeld(const ReloadScript& script)
    {
        if (!_gunHeld) {
            if (!_grabbed) {
                _palmInWand.reset();
            }
            return;
        }
        const bool squeezed = gripDown() && !_gripWasDown;
        if (!squeezed && (gripDown() || HandPlacement::isGunHeldByBoth())) {
            return;
        }
        // let go; or, its grip a toggle, squeezed again: that takes the part the hand is at, as any squeeze does
        logger::info("Scripted reload: the offhand let go of the gun{}", squeezed ? " (squeezed again)" : "");
        _gunHeld = false;
        _grabbed = false;
        releaseHeldPart();
        updateGunHandStep(script);
    }

    std::optional<RE::NiPoint3> ScriptedReload::workingPalm(const RE::NiNode* weapon) const
    {
        if (const auto* wand = _palmInWand ? game::getOffhandWandNode() : nullptr) {
            return common::MatrixUtils::worldToLocalPoint(weapon->world, common::MatrixUtils::localToWorldPoint(wand->world, *_palmInWand));
        }
        return offhandInWeapon(weapon);
    }

    void ScriptedReload::placeOnHeldPart(const ReloadScript::Step& step)
    {
        if (!_gunHeld || !_grabbed || !_heldWrist || step.kind != Kind::Move) {
            releaseHeldPart();
            return;
        }
        auto wrist = *_heldWrist;
        wrist.translate += toPoint(step.path.at(_progress)) - _heldPartAt;
        HandPlacement::place(wrist, true);
        _onHeldPart = true;
    }

    void ScriptedReload::releaseHeldPart()
    {
        if (_onHeldPart) {
            HandPlacement::release();
            _onHeldPart = false;
        }
    }

    void ScriptedReload::onFrameUpdate(const AmmoSnapshot& snap, const ReloadScript& script)
    {
        const auto now = std::chrono::steady_clock::now();
        if (now - _lastFrame > std::chrono::milliseconds(100)) {
            _hasLastRotation = false; // a pause (a menu): the gun's turn over it is not a flick
        }
        _frameTime = _lastFrame.time_since_epoch().count() == 0 ? std::chrono::steady_clock::duration{}
                                                                : (std::min)(now - _lastFrame, std::chrono::steady_clock::duration(std::chrono::milliseconds(100)));
        _lastFrame = now;
        if (_running && snap.weaponFormId != _formId) {
            clear();
        }
        auto* weapon = game::getWeaponNode();
        updateStatus(script, weapon);
        if (!_running || !weapon || _step >= script.steps.size()) {
            _ammoVisuals.onFrameUpdate(_ammoPart, true, false);
            _gripWasDown = gripDown();
            return;
        }

        updateGunHeld(script);
        const auto& step = script.steps[_step];
        const float turnSpeed = gunTurnSpeed(weapon);
        // the charge after a magazine is begun by hand: seating one turns the gun as fast as a flick
        if (step.closes && !step.gunHand && step.kind == Kind::Move && _chamberStep != _step && !step.springs && !_flicked && !_grabbed && turnSpeed >= g_config.flickSpeed) {
            _flicked = true;
            logger::info("Scripted reload: the {} closed with a flick ({:.0f} degrees a second)", step.driver, turnSpeed);
        }
        // a lever gun with no hand to steady it: flicked round, its lever swings open and shut
        if (step.gunHand && !_flicked && !isSteadied(weapon, _steadied) && turnSpeed >= g_config.flickSpeed) {
            _flicked = true;
            logger::info("Scripted reload: the {} thrown with a flick ({:.0f} degrees a second)", step.driver, turnSpeed);
        }
        // a charging handle let go: its spring takes it home
        if (step.springs && !_flicked && !_grabbed && !isLockedBack(script)) {
            _flicked = true;
        }
        switch (step.kind) {
        case Kind::Eject: {
            // slides out as the animation has it, then falls (finishStep)
            const float out = step.path.progressWithLengthTravelled(EJECT_LENGTH);
            const float span = (std::max)(SHORTEST_PLAY, (step.t1 - step.t0) * step.path.timeAt(out));
            _progress = (std::min)(out, out * std::chrono::duration<float>(now - _stepStart).count() / span);
            break;
        }
        case Kind::Move:
            if (_flicked) {
                _progress = (std::min)(1.0f, _progress + std::chrono::duration<float>(_frameTime).count() / FLICK_PLAY);
            } else if (playsByItself(script)) {
                // the latch let go (the reload button): the barrels or the cylinder fall open by themselves, as does the
                // latch's own move before them (the pipe revolver's, behind the cylinder, in the gun hand's reach)
                _progress = (std::min)(1.0f, _progress + std::chrono::duration<float>(_frameTime).count() / (std::max)(SHORTEST_PLAY, step.t1 - step.t0));
            } else if (step.gunHand) {
                updateLever(step, weapon);
            } else {
                updateMove(script, step, weapon);
            }
            break;
        case Kind::Insert:
            updateInsert(step, weapon, script);
            if (_each && step.each && !_ammoInHand) {
                const auto at = _step;
                updateMoveOn(snap, script, weapon, turnSpeed);
                if (!_running || _step != at) {
                    _gripWasDown = gripDown();
                    return;
                }
            }
            break;
        }
        playSounds(step, _progress, _progress > 0.02f);

        poseParts(script, animationTime(script));
        placeOnHeldPart(step);
        _ammoVisuals.onFrameUpdate(_ammoPart, true, _ammoInHand && !_ammoEngaged);

        const float done = step.kind == Kind::Eject ? step.path.progressWithLengthTravelled(EJECT_LENGTH) : DONE;
        if (_progress >= done - 1e-4f) {
            finishStep(snap, script);
        }
        _gripWasDown = gripDown();
        showHints(script, weapon);
    }

    bool ScriptedReload::isLockedBack(const ReloadScript& script) const
    {
        return script.steps[_step].springs && (_step == 0 || !isBoltMove(script.steps[_step - 1]));
    }

    bool ScriptedReload::playsByItself(const ReloadScript& script) const
    {
        const auto& step = script.steps[_step];
        return step.opens || (!step.closes && _step + 1 < script.steps.size() && script.steps[_step + 1].opens);
    }

    bool ScriptedReload::isAtHammer(const ReloadScript& script) const
    {
        return _running && _step < script.steps.size() && script.steps[_step].kind == Kind::Move && script.steps[_step].driver == script.hammer && !playsByItself(script);
    }

    void ScriptedReload::cockHammer()
    {
        if (!_flicked) {
            _flicked = true;
            _grabbed = false;
            input::haptics().trigger(input::Hand::Primary, input::HapticPattern::DoubleClick);
            logger::info("Scripted reload: the hammer cocked with the gun hand");
        }
    }

    void ScriptedReload::showHints(const ReloadScript& script, const RE::NiNode* weapon)
    {
        if (!g_config.showHints || !_running || _step >= script.steps.size()) {
            return;
        }
        const auto& step = script.steps[_step];
        const auto toWorld = [&](const RE::NiPoint3& p) {
            return common::MatrixUtils::localToWorldPoint(weapon->world, p);
        };
        const auto way = [&](const float from, const float to) {
            constexpr int POINTS = 10;
            std::vector<RE::NiPoint3> points;
            for (int i = 0; i <= POINTS; ++i) {
                points.push_back(toWorld(toPoint(step.path.at(from + (to - from) * static_cast<float>(i) / POINTS))));
            }
            return points;
        };
        if (step.kind == Kind::Insert) {
            // the pouch shows itself; with the ammo in hand, where it goes
            if (_ammoInHand && step.driver.empty()) {
                ReloadHints::showSpot(toWorld(toPoint(step.path.at(1.0f))));
            } else if (_ammoInHand) {
                const float from = (std::max)(_progress, step.path.progressWithLengthLeft(ENTRY_LENGTH));
                ReloadHints::showArrow({ toWorld(toPoint(step.path.at(from))), toWorld(toPoint(step.path.at(1.0f))) });
            }
            return;
        }
        if (step.kind != Kind::Move || _flicked || playsByItself(script)) {
            return;
        }
        const auto at = toWorld(toPoint(step.path.at(_progress)));
        if (step.gunHand) {
            // nothing to take: which way the gun hand sends it, once the other hand is on the gun
            const auto shown = _shown.find(step.driver);
            if (_steadied && shown != _shown.end()) {
                ReloadHints::showArrow(way(_progress, 1.0f));
            } else if (shown != _shown.end() && shown->second.copy) {
                ReloadHints::showPart(shown->second.copy.get(), at);
                ReloadHints::showLabel("Both hands", at);
            }
            return;
        }
        if (!_grabbed) {
            const auto shown = _shown.find(step.driver);
            auto* part = shown == _shown.end() ? nullptr : shown->second.copy ? shown->second.copy.get() : shown->second.original.get();
            ReloadHints::showPart(part, at);
            if (step.slap) {
                // no grip to take it by: which way to slap it, at once
                ReloadHints::showArrow(way(_progress, 1.0f));
            }
        } else if (isLockedBack(script)) {
            if (_pulled) {
                ReloadHints::showLabel("Let go", at);
            } else {
                ReloadHints::showArrow({ at, at + (toWorld(toPoint(step.path.at(0.0f))) - toWorld(toPoint(step.path.at(1.0f)))) });
            }
        } else if (step.springs && !_cycling) {
            ReloadHints::showLabel("Let go", at);
        } else {
            // a crank's next bit of its circle, any other part's whole way
            ReloadHints::showArrow(way(_progress, step.degrees > 0.0f ? (std::min)(1.0f, _progress + 90.0f / step.degrees) : 1.0f));
        }
    }

    void ScriptedReload::updateMove(const ReloadScript& script, const ReloadScript::Step& step, const RE::NiNode* weapon)
    {
        const auto palm = workingPalm(weapon);
        if (!palm) {
            _slap.reset();
            return;
        }
        const bool squeezed = gripDown() && !_gripWasDown;
        // the gun held by its pump, its grip a toggle: held with no squeeze
        const bool down = gripDown() || _gunHeld;
        if (!_grabbed) {
            if (step.slap) {
                const auto from = step.path.at(0.0f);
                const auto to = step.path.at(1.0f);
                if (_slap.update(fromPoint(*palm),
                        step.path.at(_progress),
                        { to[0] - from[0], to[1] - from[1], to[2] - from[2] },
                        std::chrono::duration<float>(_frameTime).count())) {
                    _flicked = true;
                    input::haptics().trigger(input::Hand::Offhand, input::HapticPattern::Click);
                    logger::info("Scripted reload: the {} slapped shut", step.driver);
                    return;
                }
            }
            // a crank is taken anywhere round its handle's circle
            const bool atPart =
                distanceBetween(*palm, toPoint(step.path.at(_progress))) < GRAB_RADIUS || (step.degrees > 0.0f && distanceBetween(*palm, step.pivot) < GRAB_RADIUS * 1.5f);
            if (squeezed && atPart) {
                _grabbed = true;
                _grabOffset.reset();
                _pulled = false;
                input::haptics().trigger(input::Hand::Offhand, input::HapticPattern::Tick);
                logger::info("Scripted reload: took the {}", step.driver);
            }
            return;
        }
        if (step.degrees > 0.0f) {
            if (!down || distanceBetween(*palm, step.pivot) > LOSE_DISTANCE) {
                _grabbed = false;
                _crankArm.reset();
                return;
            }
            // the angle the hand goes round the pivot this frame, about the crank's axis: winding on adds, back takes off
            auto arm = *palm - step.pivot;
            arm = arm - step.axis * arm.Dot(step.axis);
            if (arm.Length() < 0.5f) {
                return; // on the axis: no direction
            }
            if (_crankArm) {
                const auto cross = _crankArm->Cross(arm);
                const float angle = std::atan2(cross.Dot(step.axis), _crankArm->Dot(arm)) * 57.29578f;
                _crankWound = (std::max)(0.0f, _crankWound + angle);
            }
            _crankArm = arm;
            _progress = (std::min)(1.0f, _crankWound / step.degrees);
            return;
        }
        if (!_grabOffset) {
            if (down && std::chrono::steady_clock::now() < _heldFrom) {
                return;
            }
            // the part goes by how far the hand moves from here: taken a little off its grip, it doesn't jump to the hand
            _grabOffset = *palm - toPoint(step.path.at(_progress));
        }
        if (isLockedBack(script)) {
            // a slide locked back: a tug back frees it, and let go (or slipped from the hand) it springs forward
            auto forward = toPoint(step.path.at(1.0f)) - toPoint(step.path.at(0.0f));
            forward = forward / (std::max)(forward.Length(), 1e-3f);
            const float pulled = -(*palm - *_grabOffset - toPoint(step.path.at(0.0f))).Dot(forward);
            if (!_pulled && pulled > PULL_TO_FREE) {
                _pulled = true;
                input::haptics().trigger(input::Hand::Offhand, input::HapticPattern::Click);
            }
            if (!down || pulled > PULL_SLIPS) {
                _grabbed = false;
                if (_pulled) {
                    _flicked = true;
                    logger::info("Scripted reload: the {} pulled back and let go", step.driver);
                }
            }
            return;
        }
        if (step.path.length() < SHORT_MOVE) {
            // a latch or a click: plays by itself once taken
            const float span = (std::max)(SHORTEST_PLAY, step.t1 - step.t0);
            _progress = (std::min)(1.0f, _progress + std::chrono::duration<float>(_frameTime).count() / span);
            return;
        }
        if (!down) {
            _grabbed = false;
            return;
        }
        const auto projection = step.path.project(fromPoint(*palm - *_grabOffset));
        if (projection.distance > LOSE_DISTANCE) {
            _grabbed = false;
            input::haptics().trigger(input::Hand::Offhand, input::HapticPattern::Stop);
            logger::info("Scripted reload: the hand left the {}'s path ({:.0f} units away)", step.driver, projection.distance);
            return;
        }
        _progress = projection.progress;
    }

    bool ScriptedReload::isSteadied(const RE::NiNode* weapon, const bool already)
    {
        // on the barrel or the fore-end, gripped or not
        const auto palm = offhandInWeapon(weapon);
        const float loose = already ? STEADY_LOOSE : 0.0f;
        return palm && palm->y > STEADY_FROM - loose && palm->y < STEADY_TO + loose && std::hypot(palm->x, palm->z) < STEADY_RADIUS + loose;
    }

    void ScriptedReload::updateLever(const ReloadScript::Step& step, const RE::NiNode* weapon)
    {
        if (const auto progress = followLever(weapon, step.closes)) {
            _progress = *progress;
        }
    }

    std::optional<float> ScriptedReload::followLever(const RE::NiNode* weapon, const bool closing)
    {
        const auto* primary = game::getPrimaryHandWandNode();
        const auto* offhand = game::getOffhandWandNode();
        const bool steadied = primary && offhand && isSteadied(weapon, _steadied);
        const auto now = std::chrono::steady_clock::now();
        if (steadied != _steadied) {
            _steadied = steadied;
            _steadiedAt = now;
        }
        if (!steadied) {
            // let go of halfway: the lever stays where it is
            HandPlacement::holdGunBack(0.0f);
            return std::nullopt;
        }
        // along the barrel: a hand held beside or under it makes the straight line between them change less
        const auto forward = common::MatrixUtils::localToWorldPoint(weapon->world, RE::NiPoint3(0.0f, 1.0f, 0.0f)) - weapon->world.translate;
        const float apart = (offhand->world.translate - primary->world.translate).Dot(forward) / (std::max)(forward.Length(), 1e-3f);
        if (now - _steadiedAt < STEADY_SETTLE) {
            // the hand still coming to rest on the gun isn't a push
            if (closing) {
                _lever.holdOpen(apart);
            } else {
                _lever.reset();
            }
            return std::nullopt;
        }
        const float progress = _lever.update(apart, closing);
        HandPlacement::holdGunBack(_lever.ahead(apart));
        return progress;
    }

    void ScriptedReload::updateMoveOn(const AmmoSnapshot& snap, const ReloadScript& script, const RE::NiNode* weapon, const float turnSpeed)
    {
        const bool full = snap.ammoCount >= ReloadSpike::loadableAmmo(snap);
        if (_canFire) {
            finish(snap, script, "no round put in");
            return;
        }
        if (snap.ammoCount > 0 && (full || _step + 1 >= script.steps.size())) {
            nextStep(snap, script, false);
            return;
        }
        if (_step + 1 >= script.steps.size()) {
            return; // empty: the first round is waited for
        }
        const auto& next = script.steps[_step + 1];
        if (next.kind != Kind::Move) {
            return;
        }
        if (next.gunHand) {
            // the lever, worked with the tube partly filled
            if (snap.ammoCount > 0 && followLever(weapon, false).value_or(0.0f) > LEVER_MOVES_ON) {
                logger::info("Scripted reload: the lever worked with {} rounds in", snap.ammoCount);
                nextStep(snap, script, false);
            }
            return;
        }
        if (next.closes && snap.ammoCount > 0 && turnSpeed >= g_config.flickSpeed) {
            logger::info("Scripted reload: flicked shut with {} rounds in ({:.0f} degrees a second)", snap.ammoCount, turnSpeed);
            nextStep(snap, script, false);
            _flicked = true;
            return;
        }
        const auto palm = offhandInWeapon(weapon);
        if (palm && gripDown() && !_gripWasDown && distanceBetween(*palm, toPoint(next.path.at(0.0f))) < GRAB_RADIUS) {
            logger::info("Scripted reload: took the {} with {} rounds in", next.driver, snap.ammoCount);
            nextStep(snap, script, false);
            _grabbed = true;
            input::haptics().trigger(input::Hand::Offhand, input::HapticPattern::Tick);
        }
    }

    void ScriptedReload::updateGunHandStep(const ReloadScript& script)
    {
        _gunHandStep = _step < script.steps.size() && script.steps[_step].gunHand;
        // rounds going in through a gate: between them the offhand can hold the gun, for a shot or the lever
        if (_each && !_ammoInHand && _step + 1 < script.steps.size() && script.steps[_step].each && script.steps[_step + 1].gunHand) {
            _gunHandStep = true;
        }
        if (!_gunHandStep) {
            HandPlacement::holdGunBack(0.0f);
            _steadied = false;
        }
        suppressOffhandGrip(!_gunHandStep && !_gunHeld);
    }

    void ScriptedReload::updateInsert(const ReloadScript::Step& step, const RE::NiNode* weapon, const ReloadScript& script)
    {
        if (!_ammoInHand) {
            return; // the pouch gives it (takeAmmoFromPouch)
        }
        const auto palm = offhandInWeapon(weapon);
        if (!palm) {
            return;
        }
        const float entry = step.path.progressWithLengthLeft(ENTRY_LENGTH);
        if (!_ammoEngaged) {
            if (distanceBetween(*palm, toPoint(step.path.at(entry))) < (step.driver.empty() ? LOAD_RADIUS : ENTRY_RADIUS)) {
                _ammoEngaged = true;
                _engagedAt = *palm;
                _progress = entry;
                input::haptics().trigger(input::Hand::Offhand, input::HapticPattern::Tick);
                logger::info("Scripted reload: {} at {}", step.driver.empty() ? "the rounds" : "the " + step.driver, step.driver.empty() ? "the chamber" : "its port, sliding in");
            } else if (!gripDown()) {
                logger::info("Scripted reload: the {} dropped (grip released away from its port)", step.driver);
                input::haptics().trigger(input::Hand::Offhand, input::HapticPattern::Stop);
                _ammoVisuals.dropFromHand();
                _ammoInHand = false;
                updateGunHandStep(script);
            }
            return;
        }
        // slides in as the hand pushes, never back out: by how far it went from where it came to the port, or how near the
        // seat it is. Straight to the seat: the animation's own path there can pass it and come back, or wobble at the end
        const auto seat = toPoint(step.path.at(1.0f));
        const auto way = seat - toPoint(step.path.at(entry));
        const float length = way.Length();
        if (step.path.length() < SHORT_MOVE || length < SHORT_MOVE) {
            _progress = 1.0f; // nowhere to push it: home as it gets there
            return;
        }
        if (distanceBetween(*palm, seat) < LOSE_DISTANCE) {
            const float pushed = (*palm - _engagedAt).Dot(way) / (length * length);
            const float there = 1.0f - distanceBetween(*palm, seat) / length;
            _progress = (std::max)(_progress, entry + (1.0f - entry) * std::clamp((std::max)(pushed, there), 0.0f, 1.0f));
        }
        (void)script;
    }

    bool ScriptedReload::wantsAmmoFromPouch() const
    {
        return _running && !_ammoInHand && _waitingOnInsert;
    }

    bool ScriptedReload::takeAmmoFromPouch(const AmmoSnapshot& snap, const ReloadScript& script)
    {
        if (!wantsAmmoFromPouch()) {
            return false;
        }
        const auto carried = ReloadSpike::carriedAmmo();
        if (carried == 0 || (_each && snap.ammoCount >= ReloadSpike::loadableAmmo(snap))) {
            logger::info("Scripted reload: pouch empty");
            input::haptics().trigger(input::Hand::Offhand, input::HapticPattern::Error);
            return false;
        }
        _ammoInHand = true;
        _ammoEngaged = false;
        updateGunHandStep(script);
        logger::info("Scripted reload: ammo taken from the pouch ({} carried)", carried);
        return true;
    }

    void ScriptedReload::finishStep(const AmmoSnapshot& snap, const ReloadScript& script)
    {
        const auto& step = script.steps[_step];
        if (step.kind == Kind::Eject) {
            // the ammo part falls from where it slid out to: a copy of it as it is shown now; hidden until one goes in
            if (const auto shown = _shown.find(step.driver); shown != _shown.end() && shown->second.copy) {
                MagazineVisuals::GunMagazine falling{ .object = shown->second.copy.get() };
                _ammoVisuals.dropFromGun(falling);
            }
            _ammoOut = true;
        }
        _progress = 1.0f;
        playSounds(step, 1.0f, true); // the rest of its sounds (an eject is done before the end of its path)
        poseParts(script, animationTime(script));
        if (step.opens) {
            throwOutRounds(_each ? snap.ammoCount : 0);
        }
        logger::info("Scripted reload: step {} of {} done ({} {})", _step + 1, script.steps.size(), kindName(step.kind), step.driver);
        input::haptics().trigger(step.gunHand ? input::Hand::Primary : input::Hand::Offhand, input::HapticPattern::Click);

        if (step.kind == Kind::Insert && _each && step.each) {
            // one more round in; the next from the pouch, until it's full or the gun is closed (updateMoveOn)
            const auto atOnce = snap.ammoCapacity <= MOST_ROUNDS_ONE_BY_ONE ? 1 : (snap.ammoCapacity + MOST_ROUNDS_ONE_BY_ONE - 1) / MOST_ROUNDS_ONE_BY_ONE;
            const auto loaded = (std::min)(snap.ammoCount + atOnce, ReloadSpike::loadableAmmo(snap));
            ReloadSpike::setLoadedAmmo(snap, loaded, "a round put in");
            if (!_spent.empty()) {
                RE::NiNodeUtils::SetVisible(_spent.back().get(), true);
                _spent.pop_back();
            }
            _ammoInHand = false;
            _ammoEngaged = false;
            _inserted = true;
            _progress = 0.0f;
            _soundsPlayed = 0;
            updateGunHandStep(script);
            if (_canFire) {
                finish(snap, script, "a round put in");
            }
            return;
        }
        if (step.kind == Kind::Insert) {
            if (_each) {
                ReloadSpike::setLoadedAmmo(snap, (std::min)(snap.ammoCount + 1, ReloadSpike::loadableAmmo(snap)), "a round put into the chamber");
            }
            for (const auto& round : _spent) {
                RE::NiNodeUtils::SetVisible(round.get(), true);
            }
            _spent.clear();
            _ammoInHand = false;
            _ammoEngaged = false;
            _inserted = true;
            _ammoOut = false;
        }

        // the hold carries on to the next step of the same part, or from one turn of a crank to the next
        const auto next = stepAfter(script, _step);
        const bool keepHold = _grabbed && next < script.steps.size() && script.steps[next].kind == Kind::Move &&
                              (script.steps[next].driver == step.driver || (step.degrees > 0.0f && script.steps[next].degrees > 0.0f));
        nextStep(snap, script, keepHold);
    }

    std::size_t ScriptedReload::stepAfter(const ReloadScript& script, std::size_t step) const
    {
        ++step;
        // a bolt cycled after a shot: the reload's other steps (the magazine, the rounds) aren't part of it
        while (_cycling && step < script.steps.size() && !isBoltMove(script.steps[step])) {
            ++step;
        }
        return step;
    }

    void ScriptedReload::nextStep(const AmmoSnapshot& snap, const ReloadScript& script, const bool keepHold)
    {
        _crankArm.reset();
        _crankWound = 0.0f;
        _step = stepAfter(script, _step);
        _progress = 0.0f;
        _soundsPlayed = 0;
        _flicked = false;
        _slap.reset();
        _grabbed = keepHold;
        _grabOffset.reset();
        _pulled = false;
        _stepStart = std::chrono::steady_clock::now();
        updateGunHandStep(script);
        _waitingOnInsert = _step < script.steps.size() && script.steps[_step].kind == Kind::Insert;

        // a round was left in the chamber: the charging handle racked after the insert isn't needed (a bolt this reload
        // opened, a cover, a lever, a breech still has to close)
        const bool restOptional = _inserted && _startedWithRounds && std::all_of(script.steps.begin() + static_cast<std::ptrdiff_t>(_step), script.steps.end(), [](const auto& s) {
            return isBoltMove(s);
        }) && std::none_of(script.steps.begin(), script.steps.begin() + static_cast<std::ptrdiff_t>(_step), [](const auto& s) {
            return s.driver == "WeaponBolt" || s.cycles;
        });
        // a round in the chamber and the gun shut: ready to fire, the others go in through the gate at any time
        const bool ready = _each && _step > 0 && _step + 1 == script.steps.size() && script.steps[_step].each && script.steps[_step - 1].kind == Kind::Move && snap.ammoCount > 0;
        if (ready) {
            finish(snap, script, "a round in the chamber, the others at any time");
            return;
        }
        if (_step >= script.steps.size() || restOptional) {
            finish(snap, script, restOptional && _step < script.steps.size() ? "a round was left in the chamber" : "every step done");
        }
    }

    void ScriptedReload::finish(const AmmoSnapshot& snap, const ReloadScript& script, const std::string_view why)
    {
        input::haptics().trigger(input::Hand::Offhand, input::HapticPattern::Success);
        input::haptics().trigger(input::Hand::Primary, input::HapticPattern::Click);
        if (_each) {
            // each round counted as it went in
            logger::info("Scripted reload: '{}' done ({}), {} rounds loaded", script.gun, why, AmmoProbe::read().ammoCount);
        } else if (_cycling) {
            logger::info("Scripted reload: '{}' bolt cycled ({}), {} rounds left", script.gun, why, snap.ammoCount);
        } else {
            const auto fill = ReloadSpike::loadableAmmo(snap);
            ReloadSpike::setLoadedAmmo(snap, fill, "scripted reload done");
            logger::info("Scripted reload: '{}' done ({}), {} rounds loaded", script.gun, why, fill);
        }
        _cycling = false;
        _each = false;
        _canFire = false;
        // the gun as the engine shows it; the dropped copies keep falling
        for (auto& [name, shown] : _shown) {
            if (shown.original) {
                RE::NiNodeUtils::SetVisible(shown.original.get(), !shown.keptHidden);
            }
            MagazineVisuals::detach(shown.copy.get());
        }
        _shown.clear();
        _spent.clear();
        _status = {};
        _running = false;
        _gunHandStep = false;
        _gunHeld = false;
        _palmInWand.reset();
        _heldWrist.reset();
        releaseHeldPart();
        HandPlacement::holdGunBack(0.0f);
        _boltLockedBack = false;
        _ammoInHand = false;
        _ammoEngaged = false;
        _inserted = false;
        _ammoOut = false;
        _waitingOnInsert = false;
        suppressOffhandGrip(false);
    }

    void ScriptedReload::clear()
    {
        for (auto& [name, shown] : _shown) {
            if (shown.original) {
                RE::NiNodeUtils::SetVisible(shown.original.get(), !shown.keptHidden);
            }
            MagazineVisuals::detach(shown.copy.get());
        }
        _shown.clear();
        _spent.clear();
        _status = {};
        _ammoVisuals.clear();
        if (_running) {
            logger::info("Scripted reload: stopped ({})", describe());
            suppressOffhandGrip(false);
        }
        _running = false;
        _gunHandStep = false;
        _gunHeld = false;
        _palmInWand.reset();
        _heldWrist.reset();
        releaseHeldPart();
        HandPlacement::holdGunBack(0.0f);
        _cycling = false;
        _each = false;
        _canFire = false;
        _boltLockedBack = false;
        _chamberStep.reset();
        _grabbed = false;
        _ammoInHand = false;
        _ammoEngaged = false;
        _inserted = false;
        _ammoOut = false;
        _waitingOnInsert = false;
    }

    void ScriptedReload::poseParts(const ReloadScript& script, const float t)
    {
        auto* weapon = game::getWeaponNode();
        auto* parent = MagazineVisuals::copiesParent();
        if (!weapon || !parent) {
            return;
        }
        // the ammo part is gone from the gun after its eject until one is at the port
        const bool ammoOut = _ammoOut && !_ammoEngaged;
        // nor is the part the hand has yet to bring, which the animation's own hand carries in through the air
        const auto* awaited = _step < script.steps.size() && script.steps[_step].kind == Kind::Insert && !_ammoEngaged ? &script.steps[_step].driver : nullptr;

        for (const auto& [name, part] : script.parts) {
            auto& shown = _shown[name];
            if (!shown.original) {
                auto* original = findPart(weapon, name);
                if (!original) {
                    continue;
                }
                shown.original.reset(original);
                shown.copy = MagazineVisuals::copy(original, false);
                // by the animation too: the gun's own magazine can be hidden now because it is out
                shown.keptHidden = (original->flags.flags & 1) != 0 && !part.keys.empty() && part.keys.front().hidden;
            }
            const auto key = part.at(t);
            const bool hidden = key.hidden || (awaited && name == *awaited) || (ammoOut && _ammoPart.object && shown.original.get() == _ammoPart.object);
            // one that can't be copied (a skinned mesh, the Acid Soaker's jar) shows itself, in its place
            RE::NiNodeUtils::SetVisible(shown.original.get(), !shown.copy && !hidden);
            if (!shown.copy) {
                continue;
            }
            RE::NiNodeUtils::SetVisible(shown.copy.get(), !hidden);
            MagazineVisuals::place(shown.copy.get(), parent, common::MatrixUtils::localToWorldTransform(weapon->world, key.pose));
        }
    }

    void ScriptedReload::throwOutRounds(const std::size_t live)
    {
        // the shells or the cases in the opened parts' copies (by their shapes' names): each falls, and the copy shows
        // none until the new ones are in
        constexpr std::array<std::string_view, 5> ROUND_WORDS{ "shell", "case", "casing", "cartridge", "bullet" };
        std::vector<RE::NiAVObject*> rounds;
        const std::function<void(RE::NiAVObject*)> find = [&](RE::NiAVObject* object) {
            std::string name = object->name.c_str();
            std::ranges::transform(name, name.begin(), [](const unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });
            if (std::ranges::any_of(ROUND_WORDS, [&](const std::string_view word) {
                    return name.contains(word);
                })) {
                rounds.push_back(object);
                return;
            }
            if (auto* node = object->IsNode()) {
                for (auto& child : node->children) {
                    if (child) {
                        find(child.get());
                    }
                }
            }
        };
        for (auto& [name, shown] : _shown) {
            if (shown.copy) {
                find(shown.copy.get());
            }
        }
        // the ones not fired yet stay in
        rounds.resize(rounds.size() - (std::min)(live, rounds.size()));
        for (auto* round : rounds) {
            _ammoVisuals.dropFromGun(MagazineVisuals::GunMagazine{ .object = round });
            RE::NiNodeUtils::SetVisible(round, false);
            _spent.emplace_back(round);
        }
        logger::info("Scripted reload: {} round(s) thrown out", rounds.size());
    }

    float ScriptedReload::animationTime(const ReloadScript& script) const
    {
        if (_step >= script.steps.size()) {
            return script.steps.empty() ? script.stop : script.steps.back().t1;
        }
        const auto& step = script.steps[_step];
        return step.t0 + step.path.timeAt(_progress) * (step.t1 - step.t0);
    }

    void ScriptedReload::playSounds(const ReloadScript::Step& step, const float progress, const bool started)
    {
        // the animation's sounds where it plays them in the step (in order of where: ReloadScripts sorts them), once the
        // part has begun to move; at the gun, so they follow it
        if (!started) {
            return;
        }
        while (_soundsPlayed < step.sounds.size() && step.sounds[_soundsPlayed].at <= progress + 1e-4f) {
            const auto& sound = step.sounds[_soundsPlayed++];
            logger::debug("Scripted reload: sound '{}' at {:.2f} of the step", sound.editorId, sound.at);
            GameSound::play(sound.editorId, game::getWeaponNode());
        }
    }

    std::optional<RE::NiPoint3> ScriptedReload::offhandInWeapon(const RE::NiNode* weapon)
    {
        // the palm of the hand FRIK draws, between its hand bone and its middle finger's base; else the wand
        const bool leftHanded = RE::VRSettings::IsLeftHandedMode();
        RE::NiPoint3 world;
        const auto hand = game::Skelly::findBoneWorldTransform(leftHanded ? "RArm_Hand" : "LArm_Hand");
        const auto finger = game::Skelly::findBoneWorldTransform(leftHanded ? "RArm_Finger31" : "LArm_Finger31");
        if (hand && finger) {
            world = (hand->translate + finger->translate) * 0.5f;
        } else if (const auto* offhand = game::getOffhandWandNode()) {
            world = offhand->world.translate;
        } else {
            return std::nullopt;
        }
        return common::MatrixUtils::worldToLocalPoint(weapon->world, world);
    }

    float ScriptedReload::gunTurnSpeed(const RE::NiNode* weapon)
    {
        // how fast the gun turns, degrees a second, from its rotation last frame
        const auto rotation = weapon->world.rotate;
        const float seconds = std::chrono::duration<float>(_frameTime).count();
        float speed = 0.0f;
        if (_hasLastRotation && seconds > 0.0f) {
            // the angle of last^T * now: acos((trace - 1) / 2)
            float trace = 0.0f;
            for (int i = 0; i < 3; ++i) {
                for (int k = 0; k < 3; ++k) {
                    trace += _lastRotation.entry[k][i] * rotation.entry[k][i];
                }
            }
            const float angle = std::acos(std::clamp((trace - 1.0f) * 0.5f, -1.0f, 1.0f));
            speed = angle * 57.29578f / seconds;
        }
        _lastRotation = rotation;
        _hasLastRotation = true;
        return speed;
    }

    void ScriptedReload::updateStatus(const ReloadScript& script, const RE::NiNode* weapon)
    {
        _status = {};
        _status.running = _running;
        _status.steps = script.steps.size();
        if (!_running || !weapon || _step >= script.steps.size()) {
            return;
        }
        const auto& step = script.steps[_step];
        _status.step = _step + 1;
        _status.kind = kindName(step.kind);
        _status.driver = step.driver;
        _status.progress = _progress;
        _status.grabbed = _grabbed;
        _status.ammoInHand = _ammoInHand;
        _status.wantsPouch = wantsAmmoFromPouch();
        _status.closes = step.closes;
        _status.gunHand = step.gunHand;
        _status.steadied = _gunHandStep && isSteadied(weapon, _steadied);
        _status.eachRound = _each;
        _status.canFire = _canFire;
        _status.cycling = _cycling;
        float at = _progress;
        if (step.kind == Kind::Insert) {
            at = _ammoEngaged ? 1.0f : step.path.progressWithLengthLeft(ENTRY_LENGTH);
        } else if (_grabbed) {
            // a crank's next bit of its circle, so a hand led there winds it; any other part's end
            at = step.degrees > 0.0f ? (std::min)(1.0f, _progress + 0.12f) : 1.0f;
        }
        auto local = toPoint(step.path.at(at));
        if (_grabbed && step.kind == Kind::Move && _grabOffset) {
            if (isLockedBack(script)) {
                // back, the other way from its end
                const auto forward = toPoint(step.path.at(1.0f)) - toPoint(step.path.at(0.0f));
                local = toPoint(step.path.at(0.0f)) - forward * (2.5f / (std::max)(forward.Length(), 1e-3f));
            }
            local = local + *_grabOffset;
        }
        if (_gunHandStep) {
            local = STEADY_AT; // where the offhand holds the gun
        }
        _status.letGo = _grabbed && _pulled;
        _status.boltLockedBack = _boltLockedBack;
        const auto target = common::MatrixUtils::localToWorldPoint(weapon->world, local);
        _status.targetWorld = { target.x, target.y, target.z };
        if (const auto palm = workingPalm(weapon)) {
            const auto world = common::MatrixUtils::localToWorldPoint(weapon->world, *palm);
            _status.palmWorld = { world.x, world.y, world.z };
        }
    }

    std::string ScriptedReload::describe() const
    {
        if (!_running) {
            return "idle";
        }
        return std::format("step {} at {:.0f}%{}{}{}",
            _step + 1,
            _progress * 100.0f,
            _grabbed ? ", held" : "",
            _ammoInHand ? ", ammo in hand" : "",
            _ammoEngaged ? ", at the port" : "");
    }
}
