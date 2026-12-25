#include "HandPlacement.h"

#include "api/FRIKApiV2.h"
#include "core/common/MatrixUtils.h"
#include "core/game/PlayerNodes.h"
#include "vr/input/VRControllersSuppressor.h"

namespace
{
    using frik::api::FRIKApiV2;

    constexpr auto TAG = "VReload_HandHold";
    constexpr auto TAG_GUN = "VReload_HoldGunBack";
    constexpr auto TAG_DRAWN = "VReload_DrawnHand";
    // the gun eases back to the hand by this much of the way each frame, so it doesn't jump as a lever closes
    constexpr float GUN_EASE = 0.35f;
    // above FRIK's own interaction poses: the hand is on the part the player is working
    constexpr int PRIORITY = FRIKApiV2::HAND_POSE_PRIORITY_FRIK_INTERNAL + 1;
    // above ROCK's, which go up to 120
    constexpr int PRIORITY_OVER_GRIP = 130;
    // the oldest FRIK API v2 with frame phases (the hand solved in the frame it's published)
    constexpr std::uint32_t MIN_VERSION = 3;

    std::optional<RE::NiTransform> gunHandWand()
    {
        RE::NiTransform wand;
        if (!FRIKApiV2::inst->getTrackedHandTransform(FRIKApiV2::Hand::Primary, FRIKApiV2::TrackedHandKind::Wand, &wand)) {
            return std::nullopt;
        }
        return wand;
    }
}

namespace vreload
{
    void HandPlacement::initialize()
    {
        const int error = FRIKApiV2::initialize(MIN_VERSION);
        if (error != 0) {
            logger::info("Hand placement: no FRIK API v2.{} (error {}); hands aren't placed on the parts they hold", MIN_VERSION, error);
            return;
        }
        const bool registered = FRIKApiV2::inst->registerFrameCallback(
            TAG,
            static_cast<std::uint32_t>(FRIKApiV2::FramePhase::BeforeArmSolve),
            [](std::uint32_t, void*) noexcept {
                try {
                    onBeforeArmSolve();
                } catch (const std::exception& e) {
                    logger::error("Hand placement: {}", e.what());
                } catch (...) {
                    logger::error("Hand placement: an unknown exception");
                }
            },
            nullptr,
            FRIKApiV2::HAND_POSE_PRIORITY_DEFAULT);
        _frik = registered;
        FRIKApiV2::inst->registerFrameCallback(
            TAG_GUN,
            static_cast<std::uint32_t>(FRIKApiV2::FramePhase::AfterWeaponPosition),
            [](std::uint32_t, void*) noexcept {
                try {
                    onAfterWeaponPosition();
                } catch (const std::exception& e) {
                    logger::error("Hand placement (holding the gun back): {}", e.what());
                } catch (...) {
                    logger::error("Hand placement (holding the gun back): an unknown exception");
                }
            },
            nullptr,
            FRIKApiV2::HAND_POSE_PRIORITY_DEFAULT);
        FRIKApiV2::inst->registerFrameCallback(
            TAG_DRAWN,
            static_cast<std::uint32_t>(FRIKApiV2::FramePhase::AfterWorldFinal),
            [](std::uint32_t, void*) noexcept {
                try {
                    onAfterWorldFinal();
                } catch (const std::exception& e) {
                    logger::error("Hand placement (the hand as drawn): {}", e.what());
                } catch (...) {
                    logger::error("Hand placement (the hand as drawn): an unknown exception");
                }
            },
            nullptr,
            FRIKApiV2::HAND_POSE_PRIORITY_DEFAULT);
        logger::info("Hand placement: FRIK {} (API v2.{}){}",
            FRIKApiV2::inst->getModVersion(),
            FRIKApiV2::inst->getVersion(),
            registered ? "" : ", but its frame callback was refused");
    }

    void HandPlacement::place(const RE::NiTransform& wristInWeapon, const bool overGrip)
    {
        _wristInWeapon = wristInWeapon;
        _overGrip = overGrip;
        if (!_placing) {
            logger::info("Hand placement: the offhand on the part it holds");
            _drawnOff = 0.0f;
        }
        _placing = true;
    }

    void HandPlacement::release()
    {
        if (_placing) {
            logger::info("Hand placement: the offhand back to the controller (drawn {:.1f} units off its place at most)", _drawnOff);
        }
        _placing = false;
    }

    void HandPlacement::holdAtController(const bool hold)
    {
        _atController = hold;
    }

    bool HandPlacement::isGunHeldByBoth()
    {
        return _frik && FRIKApiV2::inst->isOffHandGrippingWeapon();
    }

    void HandPlacement::blockTwoHandedHold(const bool block)
    {
        if (_frik) {
            if (block != _blocked) {
                FRIKApiV2::inst->blockOffHandWeaponGripping(TAG, block);
                _blocked = block;
            }
            return;
        }
        // no FRIK API: the grip hidden from the game and other mods
        if (block != _suppressed) {
            if (block) {
                f4cf::input::suppressor().suppress(TAG, f4cf::input::Hand::Offhand, vr::k_EButton_Grip);
            } else {
                f4cf::input::suppressor().release(TAG);
            }
            _suppressed = block;
        }
    }

    void HandPlacement::holdGunBack(const float distance)
    {
        _gunBack = distance;
    }

    void HandPlacement::onAfterWeaponPosition()
    {
        _gunBackNow += (_gunBack - _gunBackNow) * GUN_EASE;
        auto* weapon = game::getWeaponNode();
        if (_gunBackNow < 0.05f || !weapon) {
            return;
        }
        // FRIK places the gun anew each frame: this is on top of it, along the gun's own barrel
        weapon->local.translate = common::MatrixUtils::localToWorldPoint(weapon->local, RE::NiPoint3(0.0f, -_gunBackNow, 0.0f));
        RE::NiNodeUtils::UpdateTransformsDown(weapon, true);
    }

    void HandPlacement::onAfterWorldFinal()
    {
        const auto* weapon = game::getWeaponNode();
        RE::NiTransform wrist;
        const auto wand = gunHandWand();
        if (!weapon || !wand || !FRIKApiV2::inst->getBoneWorldTransform("LArm_Hand", &wrist)) {
            _drawnWrist.reset();
            _weaponInWand.reset();
            return;
        }
        _drawnWrist = common::MatrixUtils::worldToLocalTransform(weapon->world, wrist);
        _weaponInWand = common::MatrixUtils::worldToLocalTransform(*wand, weapon->world);
        if (_placing && _published) {
            _drawnOff = (std::max)(_drawnOff, (_drawnWrist->translate - _wristInWeapon.translate).Length());
        }
    }

    RE::NiTransform HandPlacement::expectedWeapon(const RE::NiNode* weapon)
    {
        // ROCK, holding the gun with both hands, turns and moves it after the arms are solved: where the weapon is now isn't
        // where it will be drawn. That is as it was drawn last frame, gone along with the gun hand since
        const auto wand = _overGrip && _weaponInWand ? gunHandWand() : std::nullopt;
        return wand ? common::MatrixUtils::localToWorldTransform(*wand, *_weaponInWand) : weapon->world;
    }

    void HandPlacement::onBeforeArmSolve()
    {
        // the held hand follows the gun: its place is in the weapon's space, published each frame from where the weapon is
        auto* weapon = game::getWeaponNode();
        if (!_placing || !weapon || RE::VRSettings::IsLeftHandedMode()) {
            RE::NiTransform tracked;
            if (_atController && FRIKApiV2::inst->getTrackedHandTransform(FRIKApiV2::Hand::Offhand, FRIKApiV2::TrackedHandKind::FirstPersonHand, &tracked)) {
                _published = FRIKApiV2::inst->setHandWorldTransform(TAG, FRIKApiV2::Hand::Offhand, tracked, PRIORITY);
                return;
            }
            if (_published) {
                FRIKApiV2::inst->clearHandWorldTransform(TAG, FRIKApiV2::Hand::Offhand);
                _published = false;
            }
            return;
        }
        const auto world = common::MatrixUtils::localToWorldTransform(expectedWeapon(weapon), _wristInWeapon);
        _published = FRIKApiV2::inst->setHandWorldTransform(TAG, FRIKApiV2::Hand::Offhand, world, _overGrip ? PRIORITY_OVER_GRIP : PRIORITY);
    }
}
