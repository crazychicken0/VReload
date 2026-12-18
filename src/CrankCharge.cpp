#include "CrankCharge.h"

#include "Config.h"
#include "HandPlacement.h"
#include "MagazineVisuals.h"
#include "ReloadHints.h"
#include "ReloadSpike.h"
#include "ScriptedReload.h"
#include "core/common/MatrixUtils.h"
#include "core/game/PlayerNodes.h"
#include "vr/game/VRPlayerNodes.h"
#include "vr/input/VRControllersHaptic.h"

namespace
{
    // how near the handle's circle the hand takes it (and FRIK stops taking the hand for a two-handed hold), and how
    // far from it the hold is lost
    constexpr float TAKE_DISTANCE = 9.0f;
    constexpr float RELEASE_DISTANCE = 14.0f;
    constexpr float LOSE_DISTANCE = 25.0f;
    // the winding one charge takes, and how far the hand goes one way before that way is the winding's
    constexpr float DEGREES_PER_CHARGE = 360.0f;
    constexpr float DIRECTION_TAKEN = 20.0f;

    float distanceBetween(const RE::NiPoint3& a, const RE::NiPoint3& b)
    {
        const auto d = a - b;
        return std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    }

    // how far the point is from the handle's circle
    float distanceToCircle(const RE::NiPoint3& p, const vreload::ReloadScript::Crank& crank)
    {
        const auto arm = p - crank.pivot;
        const float along = arm.Dot(crank.axis);
        const auto flat = arm - crank.axis * along;
        const float radial = std::sqrt(flat.Dot(flat)) - crank.radius;
        return std::sqrt(radial * radial + along * along);
    }

    // the turn by the angle (degrees) about the unit axis
    RE::NiMatrix3 rotationAbout(const RE::NiPoint3& a, const float degrees)
    {
        const float r = degrees * 0.01745329f;
        const float c = std::cos(r);
        const float s = std::sin(r);
        const float t = 1.0f - c;
        RE::NiMatrix3 m;
        m.entry[0][0] = c + a.x * a.x * t;
        m.entry[0][1] = a.x * a.y * t - a.z * s;
        m.entry[0][2] = a.x * a.z * t + a.y * s;
        m.entry[1][0] = a.y * a.x * t + a.z * s;
        m.entry[1][1] = c + a.y * a.y * t;
        m.entry[1][2] = a.y * a.z * t - a.x * s;
        m.entry[2][0] = a.z * a.x * t - a.y * s;
        m.entry[2][1] = a.z * a.y * t + a.x * s;
        m.entry[2][2] = c + a.z * a.z * t;
        return m;
    }

    RE::NiMatrix3 multiply(const RE::NiMatrix3& a, const RE::NiMatrix3& b)
    {
        RE::NiMatrix3 m;
        for (int i = 0; i < 3; ++i) {
            for (int j = 0; j < 3; ++j) {
                m.entry[i][j] = a.entry[i][0] * b.entry[0][j] + a.entry[i][1] * b.entry[1][j] + a.entry[i][2] * b.entry[2][j];
            }
        }
        return m;
    }

    RE::NiPoint3 apply(const RE::NiMatrix3& m, const RE::NiPoint3& p)
    {
        return { m.entry[0][0] * p.x + m.entry[0][1] * p.y + m.entry[0][2] * p.z,
            m.entry[1][0] * p.x + m.entry[1][1] * p.y + m.entry[1][2] * p.z,
            m.entry[2][0] * p.x + m.entry[2][1] * p.y + m.entry[2][2] * p.z };
    }

    bool gripDown()
    {
        return input::controllers().isPressHeldDown(input::Hand::Offhand, vr::k_EButton_Grip);
    }
}

namespace vreload
{
    void CrankCharge::onFrameUpdate(const AmmoSnapshot& snap, const ReloadScript& script)
    {
        if (!script.crank || snap.weaponFormId != _formId) {
            clear();
            _formId = snap.weaponFormId;
        }
        auto* weapon = game::getWeaponNode();
        if (!script.crank || !weapon) {
            return;
        }
        const auto& crank = *script.crank;
        // the palm: the hand FRIK draws, or once the crank is held (FRIK then draws the hand on the knob) the controller,
        // carrying the palm where it was in it when the knob was taken
        std::optional<RE::NiPoint3> palm;
        const auto* wand = game::getOffhandWandNode();
        if (_grabbed && _palmInWand && wand) {
            palm = common::MatrixUtils::worldToLocalPoint(weapon->world, common::MatrixUtils::localToWorldPoint(wand->world, *_palmInWand));
        } else {
            palm = ScriptedReload::offhandInWeapon(weapon);
        }
        const bool down = gripDown();
        const float fromCircle = palm ? distanceToCircle(*palm, crank) : 1e9f;

        // near the handle the grip is the crank's, not a two-handed hold
        if (!_suppressed && fromCircle < TAKE_DISTANCE) {
            suppressGrip(true);
        } else if (_suppressed && !_grabbed && fromCircle > RELEASE_DISTANCE) {
            suppressGrip(false);
        }

        if (!_grabbed) {
            if (palm && down && !_gripWasDown && fromCircle < TAKE_DISTANCE) {
                _grabbed = true;
                _lastArm.reset();
                _palmInWand =
                    wand ? std::optional(common::MatrixUtils::worldToLocalPoint(wand->world, common::MatrixUtils::localToWorldPoint(weapon->world, *palm))) : std::nullopt;
                _undecided = 0.0f;
                _direction = 0;
                input::haptics().trigger(input::Hand::Offhand, input::HapticPattern::Tick);
                logger::info("Crank: taken ({:.1f} from the handle's circle)", fromCircle);
            }
        } else if (!palm || !down || fromCircle > LOSE_DISTANCE) {
            _grabbed = false;
            _lastArm.reset();
            logger::info("Crank: let go ({}), {:.0f} degrees toward the next charge", !down ? "grip released" : "the hand left it", _wound);
        } else {
            // the angle the hand goes round the axis this frame: the handle follows it; winding counts like a ratchet
            auto arm = *palm - crank.pivot;
            arm = arm - crank.axis * arm.Dot(crank.axis);
            if (arm.Length() > 0.5f) {
                if (_lastArm) {
                    const auto cross = _lastArm->Cross(arm);
                    const float step = std::atan2(cross.Dot(crank.axis), _lastArm->Dot(arm)) * 57.29578f;
                    _angle = std::fmod(_angle + step, 360.0f);
                    if (_direction == 0) {
                        _undecided += step;
                        if (std::abs(_undecided) >= DIRECTION_TAKEN) {
                            _direction = _undecided > 0.0f ? 1 : -1;
                            _wound += std::abs(_undecided);
                            logger::info("Crank: wound {}", _direction > 0 ? "forward" : "backward");
                        }
                    } else if (step * static_cast<float>(_direction) > 0.0f) {
                        _wound += std::abs(step);
                    }
                    while (_wound >= DEGREES_PER_CHARGE) {
                        _wound -= DEGREES_PER_CHARGE;
                        charge(snap);
                    }
                }
                _lastArm = arm;
            }
        }
        _gripWasDown = down;

        // the hand on the knob, as the game's reload animation holds it while it winds
        if (_grabbed && script.crankHold) {
            const auto knob = crank.pivot + apply(rotationAbout(crank.axis, _angle), crank.handle - crank.pivot);
            RE::NiTransform wrist;
            wrist.rotate = script.crankHold->wristRotation;
            wrist.translate = knob + script.crankHold->wristFromGrip;
            wrist.scale = 1.0f;
            HandPlacement::place(wrist);
        } else if (HandPlacement::isPlacing()) {
            HandPlacement::release();
        }

        poseHandle(script, crank, weapon);

        _status = {};
        _status.active = true;
        _status.atHandle = fromCircle < TAKE_DISTANCE;
        _status.grabbed = _grabbed;
        _status.angle = _angle;
        _status.toCharge = _wound / DEGREES_PER_CHARGE;
        _status.charges = _charges;
        const auto pivot = common::MatrixUtils::localToWorldPoint(weapon->world, crank.pivot);
        const auto axisEnd = common::MatrixUtils::localToWorldPoint(weapon->world, crank.pivot + crank.axis);
        const auto handle = common::MatrixUtils::localToWorldPoint(weapon->world, crank.pivot + apply(rotationAbout(crank.axis, _angle), crank.handle - crank.pivot));
        _status.pivotWorld = { pivot.x, pivot.y, pivot.z };
        _status.axisWorld = { axisEnd.x - pivot.x, axisEnd.y - pivot.y, axisEnd.z - pivot.z };
        _status.handleWorld = { handle.x, handle.y, handle.z };
        // wound either way: the arrow goes the way it's being wound
        if (g_config.showHints && snap.ammoCount < snap.ammoCapacity) {
            if (_grabbed) {
                std::vector<RE::NiPoint3> way;
                for (int i = 0; i <= 10; ++i) {
                    const float ahead = _angle + 11.0f * static_cast<float>(i) * (_direction < 0 ? -1.0f : 1.0f);
                    way.push_back(common::MatrixUtils::localToWorldPoint(weapon->world, crank.pivot + apply(rotationAbout(crank.axis, ahead), crank.handle - crank.pivot)));
                }
                ReloadHints::showArrow(std::move(way));
            } else if (_status.atHandle || snap.ammoCount == 0) {
                ReloadHints::showPart(_copy ? _copy.get() : RE::NiNodeUtils::FindNode(weapon, crank.driver), handle);
            }
        }
        if (palm) {
            const auto world = common::MatrixUtils::localToWorldPoint(weapon->world, *palm);
            _status.palmWorld = { world.x, world.y, world.z };
        }
    }

    void CrankCharge::charge(const AmmoSnapshot& snap)
    {
        const auto loaded = AmmoProbe::read().ammoCount;
        const auto most = (std::min)(snap.ammoCapacity, ReloadSpike::carriedAmmo());
        if (loaded >= most) {
            if (!_fullWarned) {
                logger::info("Crank: no charge ({} loaded, {} capacity, {} cells carried)", loaded, snap.ammoCapacity, ReloadSpike::carriedAmmo());
            }
            _fullWarned = true;
            input::haptics().trigger(input::Hand::Offhand, input::HapticPattern::Error);
            return;
        }
        _fullWarned = false;
        ReloadSpike::setLoadedAmmo(snap, loaded + 1, "crank");
        ++_charges;
        input::haptics().trigger(input::Hand::Offhand, input::HapticPattern::Click);
        input::haptics().trigger(input::Hand::Primary, input::HapticPattern::Tick);
        logger::info("Crank: charged, {} of {}", loaded + 1, snap.ammoCapacity);
    }

    void CrankCharge::poseHandle(const ReloadScript& script, const ReloadScript::Crank& crank, RE::NiNode* weapon)
    {
        // the handle at rest is a copy turned about the axis (the engine's own animation would turn the part back)
        if (std::abs(_angle) < 0.5f && !_grabbed) {
            if (_copy) {
                MagazineVisuals::detach(_copy.get());
                _copy.reset();
            }
            if (_original) {
                RE::NiNodeUtils::SetVisible(_original.get(), true);
            }
            return;
        }
        const auto part = script.parts.find(crank.driver);
        auto* parent = MagazineVisuals::copiesParent();
        if (part == script.parts.end() || part->second.keys.empty() || !parent) {
            return;
        }
        if (!_original) {
            auto* original = RE::NiNodeUtils::FindNode(weapon, crank.driver);
            if (!original) {
                return;
            }
            _original.reset(original);
        }
        if (!_copy) {
            _copy = MagazineVisuals::copy(_original.get(), false);
            if (!_copy) {
                return;
            }
        }
        RE::NiNodeUtils::SetVisible(_original.get(), false);
        const auto& rest = part->second.keys.front().pose;
        const auto turn = rotationAbout(crank.axis, _angle);
        RE::NiTransform pose = rest;
        // the game's matrices are stored transposed (a point goes through rotate.Transpose()): turning the part by T in
        // the weapon's space is rotate * T^T
        pose.rotate = multiply(rest.rotate, turn.Transpose());
        pose.translate = crank.pivot + apply(turn, rest.translate - crank.pivot);
        MagazineVisuals::place(_copy.get(), parent, common::MatrixUtils::localToWorldTransform(weapon->world, pose));
    }

    void CrankCharge::suppressGrip(const bool suppress)
    {
        HandPlacement::blockTwoHandedHold(suppress);
        _suppressed = suppress;
    }

    void CrankCharge::clear()
    {
        if (_suppressed) {
            suppressGrip(false);
        }
        if (_grabbed) {
            HandPlacement::release();
        }
        _palmInWand.reset();
        if (_copy) {
            MagazineVisuals::detach(_copy.get());
            _copy.reset();
        }
        if (_original) {
            RE::NiNodeUtils::SetVisible(_original.get(), true);
            _original.reset();
        }
        _formId = 0;
        _grabbed = false;
        _lastArm.reset();
        _angle = 0.0f;
        _wound = 0.0f;
        _undecided = 0.0f;
        _direction = 0;
        _charges = 0;
        _fullWarned = false;
        _status = {};
    }
}
