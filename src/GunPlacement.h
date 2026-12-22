#pragma once

#include "GripAlign.h"

namespace vreload
{
    /**
     * Puts a modded gun held by its stock into the hand by its grip (bAlignGuns): FRIK places each gun by an offset made by
     * hand, and one it has none for hangs where its model says, often 10-20 cm off. The gun is moved, on top of FRIK's
     * placement each frame, until the back of its grip lies in the palm, by its mesh; with no grip of its own (a hunting
     * rifle's stock), until its trigger is where the finger is, by the trigger's mesh or, with none, its node (GripAlign). A gun FRIK has an offset for, its own or one the player saved in its weapon adjustment, is left alone.
     *
     * Needs FRIK's API v2.5, after HandPlacement has connected it. Game thread only.
     */
    class GunPlacement
    {
    public:
        // at game load, after HandPlacement::initialize
        static void initialize();

        // the drawn gun as measured (devbench's state), in the weapon's space
        struct Status
        {
            std::string gun;
            bool measured = false;
            bool hasOffset = false; // FRIK has one, so the gun is left alone
            std::optional<GripAlign::Point> hand;
            std::optional<GripAlign::Point> triggerNode;
            std::optional<GripAlign::Point> triggerMesh;
            std::string triggerShape;
            std::optional<GripAlign::Point> shift;
            bool byGrip = false; // moved by the back of its grip, not by its trigger alone
        };

        [[nodiscard]] static const Status& status()
        {
            return _status;
        }

    private:
        static void onAfterWeaponPosition();
        static void measure(RE::NiNode* weapon, const GripAlign::Point& hand, const std::optional<GripAlign::Point>& trigger);
        static void move(RE::NiNode* weapon, const GripAlign::Point& shift);

        inline static Status _status;
        inline static const void* _gun = nullptr;
        // when the gun has settled in the hand, to be measured
        inline static GripSettle _settle;
        // the weapon node's place as this left it: still there the next frame, no one placed the gun anew
        inline static std::optional<RE::NiTransform> _left;
        // what each gun was moved by this session, for it to be right as it is drawn, before it is measured again
        inline static std::unordered_map<std::string, GripAlign::Point> _known;
    };
}
