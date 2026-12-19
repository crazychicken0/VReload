#pragma once

#include "AmmoProbe.h"
#include "ReloadScripts.h"

namespace vreload
{
    /**
     * A gun charged by a hand crank (the laser musket's, its script's crank): the crank is live whenever the gun is
     * drawn, with no reload to start. The offhand squeezes grip at the handle and winds it round; every turn charges one
     * shot from the cells carried, up to the gun's capacity.
     *
     * - Near the handle, the offhand's grip is hidden from the game and other mods, so FRIK doesn't take the hand for a
     *   two-handed hold.
     * - The handle follows the hand round its axis; winding is counted like a ratchet: once the hand has gone one way,
     *   only that way charges, so going back and forth winds it on too.
     *
     * Game thread only.
     */
    class CrankCharge
    {
    public:
        // every frame the gun is drawn with a crank script
        void onFrameUpdate(const AmmoSnapshot& snap, const ReloadScript& script);

        // the gun shown as it is and the grip given back: a weapon put away, a load, another gun
        void clear();

        struct Status
        {
            bool active = false;
            bool atHandle = false;
            bool grabbed = false;
            float angle = 0.0f; // where the handle is, degrees from rest
            float toCharge = 0.0f; // winding toward the next charge, 0 to 1
            int charges = 0; // charges wound since the gun was drawn
            std::array<float, 3> pivotWorld{};
            std::array<float, 3> axisWorld{};
            std::array<float, 3> handleWorld{};
            std::array<float, 3> palmWorld{};
        };

        [[nodiscard]] const Status& status() const
        {
            return _status;
        }

        // the offhand is at the handle, or has it
        [[nodiscard]] bool isWorking() const
        {
            return _suppressed;
        }

    private:
        void suppressGrip(bool suppress);
        void poseHandle(const ReloadScript& script, const ReloadScript::Crank& crank, RE::NiNode* weapon);
        void charge(const AmmoSnapshot& snap);

        std::uint32_t _formId = 0;
        bool _suppressed = false;
        bool _grabbed = false;
        bool _gripWasDown = false;
        std::optional<RE::NiPoint3> _lastArm;
        std::optional<RE::NiPoint3> _palmInWand; // where the palm was in the controller when the knob was taken
        float _angle = 0.0f; // the handle's turn from rest, degrees
        float _wound = 0.0f; // ratcheted winding toward the next charge, degrees
        float _undecided = 0.0f; // net winding before the direction is taken
        int _direction = 0; // +1 / -1 once taken, 0 before
        int _charges = 0;
        bool _fullWarned = false;
        RE::NiPointer<RE::NiAVObject> _original;
        RE::NiPointer<RE::NiAVObject> _copy;
        Status _status;
    };
}
