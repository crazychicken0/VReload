#include "HammerCock.h"

#include "Config.h"
#include "GameSound.h"
#include "MagazineVisuals.h"
#include "ReloadHints.h"
#include "ScriptedReload.h"
#include "core/common/MatrixUtils.h"
#include "core/game/PlayerNodes.h"
#include "vr/input/VRControllersHaptic.h"
#include "vr/input/VRControllersSuppressor.h"

namespace
{
    constexpr std::string_view SUPPRESS_KEY = "VReload_HammerCock";

    // how far the stick goes before it's hidden from the game, pulled enough to cock, and let go again
    constexpr float STICK_TAKEN = 0.25f;
    constexpr float STICK_PULLED = 0.7f;

    // how long the hammer takes back
    constexpr float COCKING_SECONDS = 0.12f;

    // how far the stick is pushed the binding's way; 0 when it's pushed more to the side, which turns the player
    float stickAlong(const input::InputBinding& binding)
    {
        const auto stick = input::controllers().getAxisValue(binding.hand, binding.axis);
        float along = 0.0f;
        float across = 0.0f;
        switch (binding.direction) {
        case input::Direction::Down:
            along = -stick.y;
            across = stick.x;
            break;
        case input::Direction::Up:
            along = stick.y;
            across = stick.x;
            break;
        case input::Direction::Left:
            along = -stick.x;
            across = stick.y;
            break;
        case input::Direction::Right:
            along = stick.x;
            across = stick.y;
            break;
        default:
            return (std::max)(std::abs(stick.x), std::abs(stick.y));
        }
        return along > std::abs(across) ? along : 0.0f;
    }
}

namespace vreload
{
    void HammerCock::onShot()
    {
        logger::info("Hammer: down after the shot; to be cocked before the next one");
        _down = true;
        _ready = false;
        _status.down = true;
    }

    void HammerCock::pause()
    {
        suppressInput(false);
        _ready = false;
        _handNear = false;
        _swipe.reset();
    }

    void HammerCock::clear()
    {
        pause();
        _down = false;
        _status = {};
        _waitForTrigger = false;
        hideCopy();
    }

    void HammerCock::onFrameUpdate(const ReloadScript& script, const bool canCock)
    {
        showHammer(script);
        // a trigger held through the cocking would fire at once
        if (_waitForTrigger && !input::controllers().isPressHeldDown(input::Hand::Primary, vr::k_EButton_SteamVR_Trigger)) {
            _waitForTrigger = false;
        }

        const auto& binding = g_config.cockHammerBinding;
        const bool isStick = binding.type == input::ActivationType::AxisDirection;
        const float along = isStick ? stickAlong(binding) : 0.0f;
        // hidden from the game only while it is pulled (until let go, once cocked), so the player can still turn
        suppressInput(isStick ? (_suppressed || (_down && canCock)) && along > STICK_TAKEN : _down && canCock);
        if (!_down || !canCock) {
            return;
        }

        const auto spur = findSpur(script);
        if (spur && isFanned(*spur)) {
            // the trigger held through it fires again at once, which is how a hammer is fanned
            cock(script, "fanned with the offhand");
            input::haptics().trigger(input::Hand::Offhand, input::HapticPattern::Click);
            return;
        }
        bool pulled = false;
        if (isStick) {
            _ready = _ready || along < STICK_TAKEN;
            pulled = _ready && along > STICK_PULLED;
        } else {
            pulled = input::controllers().check(binding);
        }
        if (pulled) {
            _waitForTrigger = input::controllers().isPressHeldDown(input::Hand::Primary, vr::k_EButton_SteamVR_Trigger);
            cock(script, "cocked with the gun hand");
            return;
        }
        if (input::controllers().isPressed(input::Hand::Primary, vr::k_EButton_SteamVR_Trigger)) {
            input::haptics().trigger(input::Hand::Primary, input::HapticPattern::Tick);
        }
        if (g_config.showHints && spur) {
            showHint(script, *spur);
        }
    }

    void HammerCock::cock(const ReloadScript& script, const std::string_view how)
    {
        _down = false;
        _handNear = false;
        _status = {};
        _cockedAt = std::chrono::steady_clock::now();
        if (!script.hammerSound.empty()) {
            GameSound::play(script.hammerSound, game::getWeaponNode());
        }
        logger::info("Hammer: {}", how);
        input::haptics().trigger(input::Hand::Primary, input::HapticPattern::DoubleClick);
    }

    std::optional<HammerCock::Spur> HammerCock::findSpur(const ReloadScript& script)
    {
        const auto part = script.parts.find(script.hammer);
        // the reload starts by pulling the hammer: its path there, the other way round, is from down to cocked
        const auto step = std::ranges::find(script.steps, script.hammer, &ReloadScript::Step::driver);
        if (part == script.parts.end() || step == script.steps.end()) {
            return std::nullopt;
        }
        const auto at = [&](const float t) {
            return common::MatrixUtils::localToWorldPoint(part->second.at(t).pose, part->second.point);
        };
        return Spur{ .down = at(step->t1), .cocked = at(step->t0) };
    }

    bool HammerCock::isFanned(const Spur& spur)
    {
        const auto now = std::chrono::steady_clock::now();
        const float seconds = std::chrono::duration<float>(now - _lastFrame).count();
        _lastFrame = now;
        const auto palm = ScriptedReload::offhandInWeapon(game::getWeaponNode());
        // a hand that grips holds the gun with both hands, whose kick isn't a swipe
        if (!palm || seconds > 0.1f || input::controllers().isPressHeldDown(input::Hand::Offhand, vr::k_EButton_Grip)) {
            _swipe.reset();
            _handNear = false;
            return false;
        }
        _handNear = (*palm - spur.down).Length() < 20.0f;
        const auto toWorld = [](const RE::NiPoint3& p) {
            const auto world = common::MatrixUtils::localToWorldPoint(game::getWeaponNode()->world, p);
            return std::array{ world.x, world.y, world.z };
        };
        _status = { .down = true, .spurWorld = toWorld(spur.down), .cockedWorld = toWorld(spur.cocked), .palmWorld = toWorld(*palm) };
        const auto way = spur.cocked - spur.down;
        return _swipe.update({ palm->x, palm->y, palm->z }, { spur.down.x, spur.down.y, spur.down.z }, { way.x, way.y, way.z }, seconds);
    }

    void HammerCock::suppressInput(const bool suppress)
    {
        if (suppress == _suppressed) {
            return;
        }
        _suppressed = suppress;
        if (!suppress) {
            input::suppressor().release(SUPPRESS_KEY);
            return;
        }
        input::suppressor().suppress(SUPPRESS_KEY, g_config.cockHammerBinding);
    }

    void HammerCock::showHammer(const ReloadScript& script)
    {
        const float back = _down ? 0.0f : std::chrono::duration<float>(std::chrono::steady_clock::now() - _cockedAt).count() / COCKING_SECONDS;
        auto* weapon = game::getWeaponNode();
        auto* parent = MagazineVisuals::copiesParent();
        const auto part = script.parts.find(script.hammer);
        const auto step = std::ranges::find(script.steps, script.hammer, &ReloadScript::Step::driver);
        auto* original = weapon && parent && back < 1.0f && part != script.parts.end() && step != script.steps.end() ? RE::NiNodeUtils::FindNode(weapon, script.hammer) : nullptr;
        if (!original || (_original && _original.get() != original)) {
            hideCopy();
        }
        if (!original) {
            return;
        }
        if (!_original) {
            _original.reset(original);
            _copy = MagazineVisuals::copy(original, false);
        }
        if (!_copy) {
            return;
        }
        RE::NiNodeUtils::SetVisible(original, false);
        // the recording pulls the hammer from cocked (t0) to where the cylinder opens (t1), as far as a shot drops it
        const auto pose = part->second.at(step->t1 + (step->t0 - step->t1) * back).pose;
        MagazineVisuals::place(_copy.get(), parent, common::MatrixUtils::localToWorldTransform(weapon->world, pose));
    }

    void HammerCock::hideCopy()
    {
        if (_original) {
            RE::NiNodeUtils::SetVisible(_original.get(), true);
        }
        MagazineVisuals::detach(_copy.get());
        _original.reset();
        _copy.reset();
    }

    void HammerCock::showHint(const ReloadScript& script, const Spur& spur)
    {
        auto* weapon = game::getWeaponNode();
        if (!weapon) {
            return;
        }
        const auto down = common::MatrixUtils::localToWorldPoint(weapon->world, spur.down);
        ReloadHints::showPart(_copy ? _copy.get() : RE::NiNodeUtils::FindNode(weapon, script.hammer), down);
        ReloadHints::showArrow({ down, common::MatrixUtils::localToWorldPoint(weapon->world, spur.cocked) });
    }
}
