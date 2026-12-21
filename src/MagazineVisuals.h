#pragma once

#include "ReloadScripts.h"

namespace vreload
{
    /**
     * Phase 3: what the manual reload looks like. The gun's own magazine (its mesh, as the weapon's 3D has it) is
     * hidden while it is out of the gun; a copy of it is held in the offhand while one is in hand; and a copy falls out
     * of the gun on an eject (or out of the hand when it lets go away from the well), to the floor, and lies there a
     * while.
     *
     * Only for a magazine VReload knows (the built-in table or an add-on, MagazineTable.h): on any other gun nothing is
     * hidden or copied. Game thread only.
     */
    class MagazineVisuals
    {
    public:
        /**
         * The gun's magazine this frame: the object of the weapon's 3D that is the magazine (all of its shapes), its
         * transform in the weapon's space and the point of it the hand holds, measured while it was shown; null when
         * the gun has no known magazine.
         */
        struct GunMagazine
        {
            RE::NiAVObject* object = nullptr;
            RE::NiTransform inWeapon;
            RE::NiPoint3 centerInMagazine;
            // its main shape, which an add-on's hold is for
            RE::NiTransform shapeInMagazine;
            // its shape's name without the ":n": the key of its hold (Config::magHolds)
            std::string key;
            // how the hand holds it, when that's known for this very object (a scripted reload's ammo part)
            std::optional<RE::NiTransform> inWrist;
            // the gun's form ID, for its reload script's holds (ReloadScripts)
            std::uint32_t formId = 0;
        };

        /**
         * While the game plays its own reload (the manual reload off): records how its animation holds the magazine, the
         * magazine in the first-person skeleton's offhand hand bone's space while the two move together away from the
         * gun, and saves it for the magazine when the reload ends (the gun refilled). Every frame the gun is drawn.
         */
        void recordVanillaHold(const GunMagazine& magazine, int ammoCount);

        /**
         * Every frame: hides the gun's magazine unless it is in the gun, shows the one in hand, moves the dropped ones.
         */
        void onFrameUpdate(const GunMagazine& magazine, bool inGun, bool inHand);

        // a copy of the gun's magazine falls out of it, after sliding out along slideOut (world space; none if zero), or
        // knocked away at thrown (world space, units a second)
        void dropFromGun(const GunMagazine& magazine, const RE::NiPoint3& slideOut = {}, const RE::NiPoint3& thrown = {});

        // where the magazine in hand would be if the controller alone held it (as the hand held it the last frame it was
        // free): what pushes it along its slide, as the hand drawn then is placed on the magazine; none with nothing in hand
        [[nodiscard]] std::optional<RE::NiTransform> heldByController() const;

        // the magazine in hand this frame is on its slide, at this world transform; none: in the hand. Before
        // onFrameUpdate
        void setSlide(const std::optional<RE::NiTransform>& world)
        {
            _slideWorld = world;
        }

        // the magazine in hand in the offhand's wrist space, as the game's reload animation holds it (the gun's script's
        // magazine hold); none without one
        [[nodiscard]] const std::optional<RE::NiTransform>& objectInWrist() const
        {
            return _objectInWrist;
        }

        // the magazine in hand falls out of it
        void dropFromHand();

        // a copy of the object, shown, with no parent; null if it can't be copied (a skinned mesh). showAll shows
        // everything under it too (a full magazine's rounds); else what was hidden stays hidden
        static RE::NiPointer<RE::NiAVObject> copy(RE::NiAVObject* object, bool showAll);

        // the node the copies hang from: the player's first-person 3D, the lit scene the gun itself is drawn in (a lit
        // mesh hung outside it, under the wands or the world's root, isn't drawn); placed in world space each frame
        static RE::NiNode* copiesParent();

        // places a copy under copiesParent() at a world transform
        static void place(RE::NiAVObject* object, RE::NiNode* parent, const RE::NiTransform& world);

        static void detach(RE::NiAVObject* object);

        // the magazine object in the gun's WeaponMagazine bone's space, the bone the reload animation moves; none
        // without the bone
        static std::optional<RE::NiTransform> inMagazineBone(RE::NiNode* weapon, const GunMagazine& magazine);

        // the magazine object in the offhand's wrist space: as an add-on has it (MagazineAddons::findHold), else as the
        // reload animation holds it (hold; null for a gun without one); none without either, without the bone, or when the
        // animation puts the magazine's middle out of the palm (it is another magazine's)
        static std::optional<RE::NiTransform> findHold(RE::NiNode* weapon, const GunMagazine& magazine, const ReloadScript::MagazineHold* hold);

        // the magazine in hand, for devbench's state: its main shape in the drawn wrist's space, what an add-on's hold is
        struct HeldStatus
        {
            std::string key;
            RE::NiTransform shapeInWrist;
        };

        [[nodiscard]] std::optional<HeldStatus> heldStatus() const;

        // whether the object is the one hidden this frame
        [[nodiscard]] bool isHidden(const RE::NiAVObject* object) const
        {
            return object && _hidden.get() == object;
        }

        // gives the gun its magazine back and takes every copy out of the world: on a weapon put away, and before a load
        void clear();

    private:
        struct Dropped
        {
            RE::NiPointer<RE::NiAVObject> object;
            RE::NiTransform world;
            RE::NiPoint3 velocity;
            RE::NiPoint3 spinAxis;
            float floorZ = 0.0f;
            float age = 0.0f;
            bool landed = false;
            // what is left of its slide out of the gun, before it falls
            RE::NiPoint3 slideLeft;
        };

        void setHidden(RE::NiAVObject* object);
        void showInHand(const GunMagazine& magazine);
        void removeInHand();
        void drop(RE::NiAVObject* source, const RE::NiTransform& world, const RE::NiPoint3& slideOut = {}, const RE::NiPoint3& thrown = {});
        void updateDropped(float dt);

        // where the magazine in hand is: as the game's reload holds it (its recorded hold) in the hand FRIK draws; else
        // turned with the offhand wand (inWand, in its space), its middle in the palm
        static RE::NiTransform inHandWorld(const std::string& key, const RE::NiTransform& offhandWand, const RE::NiTransform& inWand);

        // the offhand's hand bone, as the body FRIK draws has it (the flattened bone tree)
        static std::optional<RE::NiTransform> offhandBone();

        // what the hold recorder knows of the reload playing
        struct HoldRecording
        {
            std::string key;
            RE::NiTransform restInWeapon; // the magazine in the gun, in the weapon's space
            bool hasRest = false;
            int lastAmmo = -1;
            std::vector<RE::NiTransform> run; // the frames, in a row, the magazine has moved with the hand
            RE::NiTransform best;
            std::size_t bestLength = 0;
            float closest = 1e9f; // the closest the magazine came to the hand, for the log
        };

        void finishHoldRun();

        RE::NiPointer<RE::NiAVObject> _hidden;
        RE::NiPointer<RE::NiAVObject> _inHand;
        // the magazine in hand, in the offhand wand's space
        RE::NiTransform _inHandLocal;
        std::optional<RE::NiTransform> _objectInWrist;
        // the magazine in hand in the offhand wand's space, the last frame the hand held it free
        std::optional<RE::NiTransform> _heldInWand;
        std::optional<RE::NiTransform> _slideWorld;
        float _inHandScale = 1.0f;
        std::vector<Dropped> _dropped;
        std::chrono::steady_clock::time_point _lastFrame;
        std::string _inHandKey;
        RE::NiTransform _inHandShape;
        HoldRecording _recording;
    };
}
