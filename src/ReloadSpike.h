#pragma once

#include "AmmoProbe.h"

namespace vreload
{
    /**
     * Phase 1, the ammo-control spike: can VReload own the loaded ammo count?
     *
     * - Watches the player's gun state and logs each vanilla reload: what started it (the buttons held), when in the
     *   reload the count refills, and how long the reload lasts.
     * - Sets the count itself on debug bindings (empty the magazine, fill it from the ammo carried), through
     *   Actor::SetCurrentAmmoCount, and checks that it took.
     * - Optionally vetoes the vanilla refill: puts the count back to what it was when the reload started.
     *
     * Game thread only: call onFrameUpdate from VReload::onFrameUpdate once the player is in the world.
     */
    class ReloadSpike
    {
    public:
        // forceVeto: veto every refill the game makes, whatever bVetoVanillaReload says (manual reload on); neverVeto:
        // veto none, whatever it says (the hold survey, whose reloads must refill)
        void onFrameUpdate(const AmmoSnapshot& snap, bool forceVeto = false, bool neverVeto = false);
        void reset();

        // the game's gun state of the player (RE::GUN_STATE), read the VR way; for logs and devbench
        [[nodiscard]] static std::uint32_t readGunState();

        [[nodiscard]] std::uint32_t lastGunState() const
        {
            return _lastGunState;
        }

        [[nodiscard]] bool isReloading() const
        {
            return _reloading;
        }

        // whether the game refilled the magazine this frame by a reload in hand (not a re-equip's, which every
        // weapon draw makes): VReload undid it if vetoing
        [[nodiscard]] bool vanillaRefillThisFrame() const
        {
            return _refillThisFrame;
        }

        // takes the current count as VReload's own, after something else of VReload's set it this frame, so the next
        // frame doesn't take a rise for the game's refill
        void syncCount();

        // sets the loaded rounds of the equipped weapon and checks it took; logs why
        static void setLoadedAmmo(const AmmoSnapshot& snap, std::uint32_t count, std::string_view why);

        // the rounds of the equipped ammo the player carries, the loaded ones included
        [[nodiscard]] static std::uint32_t carriedAmmo();

        // the rounds a reload loads: the magazine, or what's carried if that's less; one fusion core is a whole magazine
        [[nodiscard]] static std::uint32_t loadableAmmo(const AmmoSnapshot& snap);

        // the weapon in hand takes fusion cores, whose charge its count is
        [[nodiscard]] static bool usesFusionCore();

        [[nodiscard]] std::uint32_t vetoCount() const
        {
            return _vetoCount;
        }

    private:
        void onReloadStarted(const AmmoSnapshot& snap);
        void onReloadEnded(const AmmoSnapshot& snap);
        void handleDebugBindings(const AmmoSnapshot& snap);
        [[nodiscard]] static std::string heldButtons();

        bool _reloading = false;
        std::chrono::steady_clock::time_point _reloadStart;
        std::uint32_t _countAtReloadStart = 0;
        std::uint32_t _lastCount = 0;
        bool _refillSeen = false;
        bool _refillThisFrame = false;
        std::uint32_t _vetoCount = 0;
        std::uint32_t _lastGunState = 0;
        std::chrono::steady_clock::time_point _lastGunStateChange;
        // the weapon of the last frame (0 for none): a count read after a swap is that weapon's, not a refill
        std::uint32_t _lastWeaponFormId = 0;
        // the rounds each weapon had when it was put away, by form ID (one per weapon type in the spike), this session
        std::unordered_map<std::uint32_t, std::uint32_t> _holsteredCounts;
    };
}
