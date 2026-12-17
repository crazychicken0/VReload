#include "MagazineVisuals.h"

#include "core/common/MatrixUtils.h"
#include "core/game/GameUtils.h"
#include "core/game/PlayerNodes.h"
#include "vr/game/VRPlayerNodes.h"

namespace
{
    // gravity, in game units a second squared (a unit is about 1.43 cm)
    constexpr float GRAVITY = 686.0f;

    // how fast a dropped magazine starts down, and how fast it turns over as it falls (radians a second)
    constexpr float DROP_START_SPEED = 40.0f;
    constexpr float DROP_SPIN = 3.0f;

    // how long a magazine lies on the floor, and the most that lie there at once (the oldest goes first)
    constexpr float DROPPED_LIFETIME = 30.0f;
    constexpr std::size_t MAX_DROPPED = 8;

    // a fall that never meets the floor (off a ledge) ends this far below where it started
    constexpr float MAX_FALL = 2000.0f;

    // the longest frame a fall steps by, so a pause doesn't throw a magazine through the floor
    constexpr float MAX_STEP = 0.1f;

    bool hasSkinnedShape(RE::NiAVObject* object)
    {
        if (!object) {
            return false;
        }
        if (auto* geometry = object->IsGeometry()) {
            return geometry->GetRuntimeData().skinInstance != nullptr;
        }
        if (const auto* node = object->IsNode()) {
            for (const auto& child : node->children) {
                if (hasSkinnedShape(child.get())) {
                    return true;
                }
            }
        }
        return false;
    }
}

namespace vreload
{
    void MagazineVisuals::onFrameUpdate(const GunMagazine& magazine, const bool inGun, const bool inHand)
    {
        const auto now = std::chrono::steady_clock::now();
        const float dt = _lastFrame.time_since_epoch().count() == 0 ? 0.0f : std::chrono::duration<float>(now - _lastFrame).count();
        _lastFrame = now;

        setHidden(inGun ? nullptr : magazine.object);

        if (inHand && magazine.object) {
            if (!_inHand) {
                showInHand(magazine);
            }
        } else if (_inHand) {
            removeInHand();
        }
        if (_inHand) {
            // follows the offhand wand, whose world the engine already has this frame
            if (const auto* offhand = game::getOffhandWandNode()) {
                place(_inHand.get(), copiesParent(), common::MatrixUtils::localToWorldTransform(offhand->world, _inHandLocal));
            }
        }

        updateDropped((std::min)(dt, MAX_STEP));
    }

    void MagazineVisuals::dropFromGun(const GunMagazine& magazine)
    {
        if (magazine.object) {
            drop(magazine.object, magazine.object->world);
        }
    }

    void MagazineVisuals::dropFromHand()
    {
        if (_inHand) {
            drop(_inHand.get(), _inHand->world);
        }
        removeInHand();
    }

    void MagazineVisuals::clear()
    {
        setHidden(nullptr);
        removeInHand();
        for (auto& dropped : _dropped) {
            detach(dropped.object.get());
        }
        _dropped.clear();
    }

    void MagazineVisuals::setHidden(RE::NiAVObject* object)
    {
        if (_hidden.get() == object) {
            if (object) {
                // the weapon's own updates may show it again
                RE::NiNodeUtils::SetVisible(object, false);
            }
            return;
        }
        if (_hidden) {
            RE::NiNodeUtils::SetVisible(_hidden.get(), true);
        }
        _hidden.reset(object);
        if (object) {
            RE::NiNodeUtils::SetVisible(object, false);
        }
    }

    void MagazineVisuals::showInHand(const GunMagazine& magazine)
    {
        auto* offhand = game::getOffhandWandNode();
        auto* primary = game::getPrimaryHandWandNode();
        auto* weapon = game::getWeaponNode();
        if (!offhand || !primary || !weapon) {
            return;
        }
        auto copied = copy(magazine.object);
        if (!copied) {
            return;
        }
        // held the way the gun hand holds the gun, turned with the offhand: a pistol's magazine lies along the palm as
        // the grip does; then moved so the magazine's middle is at the hand
        const auto magWorld = common::MatrixUtils::localToWorldTransform(weapon->world, magazine.inWeapon);
        auto local = common::MatrixUtils::worldToLocalTransform(primary->world, magWorld);
        const auto center = common::MatrixUtils::localToWorldPoint(local, magazine.centerInMagazine);
        local.translate -= center;
        _inHandLocal = local;
        place(copied.get(), copiesParent(), common::MatrixUtils::localToWorldTransform(offhand->world, local));
        _inHand = std::move(copied);
        logger::info("Manual reload: magazine shown in the offhand ('{}')", magazine.object->name.c_str());
    }

    void MagazineVisuals::removeInHand()
    {
        if (_inHand) {
            detach(_inHand.get());
            _inHand.reset();
        }
    }

    void MagazineVisuals::drop(RE::NiAVObject* source, const RE::NiTransform& world)
    {
        auto* parent = copiesParent();
        const auto* player = RE::PlayerCharacter::GetSingleton();
        if (!parent || !player) {
            return;
        }
        auto copied = copy(source);
        if (!copied) {
            return;
        }
        if (_dropped.size() >= MAX_DROPPED) {
            detach(_dropped.front().object.get());
            _dropped.erase(_dropped.begin());
        }
        place(copied.get(), parent, world);

        // turned over about a level axis that differs from one drop to the next
        const float angle = static_cast<float>(_dropped.size()) * 2.4f;
        _dropped.push_back(Dropped{
            .object = copied,
            .world = world,
            .velocity = RE::NiPoint3(0.0f, 0.0f, -DROP_START_SPEED),
            .spinAxis = RE::NiPoint3(std::cos(angle), std::sin(angle), 0.0f),
            // the player's feet are the floor here
            .floorZ = (std::max)(player->GetPositionZ(), world.translate.z - MAX_FALL),
        });
    }

    void MagazineVisuals::updateDropped(const float dt)
    {
        auto* parent = copiesParent();
        for (auto it = _dropped.begin(); it != _dropped.end();) {
            auto& dropped = *it;
            dropped.age += dt;
            if (!dropped.landed) {
                dropped.velocity.z -= GRAVITY * dt;
                dropped.world.translate += dropped.velocity * dt;
                dropped.world.rotate = dropped.world.rotate * common::MatrixUtils::getRotationAxisAngle(dropped.spinAxis, DROP_SPIN * dt);
                if (dropped.world.translate.z <= dropped.floorZ) {
                    dropped.world.translate.z = dropped.floorZ;
                    dropped.landed = true;
                    dropped.age = 0.0f;
                }
            }
            if (dropped.landed && dropped.age > DROPPED_LIFETIME) {
                detach(dropped.object.get());
                it = _dropped.erase(it);
                continue;
            }
            place(dropped.object.get(), parent, dropped.world);
            ++it;
        }
    }

    RE::NiPointer<RE::NiAVObject> MagazineVisuals::copy(RE::NiAVObject* object)
    {
        if (!object) {
            return {};
        }
        if (hasSkinnedShape(object)) {
            logger::sampleWarn(30000, "Manual reload: the magazine '{}' is a skinned mesh, which VReload doesn't copy", object->name.c_str());
            return {};
        }
        RE::NiCloningProcess cloning;
        auto* clone = static_cast<RE::NiAVObject*>(object->Clone(cloning));
        if (!clone) {
            return {};
        }
        RE::NiPointer<RE::NiAVObject> copied(clone);
        // the gun's magazine is hidden when it's copied: the copy is shown
        RE::NiNodeUtils::SetVisible(copied.get(), true);
        copied->collisionObject.reset();
        copied->local = RE::NiTransform();
        return copied;
    }

    RE::NiNode* MagazineVisuals::copiesParent()
    {
        auto* node = game::getFirstPersonSkeleton();
        static bool logged = false;
        if (node && !logged) {
            logged = true;
            // the chain up to the scene's root, to see where the copies are in the scene graph
            std::string chain;
            for (const RE::NiAVObject* up = node; up; up = up->parent) {
                chain += std::format("{}'{}'", chain.empty() ? "" : " < ", up->name.c_str());
            }
            logger::info("Manual reload: magazine copies hang from {}", chain);
        }
        return node;
    }

    void MagazineVisuals::place(RE::NiAVObject* object, RE::NiNode* parent, const RE::NiTransform& world)
    {
        if (!object || !parent) {
            return;
        }
        if (object->parent != parent) {
            detach(object);
            parent->AttachChild(object, true);
        }
        object->local = common::MatrixUtils::worldToLocalTransform(parent->world, world);
        RE::NiNodeUtils::UpdateWorldDataDown(object);
    }

    void MagazineVisuals::detach(RE::NiAVObject* object)
    {
        if (object && object->parent) {
            RE::NiPointer<RE::NiAVObject> held;
            object->parent->DetachChild(object, held);
        }
    }
}
