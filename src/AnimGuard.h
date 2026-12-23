#pragma once

namespace vreload
{
    /**
     * Keeps a gun's running animation from ending the game when a part it moves has lost its blend slots.
     *
     * NiControllerSequence::SetInterpsWeightAndTime writes each part's weight and time into its blend interpolator's array
     * with no check that there is one. A modded gun's part can have an animation the game never readied, and starting it ended
     * the game (GitHub issue 1: the Handmade Pistol's magazine, started by VReload's copy of it, which MagazineVisuals now
     * makes without its animations). This replaces the function with the same one that leaves such a part out, for whatever
     * else may start one; the first time is logged.
     */
    class AnimGuard
    {
    public:
        // at F4SE load, before any animation runs; does nothing where the game's code isn't as expected
        static void install();
    };
}
