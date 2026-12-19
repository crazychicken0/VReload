#pragma once

namespace vreload
{
    /**
     * What the hand does next, drawn over the gun like a hologram (bShowHints): the part to take glows, its own mesh in
     * a pulsing color (sHintColor), and once it's held an arrow shows which way it goes.
     *
     * Immediate mode, on the game thread: each show call adds to this frame, and publish(), once at the end of every
     * frame, hands it to the renderer and starts the next one.
     */
    class ReloadHints
    {
    public:
        // the part to take, glowing, and its grip marked (all there is for a part whose mesh can't be read)
        static void showPart(RE::NiAVObject* part, const RE::NiPoint3& grip);

        // an arrow along the way to go, from the first point to the last (world space); a short way gets a longer arrow
        static void showArrow(std::vector<RE::NiPoint3> way);

        // a place to bring something to
        static void showSpot(const RE::NiPoint3& center);

        static void showLabel(std::string_view text, const RE::NiPoint3& at);

        static void publish();
    };
}
