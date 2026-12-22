#pragma once

#include "AmmoProbe.h"

namespace vreload
{
    /**
     * Lets the player try every gun at their own pace, for testing: on bTestAllGuns (bTestModdedGuns: only the guns mods
     * add, not the game's, the DLCs' or the Creation Club's) it gives a gun and plenty of its ammo,
     * waits for kNextTestGunBinding, takes both back and gives the next one. iTestGunNumber is the gun it's at: kept, so
     * a test turned off goes on from there, and setting it jumps to that gun.
     *
     * It leaves the player's things as they were: a gun they already own is used as it is, never added or removed (the
     * console can't say which of two to take), their ammo goes back to the count it had, and their own weapon is
     * equipped again at the end. A gun that crashed the game as it was drawn is skipped from then on. The game can't be saved meanwhile (Game.SetInChargen), so nothing lent gets into a save.
     *
     * Game thread only.
     */
    class GunTest
    {
    public:
        // every frame the player is in the world
        void onFrameUpdate(const AmmoSnapshot& snap);

        [[nodiscard]] bool isRunning() const
        {
            return _step != Step::Idle;
        }

        // a save loaded: it has nothing of what was lent
        void reset();

        struct Status
        {
            bool running = false;
            std::size_t number = 0;
            std::size_t count = 0;
            std::string gun;
            bool ready = false; // the gun is in hand, to be tried
        };

        [[nodiscard]] Status status() const;

    private:
        enum class Step
        {
            Idle,
            Give,
            WaitEquipped,
            Try,
            CheckReturned,
        };

        // ammo lent, and how much of it the player had
        struct Lent
        {
            const RE::TESAmmo* ammo = nullptr;
            std::uint32_t before = 0;
        };

        [[nodiscard]] static bool isAsked();
        void start(const AmmoSnapshot& snap);
        void finish(std::string_view why);
        void go(Step step);
        void lendAmmo(const RE::TESAmmo* ammo, std::uint32_t capacity);
        void takeBack();
        [[nodiscard]] bool isReturned() const;
        void checkReturned() const;
        void saveNumber() const;
        void blockSaving(bool block);
        [[nodiscard]] float secondsInStep() const;

        Step _step = Step::Idle;
        std::chrono::steady_clock::time_point _stepStart;
        std::vector<RE::TESObjectWEAP*> _guns;
        std::size_t _index = 0;
        bool _modsOnly = false;
        std::uint32_t _ownWeapon = 0;
        bool _drawAsked = false;
        bool _savingBlocked = false;
        // what the current gun's turn changed
        const RE::TESObjectWEAP* _gun = nullptr;
        std::uint32_t _gunsBefore = 0;
        std::vector<Lent> _lent;
        int _returnTries = 0;
        // why the test ends once the last gun's return is checked; empty to go on to the next gun
        std::string _ending;

        // the guns that ended the game as they were drawn, kept between runs of it (crashFile): a test goes past them
        void readCrashed();
        // drawing: the gun being drawn now, found there by the next run if the game ends before it is cleared
        void writeCrashed(const RE::TESObjectWEAP* drawing);
        void skipCrashed();
        std::vector<std::string> _crashed;
        bool _drawingNoted = false;
    };
}
