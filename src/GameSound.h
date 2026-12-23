#pragma once

namespace vreload
{
    /**
     * Plays one of the game's sounds (a sound descriptor, SNDR) by its editor ID or its form, attached to a node it
     * follows, as Papyrus's Sound.Play does. Game thread.
     */
    class GameSound
    {
    public:
        // false when the game has no sound of that name (logged once a name)
        static bool play(std::string_view editorId, RE::NiAVObject* follow);
        static bool play(const RE::BGSSoundDescriptorForm& sound, RE::NiAVObject* follow);
    };
}
