#pragma once

namespace vreload
{
    /**
     * A plain-values snapshot of the player's equipped weapon and its loaded ammo, read straight from the game's
     * structures with no game function calls (so no unverified VR addresses are touched).
     */
    struct AmmoSnapshot
    {
        bool hasWeapon = false;
        std::uint32_t weaponFormId = 0;
        std::string weaponName;
        std::string ammoName;
        std::uint32_t ammoCount = 0; // EquippedWeaponData::ammoCount: rounds in the magazine
        std::uint32_t ammoCapacity = 0; // the instance's capacity, as modded (0 for melee/unarmed)
        bool isGun = false; // a ranged weapon fired by its trigger, not a melee one, a grenade or a mine
        bool hairTrigger = false; // it has a hair trigger receiver

        bool sameLoadout(const AmmoSnapshot& other) const
        {
            return hasWeapon == other.hasWeapon && weaponFormId == other.weaponFormId;
        }
    };

    /**
     * Phase 0 probe: reads the snapshot each frame and logs when the weapon or the loaded count changes, plus a
     * periodic line, so the log shows the live count as you shoot and reload.
     */
    class AmmoProbe
    {
    public:
        static AmmoSnapshot read();

        // the drawn gun's own click when it's fired empty, as modded; null when it has none
        static const RE::BGSSoundDescriptorForm* dryFireSound();

        void onFrameUpdate(float logIntervalSec);

        void reset()
        {
            _last = {};
            _lastPeriodicLog = {};
        }

        const AmmoSnapshot& last() const
        {
            return _last;
        }

    private:
        AmmoSnapshot _last;
        std::chrono::steady_clock::time_point _lastPeriodicLog{};
    };
}
