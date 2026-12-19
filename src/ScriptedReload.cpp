#include "ScriptedReload.h"

#include "Config.h"
#include "GameSound.h"
#include "ReloadHints.h"
#include "ReloadSpike.h"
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

    bool gripDown()
    {
        return input::controllers().isPressHeldDown(input::Hand::Offhand, vr::k_EButton_Grip);
    }

    // a step of the bolt (a bolt action's handle, a charging handle, a slide)
    bool isBoltMove(const vreload::ReloadScript::Step& step)
    {
        return step.kind == Kind::Move && step.driver == "WeaponBolt";
    }
}

namespace vreload
{
    bool ScriptedReload::start(const AmmoSnapshot& snap, const ReloadScript& script)
    {
        return startAt(snap, script, 0);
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
        auto* original = step && script->steps[*step].closes && weapon && parent && script->parts.contains("WeaponBolt") ? findPart(weapon, "WeaponBolt") : nullptr;
        if (_boltLockedBack && (!original || _shown["WeaponBolt"].original.get() != original)) {
            auto& shown = _shown["WeaponBolt"];
            if (shown.original) {
                RE::NiNodeUtils::SetVisible(shown.original.get(), true);
            }
            MagazineVisuals::detach(shown.copy.get());
            _shown.erase("WeaponBolt");
            _boltLockedBack = false;
            _status.boltLockedBack = false;
        }
        if (!original) {
            return;
        }
        auto& shown = _shown["WeaponBolt"];
        if (!shown.original) {
            shown.original.reset(original);
            shown.copy = MagazineVisuals::copy(original, false);
        }
        if (!shown.copy) {
            return;
        }
        if (!_boltLockedBack) {
            _boltLockedBack = true;
            _status.boltLockedBack = true;
            logger::info("Scripted reload: '{}' is empty, its slide locked back", script->gun);
        }
        // where the charge takes it from, so it doesn't jump when the magazine seats
        RE::NiNodeUtils::SetVisible(original, false);
        MagazineVisuals::place(shown.copy.get(),
            parent,
            common::MatrixUtils::localToWorldTransform(weapon->world, script->parts.at("WeaponBolt").at(script->steps[*step].t0).pose));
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
        if (!_cycling) {
            ReloadSpike::setLoadedAmmo(snap, 0, "reload started");
        }
        suppressOffhandGrip(true);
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
                }
                break;
            }
        }
        logger::info("Scripted reload: '{}' started at step {} of {} ({} rounds left), {}", script.gun, _step + 1, script.steps.size(), snap.ammoCount, describe());
        return true;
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

        const auto& step = script.steps[_step];
        const float turnSpeed = gunTurnSpeed(weapon);
        // the charge after a magazine is begun by hand: seating one turns the gun as fast as a flick
        if (step.closes && step.kind == Kind::Move && _chamberStep != _step && !step.springs && !_flicked && !_grabbed && turnSpeed >= g_config.flickSpeed) {
            _flicked = true;
            logger::info("Scripted reload: the {} closed with a flick ({:.0f} degrees a second)", step.driver, turnSpeed);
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
            } else {
                updateMove(script, step, weapon);
            }
            break;
        case Kind::Insert:
            updateInsert(step, weapon, script);
            break;
        }
        playSounds(step, _progress, _progress > 0.02f);

        poseParts(script, animationTime(script));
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
                ReloadHints::showArrow(way((std::max)(_progress, step.path.progressWithLengthLeft(ENTRY_LENGTH)), 1.0f));
            }
            return;
        }
        if (step.kind != Kind::Move || _flicked || playsByItself(script)) {
            return;
        }
        const auto at = toWorld(toPoint(step.path.at(_progress)));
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
        } else if (step.springs) {
            ReloadHints::showLabel("Let go", at);
        } else {
            // a crank's next bit of its circle, any other part's whole way
            ReloadHints::showArrow(way(_progress, step.degrees > 0.0f ? (std::min)(1.0f, _progress + 90.0f / step.degrees) : 1.0f));
        }
    }

    void ScriptedReload::updateMove(const ReloadScript& script, const ReloadScript::Step& step, const RE::NiNode* weapon)
    {
        const auto palm = offhandInWeapon(weapon);
        if (!palm) {
            _slap.reset();
            return;
        }
        const bool down = gripDown();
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
            if (down && !_gripWasDown && atPart) {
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
                _progress = entry;
                input::haptics().trigger(input::Hand::Offhand, input::HapticPattern::Tick);
                logger::info("Scripted reload: {} at {}", step.driver.empty() ? "the rounds" : "the " + step.driver, step.driver.empty() ? "the chamber" : "its port, sliding in");
            } else if (!gripDown()) {
                logger::info("Scripted reload: the {} dropped (grip released away from its port)", step.driver);
                input::haptics().trigger(input::Hand::Offhand, input::HapticPattern::Stop);
                _ammoVisuals.dropFromHand();
                _ammoInHand = false;
            }
            return;
        }
        // slides along the path's end as the hand pushes; never back out
        const auto projection = step.path.project(fromPoint(*palm), entry);
        if (projection.distance < LOSE_DISTANCE) {
            _progress = (std::max)(_progress, projection.progress);
        }
        (void)script;
    }

    bool ScriptedReload::wantsAmmoFromPouch() const
    {
        return _running && !_ammoInHand && _waitingOnInsert;
    }

    bool ScriptedReload::takeAmmoFromPouch(const AmmoSnapshot& snap)
    {
        if (!wantsAmmoFromPouch()) {
            return false;
        }
        const auto carried = ReloadSpike::carriedAmmo();
        if (carried == 0) {
            logger::info("Scripted reload: pouch empty");
            input::haptics().trigger(input::Hand::Offhand, input::HapticPattern::Error);
            return false;
        }
        (void)snap;
        _ammoInHand = true;
        _ammoEngaged = false;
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
            throwOutRounds();
        }
        logger::info("Scripted reload: step {} of {} done ({} {})", _step + 1, script.steps.size(), kindName(step.kind), step.driver);
        input::haptics().trigger(input::Hand::Offhand, input::HapticPattern::Click);

        if (step.kind == Kind::Insert) {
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
        const bool keepHold = _grabbed && _step + 1 < script.steps.size() && script.steps[_step + 1].kind == Kind::Move &&
                              (script.steps[_step + 1].driver == step.driver || (step.degrees > 0.0f && script.steps[_step + 1].degrees > 0.0f));
        _crankArm.reset();
        _crankWound = 0.0f;
        ++_step;
        // a bolt cycled after a shot: the reload's other steps (the magazine, the rounds) aren't part of it
        while (_cycling && _step < script.steps.size() && !isBoltMove(script.steps[_step])) {
            ++_step;
        }
        _progress = 0.0f;
        _soundsPlayed = 0;
        _flicked = false;
        _slap.reset();
        _grabbed = keepHold;
        _grabOffset.reset();
        _pulled = false;
        _stepStart = std::chrono::steady_clock::now();
        _waitingOnInsert = _step < script.steps.size() && script.steps[_step].kind == Kind::Insert;

        // a round was left in the chamber: the charging handle racked after the insert isn't needed (a bolt this reload
        // opened, a cover, a lever, a breech still has to close)
        const bool restOptional = _inserted && _startedWithRounds && std::all_of(script.steps.begin() + static_cast<std::ptrdiff_t>(_step), script.steps.end(), [](const auto& s) {
            return s.kind == Kind::Move && s.driver == "WeaponBolt";
        }) && std::none_of(script.steps.begin(), script.steps.begin() + static_cast<std::ptrdiff_t>(_step), [](const auto& s) {
            return s.driver == "WeaponBolt";
        });
        if (_step >= script.steps.size() || restOptional) {
            finish(snap, script, restOptional && _step < script.steps.size() ? "a round was left in the chamber" : "every step done");
        }
    }

    void ScriptedReload::finish(const AmmoSnapshot& snap, const ReloadScript& script, const std::string_view why)
    {
        input::haptics().trigger(input::Hand::Offhand, input::HapticPattern::Success);
        input::haptics().trigger(input::Hand::Primary, input::HapticPattern::Click);
        if (_cycling) {
            logger::info("Scripted reload: '{}' bolt cycled ({}), {} rounds left", script.gun, why, snap.ammoCount);
        } else {
            const auto fill = ReloadSpike::loadableAmmo(snap);
            ReloadSpike::setLoadedAmmo(snap, fill, "scripted reload done");
            logger::info("Scripted reload: '{}' done ({}), {} rounds loaded", script.gun, why, fill);
        }
        _cycling = false;
        // the gun as the engine shows it; the dropped copies keep falling
        for (auto& [name, shown] : _shown) {
            if (shown.original) {
                RE::NiNodeUtils::SetVisible(shown.original.get(), true);
            }
            MagazineVisuals::detach(shown.copy.get());
        }
        _shown.clear();
        _spent.clear();
        _status = {};
        _running = false;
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
                RE::NiNodeUtils::SetVisible(shown.original.get(), true);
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
        _cycling = false;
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
            }
            RE::NiNodeUtils::SetVisible(shown.original.get(), false);
            if (!shown.copy) {
                continue;
            }
            const auto key = part.at(t);
            const bool hidden = key.hidden || (awaited && name == *awaited) || (ammoOut && _ammoPart.object && shown.original.get() == _ammoPart.object);
            RE::NiNodeUtils::SetVisible(shown.copy.get(), !hidden);
            MagazineVisuals::place(shown.copy.get(), parent, common::MatrixUtils::localToWorldTransform(weapon->world, key.pose));
        }
    }

    void ScriptedReload::throwOutRounds()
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
        _status.letGo = _grabbed && _pulled;
        _status.boltLockedBack = _boltLockedBack;
        const auto target = common::MatrixUtils::localToWorldPoint(weapon->world, local);
        _status.targetWorld = { target.x, target.y, target.z };
        if (const auto palm = offhandInWeapon(weapon)) {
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
