#pragma once

namespace vreload
{
    /**
     * Puts the offhand on a part of the gun it holds (the crank's knob, a magazine), as the game's own first-person reload
     * animation holds it, through FRIK's API v2: VReload says where the wrist goes, in the weapon's space, and FRIK solves
     * the arm to it. Also keeps FRIK's two-handed hold off while a part is being worked.
     *
     * Without FRIK (or one older than API v2.3) the hand isn't placed and the grip is hidden from the game instead.
     * Game thread only.
     */
    class HandPlacement
    {
    public:
        // at game load, once every mod is loaded
        static void initialize();

        [[nodiscard]] static bool hasFrik()
        {
            return _frik;
        }

        // the wrist to put the offhand's hand at, in the weapon's space (the game's matrix convention); kept until
        // released, followed as the gun moves. overGrip: also while ROCK, which holds the gun with this hand, places it
        static void place(const RE::NiTransform& wristInWeapon, bool overGrip = false);

        // the hand back to the controller
        static void release();

        // the hand drawn at the controller, whatever it touches, while no part has it: ROCK and Heisenberg stop a hand at the
        // gun it reaches into, short of the part
        static void holdAtController(bool hold);

        [[nodiscard]] static bool isPlacing()
        {
            return _placing;
        }

        // the gun drawn this far back along its barrel from the hand on it (game units): the other hand holds it still while
        // the gun hand pushes its lever. Eases back to 0
        static void holdGunBack(float distance);

        // whether the gun is held with both hands now, by FRIK or by a mod that tells it so (ROCK), the grip squeezed or not:
        // ROCK's grips are toggled by default
        [[nodiscard]] static bool isGunHeldByBoth();

        // FRIK's two-handed hold kept off (a part is being worked near the offhand)
        static void blockTwoHandedHold(bool block);

    private:
        static void onBeforeArmSolve();
        static void onAfterWeaponPosition();

        inline static float _gunBack = 0.0f;
        inline static float _gunBackNow = 0.0f;

        inline static bool _frik = false;
        inline static bool _placing = false;
        inline static bool _overGrip = false;
        inline static bool _published = false;
        inline static bool _atController = false;
        inline static bool _blocked = false;
        inline static bool _suppressed = false;
        inline static RE::NiTransform _wristInWeapon;
    };
}
