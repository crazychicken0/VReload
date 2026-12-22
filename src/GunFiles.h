#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include <string_view>

namespace vreload
{
    /**
     * What the player finds in Documents\My Games\Fallout4VR\VReload: a folder per gun VReload learned, or tried to, and
     * one README.txt for whoever puts a reload right (often an AI agent). Plain std and JSON, so it is tested without the game.
     */
    class GunFiles
    {
    public:
        static constexpr std::string_view README = "README.txt";
        static constexpr std::string_view RECORDING = "recording.ndjson";
        static constexpr std::string_view RELOAD = "reload.json";
        static constexpr std::string_view RELOAD_BEFORE = "reload.before.json";
        static constexpr std::string_view STEPS = "steps.txt";

        // the gun's folder, the same in any load order: "Steyr AUG (CombinedArmsNV 000FBF)"
        [[nodiscard]] static std::string folderName(std::string_view gun, std::string_view plugin, std::uint32_t formId);

        // steps.txt: the reload in words, or why there is none
        [[nodiscard]] static std::string describe(const nlohmann::json& reload);

        [[nodiscard]] static std::string readme();

        // the popup shown once to a player with modded guns
        [[nodiscard]] static std::string popup();

        // whether a learned reload is used by this version: made by its rules, or put right by hand ("fixed")
        [[nodiscard]] static bool isCurrent(const nlohmann::json& reload, int version);
    };
}
