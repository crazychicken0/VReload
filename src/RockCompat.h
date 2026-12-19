#pragma once

namespace vreload
{
    /**
     * Runs beside ROCK (Realistic Overengineered Character Kinetics), which also works the hands, the grip and the reload
     * button:
     *
     * - While a reload works the offhand, the hand is reserved with ROCK, so its grip isn't taken for a two-handed hold of
     *   the gun (the magazine was lost as it reached the gun). Through ROCK's provider API: majors 1 (ROCK 0.9x) and
     *   2 (ROCK 1.0); without either, nothing is reserved.
     * - ROCK reloads with A and lets go of the gun with the grip, so there the magazine release is A (usesRockReload).
     *
     * Heisenberg carries an older ROCK inside its own DLL, with another API; only isHandMod covers it.
     * Game thread only.
     */
    class RockCompat
    {
    public:
        // at game load, once every mod is loaded
        static void initialize();

        // ROCK or Heisenberg runs: a mod that moves the hands by what they touch
        [[nodiscard]] static bool isHandMod()
        {
            return _rock || _heisenberg;
        }

        // the reload button is ROCK's: the grip is left to it
        [[nodiscard]] static bool usesRockReload();

        // the offhand kept from ROCK's two-handed hold while true: called every frame, as the reservation is a short lease
        static void reserveOffhand(bool reserve);

        // reserved now (devbench's state)
        [[nodiscard]] static bool isReserved()
        {
            return _reserved;
        }

    private:
        static bool connect(std::uint32_t major);
        static std::uint32_t request(std::size_t slot);

        inline static bool _rock = false;
        inline static bool _heisenberg = false;
        inline static bool _reserved = false;
        inline static bool _refusalLogged = false;
        // the connected API: its major, 0 for none, its Grab functions, and VReload's owner token in it
        inline static std::uint32_t _major = 0;
        inline static void* const* _grab = nullptr;
        inline static std::uint64_t _owner = 0;
    };
}
