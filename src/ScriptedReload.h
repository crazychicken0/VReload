#pragma once

#include "AmmoProbe.h"
#include "HandSlap.h"
#include "LeverPush.h"
#include "MagazineVisuals.h"
#include "ReloadScripts.h"

namespace vreload
{
    /**
     * A reload worked by hand step by step, as the game's own reload animation does it (ReloadScripts): the magazine
     * release starts it, the hands do each step, and the gun fills when the last one is done.
     *
     * - A "move" step: the offhand squeezes grip at the step's part (a lever, a bolt, a cover, the breech) and moves it
     *   along the path the animation moves it along; the step is done at the path's end.
     * - An "eject" step plays by itself: the ammo part comes out and falls.
     * - An "insert" step: the offhand takes the ammo from the pouch (ManualReload's pouch zone) and brings it to the
     *   path's last stretch, where it slides in as the hand pushes.
     * - A step that closes the gun (the barrels up, the cylinder in, a cover shut) is also done by flicking the gun
     *   (fFlickSpeed), as with a real break action or revolver; not the first step of a charge after a magazine.
     *
     * While it runs, every moving part of the gun is shown as the animation has it at the moment the steps have reached:
     * the part itself is hidden and a copy of it is posed against the weapon (the engine's own animation would move the
     * part back each frame), so a part the step's driver moves with (a cover opening as the cell comes out) moves too.
     *
     * - A step a spring does (a slide, a charging handle forward) is done by letting the part go; a slide locked back is
     *   pulled back first, which frees it.
     *
     * The part to take glows, and once it's held an arrow shows the way it goes (ReloadHints, bShowHints).
     *
     * - Rounds put in one at a time (an insert's each, bLoadEachRound: the double barrel, the lever action) count as they
     *   go in, and the gun can be closed with any number in. A gun loaded with nothing to open first (a loading gate)
     *   takes a round from the pouch at any time, and fires meanwhile if it had rounds left.
     *
     * Steps after the insert are skipped when the gun had rounds left (a round is still in the chamber). Game thread
     * only.
     */
    class ScriptedReload
    {
    public:
        // the magazine release: starts the reload (true), or does nothing while one runs
        bool start(const AmmoSnapshot& snap, const ReloadScript& script);

        /**
         * After the magazine reload seated a magazine in a gun fired dry: its charging handle, bolt or slide (the script's
         * WeaponBolt moves after its last insert) still has to be worked before it fires. False if the script has none.
         */
        bool startChambering(const AmmoSnapshot& snap, const ReloadScript& script);

        /**
         * Every frame of the magazine reload: a pistol fired dry (its charge only closes the slide: startChambering) shows
         * its slide locked back, from the last shot to the charge. Its script while it's empty; null shows the gun's own.
         */
        void showBoltLockedBack(const ReloadScript* script);

        /**
         * After a bolt action's shot (the game's 'boltChargeStart'): every one of the script's WeaponBolt moves, the
         * others skipped, before it fires again. The gun keeps its rounds (isCycling: ManualReload holds the trigger back
         * meanwhile). False if the script has none.
         */
        bool startCycling(const AmmoSnapshot& snap, const ReloadScript& script);

        // whether the script's bolt is worked after each shot: it has WeaponBolt moves, and it isn't a revolver's cylinder
        [[nodiscard]] static bool hasBoltCycle(const ReloadScript& script);

        // every frame the gun is drawn and the manual reload runs it
        void onFrameUpdate(const AmmoSnapshot& snap, const ReloadScript& script);

        // whether the pouch gives ammo now: the reload waits on an insert and the hand is empty
        [[nodiscard]] bool wantsAmmoFromPouch() const;

        // the offhand took ammo from the pouch (ManualReload's pouch zone)
        bool takeAmmoFromPouch(const AmmoSnapshot& snap, const ReloadScript& script);

        [[nodiscard]] bool isRunning() const
        {
            return _running;
        }

        // a bolt is being cycled after a shot (startCycling): the gun mustn't fire until it closes
        [[nodiscard]] bool isCycling() const
        {
            return _running && _cycling;
        }

        // the gun mustn't fire: a bolt to be worked, or a gun open or not yet chambered while its rounds go in one by one
        [[nodiscard]] bool holdsTrigger() const
        {
            return _running && (_cycling || (_each && !_canFire));
        }

        // rounds go in one by one with one still in the chamber: a shot ends the reload
        [[nodiscard]] bool canFire() const
        {
            return _running && _canFire;
        }

        // the step now is a revolver's hammer, which the gun hand can cock too (cockHammer), until it is done
        [[nodiscard]] bool isAtHammer(const ReloadScript& script) const;
        void cockHammer();

        // its rounds go in one at a time with nothing to open first
        [[nodiscard]] static bool hasLoadingGate(const ReloadScript& script);

        // a round can be taken from the pouch with no reload started: a gun with a loading gate, not full
        [[nodiscard]] static bool takesRoundAnytime(const AmmoSnapshot& snap, const ReloadScript& script);

        // the step now is worked by the gun hand (a lever action's lever), or the offhand still holds the gun (also by its
        // pump, which it works): the offhand's grip is the gun's
        [[nodiscard]] bool usesGunHand() const
        {
            return _running && (_gunHandStep || _gunHeld);
        }

        // what the reload is doing, copied each frame for devbench (a test steers the hand by it)
        struct Status
        {
            bool running = false;
            std::size_t step = 0;
            std::size_t steps = 0;
            std::string kind;
            std::string driver;
            float progress = 0.0f;
            bool grabbed = false;
            bool ammoInHand = false;
            bool wantsPouch = false;
            bool closes = false;
            // the gun hand works it: pushed toward the offhand to open, pulled back to close, with the offhand on the gun
            bool gunHand = false;
            bool steadied = false;
            // rounds go in one at a time, and whether the gun can fire meanwhile
            bool eachRound = false;
            bool canFire = false;
            // the bolt worked after a shot, not a reload
            bool cycling = false;
            // a slide pulled back: the hand lets it go now
            bool letGo = false;
            // an empty pistol's slide shown locked back (showBoltLockedBack)
            bool boltLockedBack = false;
            // in world space: where the hand should go now (the part to take, the path's end, the port), and the palm
            std::array<float, 3> targetWorld{};
            std::array<float, 3> palmWorld{};
        };

        [[nodiscard]] const Status& status() const
        {
            return _status;
        }

        // the step the reload is at, for the log and devbench
        [[nodiscard]] std::string describe() const;

        // the gun shown as it is and every copy taken away: a weapon put away, a load, a gun with no script
        void clear();

        // the offhand's palm, in the weapon's space
        [[nodiscard]] static std::optional<RE::NiPoint3> offhandInWeapon(const RE::NiNode* weapon);

    private:
        bool startAt(const AmmoSnapshot& snap, const ReloadScript& script, std::size_t firstStep, bool cycling = false);
        // the script's first WeaponBolt move after its last insert: the charge after a magazine
        [[nodiscard]] static std::optional<std::size_t> chamberingStep(const ReloadScript& script);
        // throws the rounds out of the opened parts, all but the ones not fired yet
        void throwOutRounds(std::size_t live = 0);
        // rounds one at a time: the gun hand's lever, a flick or the hand on the barrels ends the loading early
        void updateMoveOn(const AmmoSnapshot& snap, const ReloadScript& script, const RE::NiNode* weapon, float turnSpeed);
        void nextStep(const AmmoSnapshot& snap, const ReloadScript& script, bool keepHold);
        // the step that follows one, as this reload goes: only the bolt's while it is cycled after a shot
        [[nodiscard]] std::size_t stepAfter(const ReloadScript& script, std::size_t step) const;
        // a bolt to be cycled that the offhand holds as the gun fires (a pump, the gun held by it): taken with no new squeeze
        void takeHeldPart(const ReloadScript& script);
        // the offhand holding the gun let go of it, or squeezed anew: from here on its grip is the reload's
        void updateGunHeld(const ReloadScript& script);
        // the palm that works the parts, in the weapon's space. While ROCK holds the gun with the offhand it draws the hand
        // fast to the gun, so then it goes by the controller
        [[nodiscard]] std::optional<RE::NiPoint3> workingPalm(const RE::NiNode* weapon) const;
        // the hand ROCK draws on the gun goes along with the pump it works
        void placeOnHeldPart(const ReloadScript::Step& step);
        void releaseHeldPart();
        // how far the lever has come, 0 to 1; none while the offhand isn't holding the gun still
        std::optional<float> followLever(const RE::NiNode* weapon, bool closing);
        [[nodiscard]] static const ReloadScript::Step* eachStep(const ReloadScript& script);

        struct Shown
        {
            RE::NiPointer<RE::NiAVObject> original;
            RE::NiPointer<RE::NiAVObject> copy;
            // the gun keeps it hidden, but for a while in its reload (a pistol's spare magazine): so it is again after it
            bool keptHidden = false;
        };

        void finishStep(const AmmoSnapshot& snap, const ReloadScript& script);
        void finish(const AmmoSnapshot& snap, const ReloadScript& script, std::string_view why);
        void poseParts(const ReloadScript& script, float t);
        void showHints(const ReloadScript& script, const RE::NiNode* weapon);
        // a spring closes the step's part, and nothing opened it: it's locked back, and pulling it back frees it
        [[nodiscard]] bool isLockedBack(const ReloadScript& script) const;
        [[nodiscard]] bool playsByItself(const ReloadScript& script) const;
        void updateMove(const ReloadScript& script, const ReloadScript::Step& step, const RE::NiNode* weapon);
        void updateLever(const ReloadScript::Step& step, const RE::NiNode* weapon);
        // the step changed: who works it, and so whether the offhand's grip is the reload's
        void updateGunHandStep(const ReloadScript& script);
        // whether the offhand holds the gun, ahead of the gun hand
        [[nodiscard]] static bool isSteadied(const RE::NiNode* weapon, bool already);
        void updateInsert(const ReloadScript::Step& step, const RE::NiNode* weapon, const ReloadScript& script);
        // the step's sounds it has reached (progress), each once; started: the part has begun to move
        void playSounds(const ReloadScript::Step& step, float progress, bool started);

        // the step's progress as a time of the animation
        [[nodiscard]] float animationTime(const ReloadScript& script) const;

        bool _running = false;
        std::uint32_t _formId = 0;
        std::size_t _step = 0;
        float _progress = 0.0f;
        std::size_t _soundsPlayed = 0; // of the step's sounds
        bool _grabbed = false;
        bool _gripWasDown = false;
        bool _ammoInHand = false;
        bool _ammoEngaged = false;
        // the palm as the ammo came to its port: from there a push takes it in
        RE::NiPoint3 _engagedAt;
        bool _startedWithRounds = false;
        bool _inserted = false;
        bool _ammoOut = false;
        bool _waitingOnInsert = false;
        // rounds one at a time (eachStep), and one still in the chamber of a closed gun
        bool _each = false;
        bool _canFire = false;
        // a bolt cycled after a shot: only the WeaponBolt moves, the gun's rounds kept
        bool _cycling = false;
        std::chrono::steady_clock::time_point _stepStart;
        std::chrono::steady_clock::time_point _lastFrame;
        std::chrono::steady_clock::duration _frameTime{};
        std::map<std::string, Shown> _shown;
        // the open hand closing a latch (a step's slap)
        HandSlap _slap{ 8.0f, 0.2f };
        LeverPush _lever;
        // the step, or the one after the rounds going in, is the gun hand's: the offhand's grip is the gun's
        bool _gunHandStep = false;
        bool _steadied = false;
        // the offhand held the gun as the reload or the cycle started, and hasn't let go since (it may work a pump meanwhile):
        // FRIK's or ROCK's two-handed hold goes on
        bool _gunHeld = false;
        // beside ROCK, while it lasts: the palm in the controller's space, and the wrist and the pump as it was taken
        std::optional<RE::NiPoint3> _palmInWand;
        std::optional<RE::NiTransform> _heldWrist;
        RE::NiPoint3 _heldPartAt;
        bool _onHeldPart = false;
        std::chrono::steady_clock::time_point _heldFrom;
        std::chrono::steady_clock::time_point _steadiedAt;
        bool _flicked = false;
        // the slide's copy is shown locked back (showBoltLockedBack)
        bool _boltLockedBack = false;
        std::string _lockedBolt; // the part shown locked back
        // the first step of a charge after a magazine (startChambering): worked by hand, never by a flick
        std::optional<std::size_t> _chamberStep;
        // the palm from the part when it was taken (or its next step began): the part goes by how far the hand moves
        std::optional<RE::NiPoint3> _grabOffset;
        // a slide locked back was pulled: let go, it springs forward
        bool _pulled = false;
        // the rounds a break action or a cylinder threw out when it opened: hidden in its copy until the new ones are in
        std::vector<RE::NiPointer<RE::NiAVObject>> _spent;
        // a crank: the hand's last arm from the pivot (flattened on the axis) and the angle wound so far
        std::optional<RE::NiPoint3> _crankArm;
        float _crankWound = 0.0f;
        RE::NiMatrix3 _lastRotation;
        bool _hasLastRotation = false;

        // how fast the gun turns this frame, degrees a second
        float gunTurnSpeed(const RE::NiNode* weapon);
        Status _status;

        void updateStatus(const ReloadScript& script, const RE::NiNode* weapon);

        // the ammo part: its copy in hand and the ones that fall
        MagazineVisuals _ammoVisuals;
        MagazineVisuals::GunMagazine _ammoPart;
    };
}
