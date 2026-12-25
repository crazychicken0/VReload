#pragma once

#include "AmmoProbe.h"
#include "CrankCharge.h"
#include "HammerCock.h"
#include "HandSlap.h"
#include "MagazineSlide.h"
#include "MagazineVisuals.h"
#include "ReloadScripts.h"
#include "ScriptedReload.h"
#include "TriggerGate.h"
#include "vr/game/WandActivationSphere.h"

namespace vreload
{
    class ReloadSpike;

    /**
     * Phase 2: the invisible-magazine manual reload, on the equipped weapon.
     *
     * 1. Eject: the game's own reload input. Its refill is vetoed and the magazine is emptied instead, so whatever
     *    button the game reloads with ejects (as does its auto-reload on an empty gun).
     * 2. Grab: the offhand squeezes grip in the ammo pouch zone, a sphere on the body; with no spare ammo it buzzes.
     * 3. Insert: the offhand, holding the magazine, reaches the mag well, a zone on the weapon: the magazine fills
     *    from the ammo carried. Releasing grip anywhere else drops the magazine back.
     *
     * Rounds in an ejected magazine go back to the ammo carried (the loaded rounds are a part of that count).
     * Game thread only.
     */
    class ManualReload
    {
    public:
        enum class State : std::uint8_t
        {
            Seated, // a magazine is in the gun
            Ejected, // no magazine: the gun is empty
            MagInHand, // the offhand holds a magazine
        };

        // enabled: the manual reload runs the gun (bManualReload, and no hold survey); off, the game's own reload plays
        // and how it holds the magazine is recorded
        void onFrameUpdate(const AmmoSnapshot& snap, const ReloadSpike& spike, bool enabled);

        // the drawn gun's magazine, by its shape's name; empty if VReload doesn't know it
        [[nodiscard]] const std::string& gunMagazineKey() const
        {
            return _gunMagazineKey;
        }

        void reset();

        // the trigger held back until its pull point, given back: a loading screen, where nothing is updated
        void releaseTrigger()
        {
            _trigger.release();
        }

        // the trigger's pull and whether it has a hair trigger (devbench's state)
        [[nodiscard]] const TriggerGate::Status& triggerStatus() const
        {
            return _trigger.status();
        }

        // the magazine release was pressed on a gun whose reload is to be learned (ReloadLearner): true once
        [[nodiscard]] bool takeLearnRequest()
        {
            return std::exchange(_learnAsked, false);
        }

        // the game reloaded the gun itself: taken up as a gun just drawn, with the rounds it has
        void takeUpGun()
        {
            _weaponFormId = 0;
        }

        // before a load, while the old world is still there: takes the magazines VReload made out of it
        void onSessionUnloading();

        // a fresh magazine in hand, the old one still in the gun (devbench's state)
        [[nodiscard]] bool isOldMagIn() const
        {
            return _oldMagIn;
        }

        [[nodiscard]] State state() const
        {
            return _state;
        }

        // whether A is for what the gun hand points at (a container's loot, a door, a thing to pick up), and not the gun
        [[nodiscard]] static bool isActivateTargeted();

        [[nodiscard]] static const char* stateName(State state);

    private:
        void updateGun(const AmmoSnapshot& snap, const ReloadSpike& spike, bool enabled);
        // the gun's magazine out of it, its rounds back to the ammo carried; flicked: knocked forward by the one in hand
        void eject(const AmmoSnapshot& snap, std::string_view why, bool flicked = false);
        bool grabFromPouch(const AmmoSnapshot& snap);

        // whether a fresh magazine can be taken with the old one still in, to knock it out (its script's magFlick)
        [[nodiscard]] bool canFlick(const AmmoSnapshot& snap) const;

        // the magazine in hand, with the old one still in the gun: true on the frame it hits the old one, going forward
        bool updateFlick();
        void seat(const AmmoSnapshot& snap);
        void setState(State state);
        // takes the reload button (the magazine release) and, on an empty gun, the trigger from the game, or gives them back
        void updateSuppression(bool reloadButton, bool trigger);

        // the drawn gun's reload script, when it's reloaded step by step (bScriptedReloads); null for the magazine reload
        [[nodiscard]] const ReloadScript* scriptFor(const AmmoSnapshot& snap) const;

        // a frame of the step-by-step reload: the release starts it, the pouch gives its ammo
        void updateScripted(const AmmoSnapshot& snap, const ReloadScript& script);

        // the pouch zone this frame, live when asked for and the hand is free, grab() on a take; the anchor it's measured from
        RE::NiNode* updatePouchSphere(bool isLive, const std::function<bool()>& grab);

        // whether the offhand is at a pouch something can be taken from
        [[nodiscard]] bool isOffhandAtPouch() const;

        // whether a game menu (the Pip-Boy too) has the buttons
        [[nodiscard]] static bool isMenuOpen();

        // the trigger pulled on an empty gun, which the game doesn't see: its click
        void updateDryFire(const AmmoSnapshot& snap, std::string_view state) const;
        // the game's trigger until its pull point (bTriggerPull), with the manual reload on or off
        TriggerGate _trigger;

        // the node the pouch zone is measured from, moved to the player body's off-side hip; null without a skeleton
        RE::NiNode* updatePouchAnchor();

        // the node the mag well zone is measured from: at the magazine's mount on the weapon's mesh, turned with the
        // weapon; null with no weapon drawn
        RE::NiNode* updateMagWellAnchor(const AmmoSnapshot& snap);

        // the world point of the open end of the first vanilla magazine shape at or under the object (MagazineTable.h)
        static std::optional<RE::NiPoint3> findMagazineEnd(const RE::NiAVObject* object, const RE::NiAVObject*& shape);

        // the same for a magazine no table knows (a modded gun's), measured from its mesh; the node is then the one that holds it
        std::optional<RE::NiPoint3> measureMagazineEnd(RE::NiNode* weapon, RE::NiAVObject*& node, const RE::NiAVObject*& shape);

        // the weapon's key for a mag well set by hand: its form ID and grip mesh
        [[nodiscard]] static std::string weaponKey(const AmmoSnapshot& snap, RE::NiNode* weapon);

        // sets the drawn weapon's mag well where the offhand holding the magazine is, saves it, and seats the magazine
        void setMagWellHere(const AmmoSnapshot& snap);

        // whether the offhand wand is inside the mag well this frame, measured from its anchor
        [[nodiscard]] static bool isOffhandAtMagWell(const RE::NiNode* parent);

        // the drawn gun's magazine hold from its reload script (the line the magazine slides along, how the hand holds
        // it), for a magazine VReload shows; null without one, or for a left-handed player
        [[nodiscard]] const ReloadScript::MagazineHold* magazineHoldFor(const AmmoSnapshot& snap) const;

        // a frame of the magazine in hand near its slide: locks onto it, moves along it as the controller pushes, and puts
        // the hand on it; Seated when slid home
        MagazineSlide::Result updateSlide(const ReloadScript::MagazineHold& hold);
        void endSlide();

        // the slide ended, the hand back to the controller, FRIK's two-handed hold allowed again
        void releaseMagazineHand();

        bool _learnAsked = false;
        State _state = State::Seated;
        State _stateBeforeGrab = State::Seated;
        // with a magazine in hand: the old one is still in the gun, to be knocked out by it or by the release
        bool _oldMagIn = false;
        HandSlap _flick{ 8.0f, 0.4f };
        std::chrono::steady_clock::time_point _flickFrame;
        std::uint32_t _weaponFormId = 0;
        std::chrono::steady_clock::time_point _seatedAt;

        bool _reloadButtonSuppressed = false;
        input::Hand _suppressedReleaseHand = input::Hand::Primary;
        vr::EVRButtonId _suppressedReleaseButton = vr::k_EButton_Grip;
        bool _triggerSuppressed = false;

        // whether the magazine release is pressed this frame: its binding, or beside ROCK the game's reload asked for by A
        bool readMagazineRelease();
        bool _releasePressed = false;
        std::chrono::steady_clock::time_point _rockReloadPressedAt;
        // the offhand carries a magazine or works a part of the gun, or still squeezes the grip it did that with
        bool _offhandWorking = false;
        void updateOffhandWorking(bool managed);

        // the gun's magazine as it was last shown (hidden, the engine may not move it with the gun): where it sits in
        // the weapon and where its open end is, for the weapon it was measured on
        MagazineVisuals _visuals;
        ScriptedReload _scripted;
        // a gun charged by its hand crank: live whenever it is drawn
        CrankCharge _crank;
        // the magazine came out of a gun fired dry: nothing in the chamber, so the next one seated needs the charging
        // handle worked (its script's bolt steps, _scripted) before the gun fires
        bool _chamberEmpty = false;
        // a bolt action fired (the game's 'boltChargeStart'): when, and the rounds then, until the shot's round is gone
        // from the count and the bolt cycle starts
        std::optional<std::chrono::steady_clock::time_point> _boltChargedAt;
        std::uint32_t _boltChargedRounds = 0;
        void updateBoltCycle(const AmmoSnapshot& snap, bool boltCharged);
        // a single-action revolver's hammer, cocked by hand after each shot
        HammerCock _hammer;
        std::uint32_t _hammerRounds = 0; // the rounds last frame: the last shot drops the hammer too
        // the drawn gun's script when its hammer is cocked by hand (bCockRevolvers); else null
        [[nodiscard]] static const ReloadScript* hammerScript(const ReloadScript* script);
        std::optional<RE::NiPoint3> _pouchWorld;
        std::optional<RE::NiPoint3> _magWellWorld;
        // the magazine in hand's slide into the gun, while it is carried to a gun that has one
        std::optional<MagazineSlide> _slide;
        bool _twoHandedBlocked = false;
        // the offhand controller in the space of the wrist FRIK draws, while it draws the hand at the controller
        std::optional<RE::NiPoint3> _wandInWrist;
        std::uint32_t _slideLoggedFormId = 0;
        // the reload animation's hold of the drawn gun's magazine, if it fits it (MagazineVisuals::animationHold)
        std::optional<RE::NiTransform> _animationHold;
        std::uint32_t _lastHoldCheckedFormId = 0;

    public:
        // the pouch zone's middle in world space this frame, while the manual reload runs a gun
        // the mag well's center in world space this frame, while the gun has one (devbench's state)
        [[nodiscard]] std::optional<RE::NiPoint3> magWellWorld() const
        {
            return _magWellWorld;
        }

        [[nodiscard]] std::optional<RE::NiPoint3> pouchWorld() const
        {
            return _pouchWorld;
        }

        // a revolver's hammer is down, to be cocked (devbench's state)
        [[nodiscard]] HammerCock::Status hammerStatus() const
        {
            return _hammer.status();
        }

        [[nodiscard]] const ScriptedReload::Status& scriptedStatus() const
        {
            return _scripted.status();
        }

        [[nodiscard]] const CrankCharge::Status& crankStatus() const
        {
            return _crank.status();
        }

        // the magazine's slide into the gun this frame, for devbench: a test moves the offhand by openWorld - heldWorld
        struct SlideStatus
        {
            bool hasSlide = false; // the drawn gun's magazine slides in (its script's magazine hold)
            bool heldAsAnimation = false; // the magazine in hand is held as the reload animation holds it
            bool on = false;
            float along = 0.0f;
            float length = 0.0f;
            std::array<float, 3> seatWorld{}; // the magazine's origin seated
            std::array<float, 3> openWorld{}; // and at the slide's open end
            std::optional<std::array<float, 3>> heldWorld; // where the controller holds the magazine in hand
        };

        [[nodiscard]] std::optional<MagazineVisuals::HeldStatus> heldMagazine() const
        {
            return _visuals.heldStatus();
        }

        [[nodiscard]] const SlideStatus& slideStatus() const
        {
            return _slideStatus;
        }

    private:
        SlideStatus _slideStatus;

        void updateSlideStatus(const ReloadScript::MagazineHold* hold);

        MagazineVisuals::GunMagazine _gunMagazine;
        RE::NiPointer<RE::NiAVObject> _measuredMagazine;
        MagazineVisuals::GunMagazine _measured;
        RE::NiPoint3 _magEndInWeapon;
        std::uint32_t _measuredFormId = 0;
        std::string _gunMagazineKey;
        bool _pouchLive = false; // a magazine or round can be taken from the pouch this frame

        // the last magazine measured from its mesh: the node that holds it, its largest shape (none if it has no magazine)
        // and the open end in that shape's space
        RE::NiPointer<RE::NiAVObject> _guessNode;
        RE::NiPointer<RE::NiAVObject> _guessShape;
        RE::NiPoint3 _guessEnd;
        bool _guessIsWhole = false; // everything under the node is the magazine
        bool _guessSettled = false; // measured again once the gun was drawn for a while
        std::chrono::steady_clock::time_point _guessAt{};

        RE::NiPointer<RE::NiNode> _pouchAnchor;
        RE::NiPointer<RE::NiNode> _magWellAnchor;
        std::uint32_t _magWellLoggedFormId = 0;
        std::string _weaponKey;
        game::WandActivationSphere _pouchSphere{ "VReload_Pouch" };
        game::WandActivationSphere _magWellSphere{ "VReload_MagWell" };
    };
}
