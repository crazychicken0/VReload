#include "MagazineVisuals.h"

#include "Config.h"
#include "MagazineAddons.h"
#include "ReloadScripts.h"
#include "core/common/MatrixUtils.h"
#include "core/game/GameUtils.h"
#include "core/game/PlayerNodes.h"
#include "vr/game/Skelly.h"
#include "vr/game/VRPlayerNodes.h"

namespace
{
    // gravity, in game units a second squared (a unit is about 1.43 cm)
    constexpr float GRAVITY = 686.0f;

    // how fast a dropped magazine starts down, and how fast it turns over as it falls (radians a second)
    constexpr float DROP_START_SPEED = 40.0f;
    constexpr float DROP_SPIN = 3.0f;

    // how fast an ejected magazine slides out of the gun along its slide before it falls (units a second)
    constexpr float SLIDE_OUT_SPEED = 120.0f;

    // the farthest the reload animation's hold may put the magazine's middle from the palm to be used (game units)
    constexpr float MAX_HOLD_MISS = 12.0f;

    // how long a magazine lies on the floor, and the most that lie there at once (the oldest goes first)
    constexpr float DROPPED_LIFETIME = 30.0f;
    constexpr std::size_t MAX_DROPPED = 8;

    // a fall that never meets the floor (off a ledge) ends this far below where it started
    constexpr float MAX_FALL = 2000.0f;

    // the hold recorder: how far the magazine has moved from its place in the gun to be out of it, how near the hand's
    // bone its middle is while held, how little it moves in the hand's space from one frame to the next to be held
    // still, and the fewest frames of that which make a hold
    constexpr float OUT_OF_GUN_DISTANCE = 3.0f;
    constexpr float HELD_DISTANCE = 25.0f;
    constexpr float STILL_MOVE = 0.4f;
    constexpr float STILL_TURN = 0.06f;
    constexpr std::size_t MIN_HOLD_FRAMES = 6;

    // the longest frame a fall steps by, so a pause doesn't throw a magazine through the floor
    constexpr float MAX_STEP = 0.1f;

    /**
     * Keeps the animations of an object and all under it out of a copy: taken off while it's copied, and put back after.
     *
     * A modded magazine can have an animation of its own (its rounds moving up), which the game leaves unready and never plays.
     * Copying it starts it in the gun, and the game ended on its next frame (GitHub issue 1). A copy is posed by VReload and
     * needs none.
     */
    class AnimationsAside
    {
    public:
        explicit AnimationsAside(RE::NiAVObject* object)
        {
            take(object);
        }

        ~AnimationsAside()
        {
            for (auto& [object, controllers] : _taken) {
                object->controllers = std::move(controllers);
            }
        }

        AnimationsAside(const AnimationsAside&) = delete;
        AnimationsAside& operator=(const AnimationsAside&) = delete;

        [[nodiscard]] std::size_t count() const
        {
            return _taken.size();
        }

    private:
        void take(RE::NiAVObject* object)
        {
            if (object->controllers) {
                _taken.emplace_back(object, std::move(object->controllers));
            }
            if (auto* node = object->IsNode()) {
                for (const auto& child : node->children) {
                    if (child) {
                        take(child.get());
                    }
                }
            }
        }

        std::vector<std::pair<RE::NiAVObject*, RE::NiPointer<RE::NiTimeController>>> _taken;
    };

    // shows every object under this one: the rounds of a magazine, which the game hides while the gun is empty
    void showDescendants(RE::NiAVObject* object)
    {
        if (const auto* node = object ? object->IsNode() : nullptr) {
            for (const auto& child : node->children) {
                if (child) {
                    RE::NiNodeUtils::SetVisible(child.get(), true);
                    showDescendants(child.get());
                }
            }
        }
    }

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
            const auto* offhand = game::getOffhandWandNode();
            if (_slideWorld) {
                // on its slide into the gun: where the slide has it, the hand placed on it
                place(_inHand.get(), copiesParent(), *_slideWorld);
            } else if (offhand) {
                std::optional<RE::NiTransform> world;
                // as the game's reload animation holds it, in the hand FRIK draws
                if (_objectInWrist) {
                    if (const auto bone = offhandBone()) {
                        world = common::MatrixUtils::localToWorldTransform(*bone, *_objectInWrist);
                        world->scale = _inHandScale;
                    }
                }
                // else turned with the offhand wand, whose world the engine already has this frame, and its middle in the
                // palm of the hand FRIK draws, which isn't where the wand is
                if (!world) {
                    world = inHandWorld(_inHandKey, offhand->world, _inHandLocal);
                }
                place(_inHand.get(), copiesParent(), *world);
                _heldInWand = common::MatrixUtils::worldToLocalTransform(offhand->world, *world);
            }
        }
        _slideWorld.reset();

        updateDropped((std::min)(dt, MAX_STEP));
    }

    void MagazineVisuals::dropFromGun(const GunMagazine& magazine, const RE::NiPoint3& slideOut, const RE::NiPoint3& thrown)
    {
        if (magazine.object) {
            drop(magazine.object, magazine.object->world, slideOut, thrown);
        }
    }

    std::optional<RE::NiTransform> MagazineVisuals::heldByController() const
    {
        const auto* offhand = game::getOffhandWandNode();
        if (!_inHand || !_heldInWand || !offhand) {
            return std::nullopt;
        }
        return common::MatrixUtils::localToWorldTransform(offhand->world, *_heldInWand);
    }

    std::optional<MagazineVisuals::HeldStatus> MagazineVisuals::heldStatus() const
    {
        const auto bone = offhandBone();
        if (!_inHand || !bone) {
            return std::nullopt;
        }
        const auto shape = common::MatrixUtils::localToWorldTransform(_inHand->world, _inHandShape);
        return HeldStatus{ .key = _inHandKey, .shapeInWrist = common::MatrixUtils::worldToLocalTransform(*bone, shape) };
    }

    std::optional<RE::NiTransform> MagazineVisuals::findHold(RE::NiNode* weapon, const GunMagazine& magazine, const ReloadScript::MagazineHold* hold)
    {
        // set by hand for this magazine: used as it is
        if (const auto shapeInWrist = MagazineAddons::findHold(magazine.key)) {
            RE::NiTransform identity;
            identity.MakeIdentity();
            return common::MatrixUtils::localToWorldTransform(*shapeInWrist, common::MatrixUtils::worldToLocalTransform(magazine.shapeInMagazine, identity));
        }
        if (!hold || !hold->inWrist) {
            return std::nullopt;
        }
        const auto inBone = inMagazineBone(weapon, magazine);
        if (!inBone) {
            return std::nullopt;
        }
        const auto objectInWrist = common::MatrixUtils::localToWorldTransform(*hold->inWrist, *inBone);
        // the magazine's middle against the palm (between the wrist and the middle finger's knuckle, as the body FRIK draws
        // has them): an animation of another magazine (the SMG's drum against its stick) puts it out of the hand
        const auto wrist = game::Skelly::findBoneWorldTransform("LArm_Hand");
        const auto knuckle = game::Skelly::findBoneWorldTransform("LArm_Finger31");
        if (!wrist || !knuckle) {
            return objectInWrist;
        }
        const auto palm = common::MatrixUtils::worldToLocalPoint(*wrist, (wrist->translate + knuckle->translate) * 0.5f);
        const auto middle = common::MatrixUtils::localToWorldPoint(objectInWrist, magazine.centerInMagazine);
        const float miss = common::MatrixUtils::vec3Len(middle - palm);
        const bool fits = miss <= MAX_HOLD_MISS;
        logger::info("Manual reload: the reload animation's hold puts magazine '{}''s middle {:.1f} units from the palm{}",
            magazine.key,
            miss,
            fits ? "" : std::format(" (more than {:.0f}): held in the palm instead", MAX_HOLD_MISS));
        return fits ? std::optional(objectInWrist) : std::nullopt;
    }

    std::optional<RE::NiTransform> MagazineVisuals::inMagazineBone(RE::NiNode* weapon, const GunMagazine& magazine)
    {
        auto* bone = RE::NiNodeUtils::FindNode(weapon, "WeaponMagazine");
        if (!bone || !magazine.object) {
            return std::nullopt;
        }
        // under the bone: its locals up to it, which hold while the engine leaves a hidden magazine's world stale
        // CommonLibF4's NiTransform starts with a zero rotation, not the identity
        RE::NiTransform inBone;
        inBone.MakeIdentity();
        for (const RE::NiAVObject* up = magazine.object; up; up = up->parent) {
            if (up == bone) {
                return inBone;
            }
            inBone = common::MatrixUtils::localToWorldTransform(up->local, inBone);
        }
        // beside it: from where the two are in the weapon
        const auto magWorld = common::MatrixUtils::localToWorldTransform(weapon->world, magazine.inWeapon);
        return common::MatrixUtils::worldToLocalTransform(bone->world, magWorld);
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
        // a full magazine from the pouch: its rounds shown, which the game hides on the gun's empty one
        auto copied = copy(magazine.object, true);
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
        _inHandKey = magazine.key;
        _inHandScale = magWorld.scale;
        _heldInWand.reset();
        _objectInWrist.reset();

        // held as the game's reload animation holds it, when the gun's script measured that (the right-handed body's left
        // hand only): the animation's WeaponMagazine bone in the wrist's space, then the magazine in the bone's
        const auto* script = ReloadScripts::find(magazine.formId);
        const bool hasHold = script && script->magazineHold && !RE::VRSettings::IsLeftHandedMode();
        if (!RE::VRSettings::IsLeftHandedMode()) {
            _objectInWrist = magazine.inWrist ? magazine.inWrist : findHold(weapon, magazine, hasHold ? &*script->magazineHold : nullptr);
        }
        _inHandShape = magazine.shapeInMagazine;

        auto world = inHandWorld(magazine.key, offhand->world, local);
        const auto bone = offhandBone();
        if (_objectInWrist && bone) {
            world = common::MatrixUtils::localToWorldTransform(*bone, *_objectInWrist);
            world.scale = _inHandScale;
        } else if (hasHold && bone) {
            // the animation's hold doesn't fit this magazine: held in the palm, and that hold is the one the slide puts the
            // hand on the magazine by
            _objectInWrist = common::MatrixUtils::worldToLocalTransform(*bone, world);
        }
        place(copied.get(), copiesParent(), world);
        _heldInWand = common::MatrixUtils::worldToLocalTransform(offhand->world, world);
        _inHand = std::move(copied);
        logger::info("Manual reload: magazine '{}' shown in the offhand, {}",
            magazine.key,
            MagazineAddons::findHold(magazine.key) && _objectInWrist ? "as its add-on has it"
            : _objectInWrist                                         ? "as the reload animation holds it"
                                                                     : "in the palm");
    }

    void MagazineVisuals::removeInHand()
    {
        if (_inHand) {
            detach(_inHand.get());
            _inHand.reset();
        }
        _heldInWand.reset();
        _objectInWrist.reset();
        _slideWorld.reset();
    }

    void MagazineVisuals::drop(RE::NiAVObject* source, const RE::NiTransform& world, const RE::NiPoint3& slideOut, const RE::NiPoint3& thrown)
    {
        auto* parent = copiesParent();
        const auto* player = RE::PlayerCharacter::GetSingleton();
        if (!parent || !player) {
            return;
        }
        // as the gun or the hand shows it: an empty magazine's rounds stay hidden
        auto copied = copy(source, false);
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
            .velocity = thrown + RE::NiPoint3(0.0f, 0.0f, -DROP_START_SPEED),
            .spinAxis = RE::NiPoint3(std::cos(angle), std::sin(angle), 0.0f),
            // the player's feet are the floor here
            .floorZ = (std::max)(player->GetPositionZ(), world.translate.z - MAX_FALL),
            .slideLeft = slideOut,
        });
    }

    void MagazineVisuals::updateDropped(const float dt)
    {
        auto* parent = copiesParent();
        for (auto it = _dropped.begin(); it != _dropped.end();) {
            auto& dropped = *it;
            dropped.age += dt;
            const float slideLeft = common::MatrixUtils::vec3Len(dropped.slideLeft);
            if (slideLeft > 0.01f) {
                // out of the gun along its slide first, unturned
                const float step = (std::min)(slideLeft, SLIDE_OUT_SPEED * dt);
                const auto move = dropped.slideLeft * (step / slideLeft);
                dropped.world.translate += move;
                dropped.slideLeft -= move;
            } else if (!dropped.landed) {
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

    RE::NiPointer<RE::NiAVObject> MagazineVisuals::copy(RE::NiAVObject* object, const bool showAll)
    {
        if (!object) {
            return {};
        }
        if (hasSkinnedShape(object)) {
            logger::sampleWarn(30000, "Manual reload: the magazine '{}' is a skinned mesh, which VReload doesn't copy", object->name.c_str());
            return {};
        }
        RE::NiAVObject* clone = nullptr;
        {
            const AnimationsAside aside(object);
            if (aside.count() > 0) {
                logger::debug("Manual reload: '{}' is copied without the animation of {} part(s)", object->name.c_str(), aside.count());
            }
            RE::NiCloningProcess cloning;
            clone = static_cast<RE::NiAVObject*>(object->Clone(cloning));
        }
        if (!clone) {
            return {};
        }
        RE::NiPointer<RE::NiAVObject> copied(clone);
        // the gun's magazine is hidden when it's copied: the copy is shown
        RE::NiNodeUtils::SetVisible(copied.get(), true);
        if (showAll) {
            showDescendants(copied.get());
        }
        copied->collisionObject.reset();
        copied->local = RE::NiTransform();
        return copied;
    }

    std::optional<RE::NiTransform> MagazineVisuals::offhandBone()
    {
        return game::Skelly::findBoneWorldTransform(RE::VRSettings::IsLeftHandedMode() ? "RArm_Hand" : "LArm_Hand");
    }

    void MagazineVisuals::recordVanillaHold(const GunMagazine& magazine, const int ammoCount)
    {
        auto& rec = _recording;
        auto* weapon = game::getWeaponNode();
        // the hand the game's animation moves: the first-person skeleton's, not the body FRIK poses
        auto* hand = RE::NiNodeUtils::FindNode(game::getFirstPersonSkeleton(), RE::VRSettings::IsLeftHandedMode() ? "RArm_Hand" : "LArm_Hand");
        if (!magazine.object || magazine.key.empty() || !weapon || !hand) {
            if (magazine.object && !hand) {
                logger::sampleWarn(30000, "Manual reload: no hand bone in the first-person skeleton; can't record how the game's reload holds the magazine");
            }
            rec = {};
            return;
        }
        if (rec.key != magazine.key) {
            rec = {};
            rec.key = magazine.key;
        }

        const auto inWeapon = common::MatrixUtils::worldToLocalTransform(weapon->world, magazine.object->world);
        // the reload ended: the gun has more rounds than it had
        if (rec.lastAmmo >= 0 && ammoCount > rec.lastAmmo) {
            finishHoldRun();
            if (rec.bestLength >= MIN_HOLD_FRAMES) {
                g_config.saveMagHold(rec.key, rec.best);
                logger::info("Manual reload: recorded how the game's reload holds the magazine '{}' ({} frames in the hand): at [{:.1f}, {:.1f}, {:.1f}] in the hand bone's space",
                    rec.key,
                    rec.bestLength,
                    rec.best.translate.x,
                    rec.best.translate.y,
                    rec.best.translate.z);
            } else {
                logger::info("Manual reload: the game's reload of '{}' never held the magazine still in the hand (longest {} frames, closest {:.1f} units); no hold recorded",
                    rec.key,
                    rec.bestLength,
                    rec.closest);
            }
            const auto key = rec.key;
            rec = {};
            rec.key = key;
        }
        rec.lastAmmo = ammoCount;

        // the magazine in the gun, from the first frame, and while it's there
        const auto fromRest = inWeapon.translate - rec.restInWeapon.translate;
        const bool outOfGun = rec.hasRest && common::MatrixUtils::vec3Len(fromRest) > OUT_OF_GUN_DISTANCE;
        if (!rec.hasRest || (!outOfGun && rec.run.empty())) {
            rec.restInWeapon = inWeapon;
            rec.hasRest = true;
        }

        // held: out of the gun, near the hand, and moving with it (the same in the hand's space as the frame before)
        const auto inHand = common::MatrixUtils::worldToLocalTransform(hand->world, magazine.object->world);
        const float distance = common::MatrixUtils::vec3Len(magazine.object->worldBound.center - hand->world.translate);
        if (outOfGun) {
            rec.closest = (std::min)(rec.closest, distance);
        }
        bool withHand = outOfGun && distance < HELD_DISTANCE;
        if (withHand && !rec.run.empty()) {
            const auto& last = rec.run.back();
            float turn = 0.0f;
            for (int i = 0; i < 3; ++i) {
                turn += std::abs(inHand.rotate.entry[i].x - last.rotate.entry[i].x) + std::abs(inHand.rotate.entry[i].y - last.rotate.entry[i].y) +
                        std::abs(inHand.rotate.entry[i].z - last.rotate.entry[i].z);
            }
            withHand = common::MatrixUtils::vec3Len(inHand.translate - last.translate) < STILL_MOVE && turn < STILL_TURN;
            if (!withHand) {
                finishHoldRun();
                // this frame may start the next run
                withHand = outOfGun && distance < HELD_DISTANCE;
            }
        }
        if (withHand) {
            rec.run.push_back(inHand);
        } else {
            finishHoldRun();
        }
    }

    void MagazineVisuals::finishHoldRun()
    {
        auto& rec = _recording;
        if (rec.run.size() > rec.bestLength) {
            rec.bestLength = rec.run.size();
            // the middle of the run, away from the grab and the let-go
            rec.best = rec.run[rec.run.size() / 2];
        }
        rec.run.clear();
    }

    RE::NiTransform MagazineVisuals::inHandWorld(const std::string& key, const RE::NiTransform& offhandWand, const RE::NiTransform& inWand)
    {
        // a hold recorded from the game's reload (Config::magHolds) isn't used: FO4VR's reload animates the gun's parts and
        // not the hands, so the magazine's place against the hand bone there says nothing about how a hand holds it
        (void)key;
        // the magazine's middle is at the wand's origin in inWand: moved from there to the palm
        auto world = common::MatrixUtils::localToWorldTransform(offhandWand, inWand);
        const bool leftHanded = RE::VRSettings::IsLeftHandedMode();
        const auto* side = leftHanded ? "RArm_" : "LArm_";
        const auto hand = game::Skelly::findBoneWorldTransform(std::string(side) + "Hand");
        const auto knuckle = game::Skelly::findBoneWorldTransform(std::string(side) + "Finger31");
        if (hand && knuckle) {
            // between the wrist and the middle finger's knuckle
            const auto palm = (hand->translate + knuckle->translate) * 0.5f;
            world.translate += palm - offhandWand.translate;
        } else {
            logger::sampleWarn(30000, "Manual reload: no offhand bones in the player's skeleton; the magazine is held at the controller");
        }
        return world;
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
