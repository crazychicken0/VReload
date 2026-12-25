#pragma once

#include "HandSlap.h"
#include "ReloadScripts.h"

namespace vreload
{
    /**
     * A single-action revolver's hammer (its script's `hammer`), cocked by hand (bCockRevolvers): after each shot the gun
     * doesn't fire until the gun hand's thumbstick is pulled back (kCockHammerBinding), as a thumb pulls the hammer, or the
     * open offhand swipes it back, with no grip: with the trigger held, that fans it.
     *
     * The game cocks it by itself with the bolt's animation ('boltChargeStart'), which ReloadAnimBlock drops after the
     * shot. It can't be played later, when the hand cocks the gun (the pipe revolver then never fires again), so the
     * hammer is shown by a copy, posed from the reload's recording, and its sound is played.
     */
    class HammerCock
    {
    public:
        // for devbench's state: the spur and the palm in world space, while the hammer is down
        struct Status
        {
            bool down = false;
            bool inputHidden = false; // the cocking input is kept from the game
            std::array<float, 3> spurWorld{};
            std::array<float, 3> cockedWorld{};
            std::array<float, 3> palmWorld{};
        };

        [[nodiscard]] Status status() const
        {
            auto status = _status;
            status.inputHidden = _suppressed;
            return status;
        }

        // the shot let the hammer down
        void onShot();

        // a frame with the gun in hand and no reload running; triggerPulled: this frame, where the gun would fire
        void onFrameUpdate(const ReloadScript& script, bool triggerPulled);

        // a frame of a reload whose step is the hammer: whether the gun hand pulls it now, by the same input as after a shot
        [[nodiscard]] bool isPulledInReload();

        // the stick given back to the game, the hammer left as it is (a menu, the gun put away)
        void pause();

        // as a gun just drawn: cocked
        void clear();

        // the hammer is down, or the trigger is still held from before it was cocked: the game isn't to see the trigger
        [[nodiscard]] bool holdsTrigger() const
        {
            return _down || _waitForTrigger;
        }

        [[nodiscard]] bool isDown() const
        {
            return _down;
        }

        // the offhand is close to a hammer that is down
        [[nodiscard]] bool isHandNear() const
        {
            return _handNear;
        }

    private:
        // where the hammer's spur is in the weapon's space, down and cocked
        struct Spur
        {
            RE::NiPoint3 down;
            RE::NiPoint3 cocked;
        };

        static std::optional<Spur> findSpur(const ReloadScript& script);
        bool isFanned(const Spur& spur);
        void cock(const ReloadScript& script, std::string_view how);
        // the hammer drawn where it is: down, or on its way back for a moment once cocked
        void showHammer(const ReloadScript& script);
        void hideCopy();
        void suppressInput(bool suppress);
        // the cocking input this frame, hidden from the game while it's wanted; true as it's pulled
        bool readInput(bool wanted);
        void showHint(const ReloadScript& script, const Spur& spur);

        bool _down = false;
        // the stick was let go since the shot: one already held back then isn't a pull
        bool _ready = false;
        bool _waitForTrigger = false;
        bool _suppressed = false;
        // the open hand passing the spur, back along its way
        HandSlap _swipe{ 7.0f, 0.5f };
        std::chrono::steady_clock::time_point _lastFrame;
        bool _handNear = false;
        Status _status;
        // the gun's own hammer, hidden while its copy is shown
        RE::NiPointer<RE::NiAVObject> _original;
        RE::NiPointer<RE::NiAVObject> _copy;
        std::chrono::steady_clock::time_point _cockedAt;
    };
}
