#pragma once

#include "AmmoProbe.h"
#include "TriggerPull.h"

namespace vreload
{
    /**
     * Realistic trigger pull (bTriggerPull): while a gun is drawn, the trigger is kept from the game until it's pulled all
     * the way, or half on a gun with a hair trigger (fHairTriggerPull). It can only hide the trigger, never press it early: the
     * game still fires no sooner than at its own point: 0.5 on the trigger's axis, measured headless (the button's bit alone
     * doesn't fire). What the controller read is logged at the first shot.
     * Game thread only.
     */
    class TriggerGate
    {
    public:
        struct Status
        {
            bool on = false; // bTriggerPull
            bool gating = false; // a gun is drawn and in control: the pull point counts
            bool blocked = false; // the trigger is kept from the game right now
            bool hairTrigger = false;
            float pullPoint = 0.0f;
            float pull = 0.0f;
            std::optional<float> gameSawPressAt; // the pull as the controller's trigger button last went down
        };

        // inControl: no menu has the buttons
        void onFrameUpdate(const AmmoSnapshot& snap, bool inControl);

        // the trigger back to the game, and the pull forgotten: a load, a loading screen
        void release();

        // whether the trigger was pulled this frame: at the gun's pull point while it counts, else as the button goes down
        [[nodiscard]] bool pulled() const
        {
            return _pulledThisFrame;
        }

        [[nodiscard]] const Status& status() const
        {
            return _status;
        }

    private:
        void watchGamePress(const AmmoSnapshot& snap);

        TriggerPull _pull;
        Status _status;
        bool _pulledThisFrame = false;

        // the controller's own trigger button, to learn where the game's press is
        bool _buttonDown = false;
        float _lastPull = 0.0f;
        float _pressedFrom = 0.0f; // the pull the frame before the button went down
        std::uint32_t _weaponFormId = 0;
        std::uint32_t _ammoCount = 0;
        bool _shotLogged = false; // once a run
    };
}
