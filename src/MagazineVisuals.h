#pragma once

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
        };

        /**
         * Every frame: hides the gun's magazine unless it is in the gun, shows the one in hand, moves the dropped ones.
         */
        void onFrameUpdate(const GunMagazine& magazine, bool inGun, bool inHand);

        // a copy of the gun's magazine falls out of it
        void dropFromGun(const GunMagazine& magazine);

        // the magazine in hand falls out of it
        void dropFromHand();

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
        };

        void setHidden(RE::NiAVObject* object);
        void showInHand(const GunMagazine& magazine);
        void removeInHand();
        void drop(RE::NiAVObject* source, const RE::NiTransform& world);
        void updateDropped(float dt);

        // a copy of the object, shown, with no parent; null if it can't be copied (a skinned mesh). showAll shows
        // everything under it too (a full magazine's rounds); else what was hidden stays hidden
        static RE::NiPointer<RE::NiAVObject> copy(RE::NiAVObject* object, bool showAll);

        // the node the copies hang from: the player's first-person 3D, the lit scene the gun itself is drawn in (a lit
        // mesh hung outside it, under the wands or the world's root, isn't drawn); placed in world space each frame
        static RE::NiNode* copiesParent();

        // where the magazine in hand is: turned with the offhand wand (inWand, in its space), its middle in the palm of
        // the hand FRIK draws, which isn't where the wand is
        static RE::NiTransform inHandWorld(const RE::NiTransform& offhandWand, const RE::NiTransform& inWand);

        // places a copy under copiesParent() at a world transform
        static void place(RE::NiAVObject* object, RE::NiNode* parent, const RE::NiTransform& world);

        static void detach(RE::NiAVObject* object);

        RE::NiPointer<RE::NiAVObject> _hidden;
        RE::NiPointer<RE::NiAVObject> _inHand;
        // the magazine in hand, in the offhand wand's space
        RE::NiTransform _inHandLocal;
        std::vector<Dropped> _dropped;
        std::chrono::steady_clock::time_point _lastFrame;
    };
}
