#include "GunPlacement.h"

#include "Config.h"
#include "HandPlacement.h"
#include "MeshReader.h"
#include "api/FRIKApiV2.h"
#include "core/common/MatrixUtils.h"
#include "core/game/GameUtils.h"
#include "core/game/PlayerNodes.h"
#include "vr/game/VRPlayerNodes.h"

namespace
{
    using common::MatrixUtils;
    using frik::api::FRIKApiV2;
    using vreload::GripAlign;

    constexpr auto TAG = "VReload_GunPlacement";
    // getWeaponOffset, to leave the guns FRIK places alone
    constexpr std::uint32_t MIN_VERSION = 5;

    GripAlign::Point toPoint(const RE::NiPoint3& p)
    {
        return { p.x, p.y, p.z };
    }

    std::string lowercase(const char* text)
    {
        std::string lower = text ? text : "";
        std::ranges::transform(lower, lower.begin(), [](const unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        return lower;
    }

    std::optional<GripAlign::Point> findTriggerNode(RE::NiNode* weapon)
    {
        const auto* node = RE::NiNodeUtils::FindNode(weapon, "WeaponTrigger");
        return node ? std::optional(toPoint(MatrixUtils::worldToLocalPoint(weapon->world, node->world.translate))) : std::nullopt;
    }

    // the shapes named as a trigger. Not all under the trigger's node: the Broadsider's grip and a plasma gun's valve are too
    void collectTrigger(RE::NiAVObject* object, std::vector<RE::BSTriShape*>& found)
    {
        if (!object || object->GetAppCulled()) {
            return;
        }
        if (auto* shape = object->IsTriShape()) {
            const auto name = lowercase(object->name.c_str());
            if (name.contains("trigger") && !name.contains("guard")) {
                found.push_back(shape);
            }
        } else if (auto* node = object->IsNode()) {
            for (auto& child : node->children) {
                collectTrigger(child.get(), found);
            }
        }
    }

    // the surface of all of the gun that shows, in its own space, three corners a triangle
    void collectSurface(const RE::NiNode* weapon, RE::NiAVObject* object, std::vector<GripAlign::Point>& surface)
    {
        if (!object || object->GetAppCulled()) {
            return;
        }
        if (auto* shape = object->IsTriShape()) {
            for (const auto& corner : vreload::MeshReader::readTriangles(shape)) {
                surface.push_back(toPoint(MatrixUtils::worldToLocalPoint(weapon->world, MatrixUtils::localToWorldPoint(shape->world, corner))));
            }
        } else if (auto* node = object->IsNode()) {
            for (auto& child : node->children) {
                collectSurface(weapon, child.get(), surface);
            }
        }
    }
}

namespace vreload
{
    void GunPlacement::initialize()
    {
        if (!HandPlacement::hasFrik() || FRIKApiV2::inst->getVersion() < MIN_VERSION) {
            logger::info("Gun placement: needs FRIK's API v2.{}; modded guns stay where they are held", MIN_VERSION);
            return;
        }
        // after HandPlacement's own move of the gun (a lower priority runs later)
        FRIKApiV2::inst->registerFrameCallback(
            TAG,
            static_cast<std::uint32_t>(FRIKApiV2::FramePhase::AfterWeaponPosition),
            [](std::uint32_t, void*) noexcept {
                try {
                    onAfterWeaponPosition();
                } catch (const std::exception& e) {
                    logger::error("Gun placement: {}", e.what());
                }
            },
            nullptr,
            FRIKApiV2::HAND_POSE_PRIORITY_DEFAULT - 1);
    }

    void GunPlacement::onAfterWeaponPosition()
    {
        auto* weapon = game::getWeaponNode();
        const auto* gun = game::getEquippedWeapon();
        if (!weapon || !gun || !gun->IsGunWeapon() || !RE::NiNodeUtils::IsVisible(weapon)) {
            _gun = nullptr;
            _left.reset();
            return;
        }
        const auto* frik = FRIKApiV2::inst;
        if (gun != _gun) {
            _gun = gun;
            _settle = {};
            _status = { .gun = game::getEquippedWeaponName() };
            RE::NiTransform offset;
            _status.hasOffset =
                frik->getWeaponOffset(_status.gun.c_str(), FRIKApiV2::WeaponOffsetMode::Weapon, frik->isInPowerArmor(), &offset) != FRIKApiV2::WeaponOffsetSource::None;
            if (const auto known = _known.find(_status.gun); known != _known.end() && !_status.hasOffset) {
                _status.shift = known->second;
            }
        }
        // no one placed the gun this frame (another mod has it): moving it again would add up
        if (_left && _left->translate == weapon->local.translate) {
            return;
        }
        // the player is adjusting the gun in FRIK, which saves what it shows: from then on the gun is FRIK's
        if (frik->isWeaponRepositionModeOpen()) {
            _gun = nullptr;
            _left.reset();
            return;
        }
        FRIKApiV2::ArmChainTransforms arm;
        if (frik->isOffHandGrippingWeapon() || !frik->getArmChain(FRIKApiV2::Hand::Primary, &arm)) {
            _settle.interrupt();
        } else {
            const auto hand = toPoint(MatrixUtils::worldToLocalPoint(weapon->world, arm.hand.translate));
            const auto trigger = findTriggerNode(weapon);
            if (_settle.update(hand, trigger)) {
                measure(weapon, hand, trigger);
            }
        }
        if (g_config.alignGuns && _status.shift && !frik->isFeatureBlocked(FRIKApiV2::Feature::WeaponPositioning)) {
            move(weapon, *_status.shift);
            _left = weapon->local;
        } else {
            _left.reset();
        }
    }

    void GunPlacement::measure(RE::NiNode* weapon, const GripAlign::Point& hand, const std::optional<GripAlign::Point>& trigger)
    {
        _status.measured = true;
        _status.hand = hand;
        _status.triggerNode = trigger;
        _status.triggerMesh.reset();
        _status.triggerShape.clear();
        _status.shift.reset();
        _status.byGrip = false;
        std::vector<RE::BSTriShape*> shapes;
        collectTrigger(weapon, shapes);
        GripAlign::Point low{ 1e9f, 1e9f, 1e9f };
        GripAlign::Point high{ -1e9f, -1e9f, -1e9f };
        for (auto* shape : shapes) {
            GripAlign::Point from{ 1e9f, 1e9f, 1e9f };
            GripAlign::Point to{ -1e9f, -1e9f, -1e9f };
            for (const auto& corner : MeshReader::readTriangles(shape)) {
                const auto p = toPoint(MatrixUtils::worldToLocalPoint(weapon->world, MatrixUtils::localToWorldPoint(shape->world, corner)));
                for (std::size_t i = 0; i < 3; ++i) {
                    from[i] = (std::min)(from[i], p[i]);
                    to[i] = (std::max)(to[i], p[i]);
                }
            }
            if (!GripAlign::looksLikeTrigger(from, to)) {
                continue;
            }
            for (std::size_t i = 0; i < 3; ++i) {
                low[i] = (std::min)(low[i], from[i]);
                high[i] = (std::max)(high[i], to[i]);
            }
            _status.triggerShape = shape->name.c_str();
        }
        if (low[0] <= high[0]) {
            _status.triggerMesh = GripAlign::Point{ (low[0] + high[0]) * 0.5f, (low[1] + high[1]) * 0.5f, (low[2] + high[2]) * 0.5f };
        }
        if (!_status.hasOffset) {
            auto at = _status.triggerMesh;
            if (!at && _status.triggerNode) {
                at = _status.triggerNode;
                (*at)[2] -= GripAlign::NODE_ABOVE;
            }
            if (at) {
                std::vector<GripAlign::Point> surface;
                collectSurface(weapon, weapon, surface);
                _status.shift = GripAlign::shiftByGrip(hand, *at, surface);
                _status.byGrip = _status.shift.has_value();
            }
            if (_status.byGrip) {
                // in the palm by its own grip
            } else if (_status.triggerMesh) {
                _status.shift = GripAlign::shift(hand, *_status.triggerMesh);
            } else if (_status.triggerNode) {
                _status.shift = GripAlign::shiftByNode(hand, *_status.triggerNode);
            }
        }
        if (_status.shift) {
            _known[_status.gun] = *_status.shift;
        } else {
            _known.erase(_status.gun);
        }
        const auto text = [](const std::optional<GripAlign::Point>& p) {
            return p ? std::format("[{:.1f}, {:.1f}, {:.1f}]", (*p)[0], (*p)[1], (*p)[2]) : std::string("none");
        };
        logger::info("Gun placement: '{}' {}; hand {}, trigger node {}, mesh {} '{}', moved by {}{}{}",
            _status.gun,
            _status.hasOffset ? "is placed by FRIK" : "has no FRIK offset",
            text(_status.hand),
            text(_status.triggerNode),
            text(_status.triggerMesh),
            _status.triggerShape,
            text(_status.shift),
            _status.byGrip ? " (its grip into the palm)" : "",
            g_config.alignGuns ? "" : " (off)");
    }

    void GunPlacement::move(RE::NiNode* weapon, const GripAlign::Point& shift)
    {
        const auto before = weapon->local.translate;
        weapon->local.translate = MatrixUtils::localToWorldPoint(weapon->local, RE::NiPoint3(shift[0], shift[1], shift[2]));
        RE::NiNodeUtils::UpdateTransformsDown(weapon, true);

        // FRIK moved the scope's camera and the muzzle flash with the gun before this: they follow the rest of the way (the
        // camera's axes are its own, as in FRIK's WeaponPositionAdjuster)
        if (auto* camera = game::getVRPlayerNodes()->primaryWeaponScopeCamera) {
            const auto by = weapon->local.translate - before;
            camera->local.translate += RE::NiPoint3(by.y, by.x, -by.z);
            RE::NiNodeUtils::UpdateTransformFromParent(camera);
        }
        if (const auto* data = game::getEquippedWeaponData(); data && data->muzzleFlash && data->muzzleFlash->flash3D && data->muzzleFlash->fireNode) {
            data->muzzleFlash->flash3D->local = data->muzzleFlash->fireNode->world;
            RE::NiNodeUtils::UpdateTransformsDown(data->muzzleFlash->flash3D.get(), true);
        }
    }
}
