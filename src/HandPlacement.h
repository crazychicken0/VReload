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
        // released, followed as the gun moves
        static void place(const RE::NiTransform& wristInWeapon);

        // the hand back to the controller
        static void release();

        // the hand drawn at the controller, whatever it touches, while no part has it: ROCK and Heisenberg stop a hand at the
        // gun it reaches into, short of the part
        static void holdAtController(bool hold);

        [[nodiscard]] static bool isPlacing()
        {
            return _placing;
        }

        // FRIK's two-handed hold kept off (a part is being worked near the offhand)
        static void blockTwoHandedHold(bool block);

    private:
        static void onBeforeArmSolve();

        inline static bool _frik = false;
        inline static bool _placing = false;
        inline static bool _published = false;
        inline static bool _atController = false;
        inline static bool _blocked = false;
        inline static bool _suppressed = false;
        inline static RE::NiTransform _wristInWeapon;
    };
}
