#pragma once

#include "AmmoProbe.h"
#include "ReloadRecorder.h"

namespace vreload
{
    /**
     * Records how the game's reload holds the magazine of every gun, unattended: on bRecordHoldsForAllGuns, it gives the
     * player each playable gun that takes ammo in turn, empties it, plays the game's reload (Actor.PlayIdleAction with
     * ActionReload), and lets MagazineVisuals record the hold while the manual reload stands aside. Then it takes the gun
     * back, and at the end equips the player's own weapon again and turns the setting off. A gun whose magazine already
     * has a hold is only equipped (its magazine's shape known) and skipped.
     *
     * Game thread only.
     */
    class HoldSurvey
    {
    public:
        // every frame the player is in the world; gunMagazineKey is the drawn gun's magazine (ManualReload), empty if none
        void onFrameUpdate(const AmmoSnapshot& snap, const std::string& gunMagazineKey);

        // while the survey runs, the manual reload is off and the game's reload plays
        [[nodiscard]] bool isRunning() const
        {
            return _step != Step::Idle;
        }

        // stops it where it is, the gun given taken back (a load)
        void reset();

    private:
        enum class Step
        {
            Idle,
            Equip,
            WaitEquipped,
            Settle,
            Empty,
            Reload,
            WaitRefill,
            Next,
        };

        void start(const AmmoSnapshot& snap);
        void finish(std::string_view why);
        void go(Step step);
        [[nodiscard]] float secondsInStep() const;
        void takeBack();

        Step _step = Step::Idle;
        std::chrono::steady_clock::time_point _stepStart;
        // the blocking menu asked to close (HoldSurvey.cpp's BLOCKING_MENUS)
        std::string_view _closingMenu;
        std::vector<RE::TESObjectWEAP*> _guns;
        std::size_t _index = 0;
        std::uint32_t _ownWeapon = 0;
        bool _drawAsked = false;
        bool _given = false;
        bool _refilled = false;
        std::chrono::steady_clock::time_point _refilledAt;
        std::string _key;
        bool _needHold = false;
        bool _needAnimation = false;
        ReloadRecorder _recorder;
        int _recorded = 0;
        int _known = 0;
        int _failed = 0;
    };
}
