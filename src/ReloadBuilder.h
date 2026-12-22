#pragma once

#include <istream>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>

namespace vreload
{
    /**
     * Makes a gun's reload script from one recording of the game's own reload (ReloadRecorder), with no one's help: what
     * tools/reload-anims/build_reloads.py and tune_reloads.py do for the shipped guns, for a gun VReload has never seen.
     *
     * A gun whose ammo part leaves it (a magazine, a cell, a canister) is read by its parts' roles: that part's eject and
     * insert, the latch that opens before and closes after, the bolt worked once it is seated. Any other (a revolver, a
     * break action, a bolt action fed by hand) is cut where its parts start, stop and turn back.
     *
     * Plain std and JSON, so it is tested without the game. The script is the JSON ReloadScripts reads.
     */
    class ReloadBuilder
    {
    public:
        struct Result
        {
            std::optional<nlohmann::json> script;
            std::string problem; // why there is no script
        };

        // raised when its scripts get better: ones learned before are made anew from their recordings
        static constexpr int VERSION = 4;

        // the gun a recording is of, from its header, as a script names it
        [[nodiscard]] static nlohmann::json identify(const nlohmann::json& header);

        // a recording's NDJSON: its header, a line per frame, its end
        [[nodiscard]] static Result build(std::istream& recording);
    };
}
