#include "GameSound.h"

#include <unordered_set>

namespace vreload
{
    namespace
    {
        // Fallout 4 VR 1.2.72, read off the running game (.local/scripts/disasm_live.py): Papyrus's Sound.Play
        // (mem_Sound_Play, 1414d25d0) builds a handle with BSAudioManager::GetSoundHandle(handle, descriptor, distance,
        // 0x10, nullptr), sets the reference's 3D to follow and plays it. These are the same calls by name; each ID is in
        // the VR address library's CSV, at the address fo4_database.csv names it (GetSoundHandleByName 141b4ceb0,
        // SetObjectToFollow 141b4b0a0, Play 141b4a9c0). TODO: move to FO4-CommonLib's BSSoundHandle.
        constexpr std::uint32_t USAGE_FLAGS = 0x10; // as Sound.Play

        using SetObjectToFollow_t = void (*)(RE::BSSoundHandle*, RE::NiAVObject*);
        using Play_t = bool (*)(RE::BSSoundHandle*);
    }

    bool GameSound::play(const std::string_view editorId, RE::NiAVObject* follow)
    {
        static std::unordered_set<std::string> missing;
        const std::string name(editorId);
        if (name.empty() || missing.contains(name)) {
            return false;
        }
        auto* audio = RE::BSAudioManager::GetSingleton();
        if (!audio) {
            return false;
        }
        RE::BSSoundHandle handle;
        handle.soundID = static_cast<std::uint32_t>(-1);
        handle.assumeSuccess = false;
        handle.state = 0;
        audio->GetSoundHandleByName(handle, name.c_str(), 0.0f, USAGE_FLAGS, nullptr); // VR: tested (VReload)
        if (handle.soundID == static_cast<std::uint32_t>(-1)) {
            missing.insert(name);
            logger::warn("Sound '{}' not found in the game's sounds", name);
            return false;
        }
        if (follow) {
            static REL::Relocation<SetObjectToFollow_t> setObjectToFollow{ REL::ID(1179144) };
            setObjectToFollow(&handle, follow);
        }
        static REL::Relocation<Play_t> playHandle{ REL::ID(384073) };
        const bool played = playHandle(&handle);
        logger::debug("Sound '{}' {}", name, played ? "played" : "failed to play");
        return played;
    }
}
