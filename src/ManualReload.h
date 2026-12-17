#pragma once

#include "AmmoProbe.h"
#include "CrankCharge.h"
#include "MagazineVisuals.h"
#include "ScriptedReload.h"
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

        // before a load, while the old world is still there: takes the magazines VReload made out of it
        void onSessionUnloading();

        [[nodiscard]] State state() const
        {
            return _state;
        }

        [[nodiscard]] static const char* stateName(State state);

    private:
        void eject(const AmmoSnapshot& snap, std::string_view why);
        bool grabFromPouch(const AmmoSnapshot& snap);
        void seat(const AmmoSnapshot& snap);
        void setState(State state);
        // takes the reload button (the magazine release) and, on an empty gun, the trigger from the game, or gives them back
        void updateSuppression(bool reloadButton, bool trigger);

        // the drawn gun's reload script, when it's reloaded step by step (bScriptedReloads); null for the magazine reload
        [[nodiscard]] const ReloadScript* scriptFor(const AmmoSnapshot& snap) const;

        // a frame of the step-by-step reload: the release starts it, the pouch gives its ammo
        void updateScripted(const AmmoSnapshot& snap, const ReloadScript& script);

        // the pouch zone this frame, live when canGrab, grab() on a take; the anchor it's measured from
        RE::NiNode* updatePouchSphere(bool canGrab, const std::function<bool()>& grab);

        // whether a game menu (the Pip-Boy too) has the buttons
        [[nodiscard]] static bool isMenuOpen();

        // the node the pouch zone is measured from, moved to the player body's off-side hip; null without a skeleton
        RE::NiNode* updatePouchAnchor();

        // the node the mag well zone is measured from: at the magazine's mount on the weapon's mesh, turned with the
        // weapon; null with no weapon drawn
        RE::NiNode* updateMagWellAnchor(const AmmoSnapshot& snap);

        // the world point of the open end of the first vanilla magazine shape at or under the object (MagazineTable.h)
        static std::optional<RE::NiPoint3> findMagazineEnd(const RE::NiAVObject* object, const RE::NiAVObject*& shape);

        // the weapon's key for a mag well set by hand: its form ID and grip mesh
        [[nodiscard]] static std::string weaponKey(const AmmoSnapshot& snap, RE::NiNode* weapon);

        // sets the drawn weapon's mag well where the offhand holding the magazine is, saves it, and seats the magazine
        void setMagWellHere(const AmmoSnapshot& snap);

        // whether the offhand wand is inside the mag well this frame, measured from its anchor
        [[nodiscard]] static bool isOffhandAtMagWell(const RE::NiNode* parent);

        State _state = State::Seated;
        State _stateBeforeGrab = State::Seated;
        std::uint32_t _weaponFormId = 0;
        std::chrono::steady_clock::time_point _seatedAt;

        bool _reloadButtonSuppressed = false;
        input::Hand _suppressedReleaseHand = input::Hand::Primary;
        vr::EVRButtonId _suppressedReleaseButton = vr::k_EButton_Grip;
        bool _triggerSuppressed = false;

        // the gun's magazine as it was last shown (hidden, the engine may not move it with the gun): where it sits in
        // the weapon and where its open end is, for the weapon it was measured on
        MagazineVisuals _visuals;
        ScriptedReload _scripted;
        // a gun charged by its hand crank: live whenever it is drawn
        CrankCharge _crank;
        // the magazine came out of a gun fired dry: nothing in the chamber, so the next one seated needs the charging
        // handle worked (its script's bolt steps, _scripted) before the gun fires
        bool _chamberEmpty = false;
        std::optional<RE::NiPoint3> _pouchWorld;
        std::optional<RE::NiPoint3> _magWellWorld;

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

        [[nodiscard]] const ScriptedReload::Status& scriptedStatus() const
        {
            return _scripted.status();
        }

        [[nodiscard]] const CrankCharge::Status& crankStatus() const
        {
            return _crank.status();
        }

    private:
        MagazineVisuals::GunMagazine _gunMagazine;
        RE::NiPointer<RE::NiAVObject> _measuredMagazine;
        MagazineVisuals::GunMagazine _measured;
        RE::NiPoint3 _magEndInWeapon;
        std::uint32_t _measuredFormId = 0;
        std::string _gunMagazineKey;

        RE::NiPointer<RE::NiNode> _pouchAnchor;
        RE::NiPointer<RE::NiNode> _magWellAnchor;
        std::uint32_t _magWellLoggedFormId = 0;
        std::string _weaponKey;
        game::WandActivationSphere _pouchSphere{ "VReload_Pouch" };
        game::WandActivationSphere _magWellSphere{ "VReload_MagWell" };
    };
}
