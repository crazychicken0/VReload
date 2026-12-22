#pragma once

#include "ReloadPath.h"

namespace vreload
{
    /**
     * A gun's reload as the game's own animation plays it, cut into the steps the player works by hand: built from the
     * hold survey's recordings by tools/reload-anims/build_reloads.py and shipped as
     * Data\F4SE\Plugins\VReload\Reloads\<form id>_<name>.json, read at game load.
     */
    struct ReloadScript
    {
        enum class Kind : std::uint8_t
        {
            Move, // the hand grabs a part of the gun (a lever, a bolt, a cover) and moves it along its path
            Eject, // the ammo part (a cell, a canister) leaves the gun; plays by itself
            Insert, // the hand brings the ammo part from the pouch and pushes it in along the path's end
        };

        struct Sound
        {
            float at = 0.0f; // where in the step, 0 to 1
            std::string editorId;
        };

        struct Step
        {
            Kind kind = Kind::Move;
            std::string driver; // the part it moves
            float t0 = 0.0f; // its span in the animation, seconds
            float t1 = 0.0f;
            ReloadPath path{ {} }; // the driver's grab point through the step, in the weapon's space
            std::vector<Sound> sounds;
            bool closes = false; // brings its part back to rest: a flick of the gun does it too
            bool opens = false; // opens onto the loading (a break action's barrels, a cylinder): falls open by itself, its rounds thrown out
            bool slap = false; // closed by a slap of the open hand too, with no grip (a latch)
            bool cycles = false; // worked after each shot though its part isn't the WeaponBolt (a lever action's lever)
            bool gunHand = false; // worked by the hand on the gun, the other holding it still (a lever action's lever)
            bool each = false; // a load of rounds put in one at a time (bLoadEachRound), each counted as it goes in
            std::string round; // with each: the mesh on the gun that is one round, shown in the hand
            bool springs = false; // a spring closes it (a slide, a charging handle): let go, it goes home by itself
            // a crank (degrees > 0): the part turns this far about the axis through the pivot (weapon space), and the
            // hand winds it, followed by the angle it goes round
            float degrees = 0.0f;
            RE::NiPoint3 pivot;
            RE::NiPoint3 axis;
        };

        struct Key
        {
            float t = 0.0f;
            RE::NiTransform pose; // in the weapon's space
            bool hidden = false;
        };

        struct Part
        {
            RE::NiPoint3 point; // the point it's grabbed by, in its own space
            std::vector<Key> keys;

            // the part at a time of the animation: the key before it, moved toward the one after
            [[nodiscard]] Key at(float t) const;
        };

        std::string gun;
        std::uint32_t formId = 0;
        std::string plugin; // an add-on's: the plugin the gun is from, its form ID then the one in that plugin
        std::vector<std::uint32_t> alsoFor; // other guns of that plugin with the same reload
        std::string magazine; // the magazine VReload knows on this gun, empty for none
        float start = 0.0f; // the reload's span in the animation
        float stop = 0.0f;
        std::vector<Step> steps;
        std::map<std::string, Part> parts;

        // a gun charged by a hand crank (the laser musket's): the crank is live while the gun is drawn, each turn a
        // charge, in place of the reload (CrankCharge)
        struct Crank
        {
            std::string driver; // the handle's part
            RE::NiPoint3 pivot; // weapon space: the axis it turns about, through the pivot
            RE::NiPoint3 axis;
            RE::NiPoint3 handle; // its grip at rest
            float radius = 0.0f;
        };

        std::optional<Crank> crank;

        // a single-action revolver's hammer: its part, cocked by hand after each shot (HammerCock); empty for none
        std::string hammer;
        // a gun whose magazines are ejected and seated by the magazine reload: one no table knows is a mod's
        bool magazineReload = false;

        std::string hammerSound; // what the game plays as it cocks
        // when in the animation the hammer is cocked, and when it is where a shot drops it
        float hammerCocked = 0.0f;
        float hammerDown = 0.0f;
        // a fresh magazine in hand can knock the old one out of the gun, flicked forward against it (an AK)
        bool magFlick = false;

        // how the game's first-person reload animation holds the gun's parts with the left hand (tools/reload-anims/
        // hand_holds.py), in the weapon's space and the game's matrix convention
        struct CrankHold
        {
            RE::NiPoint3 wristFromGrip; // the wrist from the knob's grip point while it winds
            RE::NiMatrix3 wristRotation;
        };

        std::optional<CrankHold> crankHold;

        struct MagazineHold
        {
            // the straight line the magazine slides out and in along, from its seat
            RE::NiPoint3 slideRest;
            RE::NiPoint3 slideOut; // unit direction, away from the seat
            float slideLength = 0.0f;
            // the magazine part's pose in the wrist's space as the hand pushes it home; none on a learned script, whose
            // recording has the player's hands: held in the palm
            std::optional<RE::NiTransform> inWrist;
        };

        std::optional<MagazineHold> magazineHold;

        // the part an insert step brings, in the wrist's space as the animation's hand carries it
        std::optional<RE::NiTransform> ammoInWrist;
    };

    /**
     * The reload scripts by the gun's form ID, VReload's own and the add-ons' (docs/ADDONS.md). load() on the game thread at game load; find() after.
     */
    class ReloadScripts
    {
    public:
        static void load();

        // the scripts VReload makes by itself (ReloadLearner), one a gun, in the player's own folder. Any other script for
        // the gun wins over it; deleting the file has the gun learned again
        [[nodiscard]] static std::filesystem::path learnedFolder();

        // reads one of those, just made
        static void addLearned(const std::filesystem::path& path);

        // the gun's reload was recorded and no script could be made of it
        [[nodiscard]] static bool cantLearn(const std::uint32_t formId)
        {
            return _cantLearn.contains(formId);
        }

        [[nodiscard]] static const ReloadScript* find(std::uint32_t formId);

        [[nodiscard]] static std::size_t count()
        {
            return _scripts.size();
        }

    private:
        inline static std::map<std::uint32_t, ReloadScript> _scripts;
        inline static std::set<std::uint32_t> _cantLearn;
    };
}
