#include "GunFiles.h"

#include <algorithm>
#include <cctype>
#include <format>

namespace
{
    constexpr std::size_t LONGEST_NAME = 60;

    // what Windows takes in a folder's name, in any language's code page
    std::string safe(const std::string_view text)
    {
        std::string name;
        for (const char c : text.substr(0, LONGEST_NAME)) {
            const bool taken = c < ' ' || c > '~' || std::string_view("<>:\"/\\|?*").contains(c);
            name += taken ? '_' : c;
        }
        const auto last = name.find_last_not_of(" .");
        name.resize(last == std::string::npos ? 0 : last + 1);
        return name.empty() ? "Gun" : name;
    }

    std::string describeStep(const nlohmann::json& step, const bool magazineReload)
    {
        const auto kind = step.value("kind", "");
        const auto part = step.value("driver", "");
        const auto named = part.empty() ? std::string() : " [" + part + "]";
        if (kind == "eject") {
            return (magazineReload ? "The magazine release drops it out" : "It drops out by itself") + named;
        }
        if (kind == "insert") {
            return "Put in a new one from the pouch" + named;
        }
        if (kind == "load") {
            return (step.value("each", false) ? "Load the rounds one at a time" : "Load the rounds from the pouch") + named;
        }
        if (step.value("springs", false)) {
            return "Let go of it, and it springs back" + named;
        }
        return (step.value("closes", false) ? "Move it back by hand" : "Move it by hand") + named;
    }
}

namespace vreload
{
    std::string GunFiles::folderName(const std::string_view gun, const std::string_view plugin, const std::uint32_t formId)
    {
        // a light plugin's guns have three digits of their own, the rest is its place in the load order
        const bool light = formId >> 24 == 0xFE;
        const auto id = light ? std::format("{:03X}", formId & 0xFFF) : std::format("{:06X}", formId & 0xFFFFFF);
        return std::format("{} ({} {})", safe(gun), safe(plugin.substr(0, plugin.find_last_of('.'))), id);
    }

    std::string GunFiles::describe(const nlohmann::json& reload)
    {
        auto text = std::format("{}\r\nMod: {}, form ID {}\r\n\r\n", reload.value("gun", "This gun"), reload.value("plugin", "Fallout4.esm"), reload.value("formId", "?"));
        if (const auto problem = reload.value("problem", ""); !problem.empty()) {
            return text + "VReload could not make a reload for this gun:\r\n  " + problem + "\r\n\r\nIt keeps the plain magazine reload.\r\n";
        }
        text += "The reload VReload made, step by step ([the part of the gun it moves]):\r\n";
        int number = 0;
        for (const auto& step : reload.value("steps", nlohmann::json::array())) {
            text += std::format("  {}. {}\r\n", ++number, describeStep(step, reload.value("magazineReload", false)));
        }
        return text + "\r\nThis file is only for reading. The reload itself is reload.json.\r\n";
    }

    bool GunFiles::isCurrent(const nlohmann::json& reload, const int version)
    {
        return reload.value("fixed", false) || reload.value("builder", 0) == version;
    }

    std::string GunFiles::popup()
    {
        return "VReload: modded guns\n\n"
               "VReload learns how to reload modded guns by watching. The first time you press the magazine release on a new one, "
               "the game plays its normal reload once. After that, you reload it by hand.\n\n"
               "If a reload is wrong, look in:\n"
               "Documents\\My Games\\Fallout4VR\\VReload\n\n"
               "Each gun has its own folder there. To fix one, give its folder and README.txt to an AI agent and describe what's wrong. "
               "To make VReload learn a gun again, delete its folder and restart the game.";
    }

    std::string GunFiles::readme()
    {
        std::string text = R"(VReload: the reloads of your modded guns
=======================================

VReload learns a modded gun by recording the game's own reload once and making a hand reload of it.
Each gun has a folder here:

  recording.ndjson    the recorded animation: what moved, where and when, and the sounds. Don't change it.
  reload.json         the reload VReload made of it. This is the file to fix.
  steps.txt           the same reload in words, or the reason there is none.
  reload.before.json  the reload.json that was here before the gun was learned again, if there was one.

If a gun's reload is wrong
--------------------------
Give an AI agent this README and the gun's folder, and tell it what the gun does and what it should do.
Or delete the gun's folder and restart the game: VReload learns the gun again at its next magazine release.


For the AI agent
================
Fix reload.json in the gun's folder. Work from recording.ndjson and the player's words. Keep a copy first.

1. Set "fixed": true at the top level of reload.json when you change it. Without it, a new version of VReload may
   replace your fix by learning the gun again.
2. If it has a "problem" key, VReload found no reload. Write "steps" and "parts", then remove "problem".
3. The game reads the file when it starts, so the player has to restart it. Then check
   Documents\My Games\Fallout4VR\F4SE\VReload.log: "Reload scripts: learned '...'" means it was read, "skipped" or
   "can't read" says what is wrong with it.

recording.ndjson: the first line has the gun and its parts ("tree"). Then one line per frame: "ms" the time, "ammo" the
rounds, "n" the parts that changed, as [x, y, z, 9 numbers of rotation, hidden], and "ev" the animation's events and
sounds ("SoundPlay|...").

reload.json: "steps" are done in order. Positions are in the gun's space: x right, y forward, z up.
  "kind"          "eject" drops out by itself, "insert" comes from the pouch, "load" is loose rounds, "move" is a part
                  the hand takes and moves.
  "driver"        the part it moves. It has to be in "parts".
  "t0", "t1"      its start and end in the animation, in seconds. "path" is where the part goes meanwhile.
  "closes": true  a move that puts the part back. With "springs": true it goes back by itself when let go.
  "cycles": true  this move works the gun's bolt, for a bolt that isn't named WeaponBolt.
"parts" has each part's "point", where the hand takes it, and its "keys": [time, x, y, z, 9 of rotation, hidden].
"magazineReload": true is for a gun with a magazine: the magazine release drops it at once, whatever the steps' order.
Leave it out when something has to be moved first, such as a bolt locked back.

Often wrong:
  - the magazine doesn't drop: its step is a "move" and should be an "eject"
  - a charging handle or slide stays back: its closing move needs "springs": true
  - something invisible has to be grabbed: a step moves a part that is hidden then. Remove the step.
  - a second magazine, or another part, floats by the gun: remove that part from "parts", if no step moves it.

The whole format, and tools that show what moves when in a recording:
https://github.com/crazychicken0/VReload/blob/main/docs/ADDONS.md
)";
        // the player's Notepad, as Windows ends its lines
        std::string windows;
        for (const char c : text) {
            if (c != '\r') {
                windows += c == '\n' ? "\r\n" : std::string(1, c);
            }
        }
        return windows;
    }
}
