#include "ReloadRecorder.h"

#include "core/common/MatrixUtils.h"
#include "core/config/ConfigBase.h"
#include "core/game/GameUtils.h"
#include "core/game/PlayerNodes.h"

namespace
{
    // ProcessEvent's slot in BSTEventSink's vtable, after the destructor
    constexpr std::size_t PROCESS_EVENT_SLOT = 1;
    // a node is written again when it moved this far (game units) or turned this much (rotation matrix entries)
    constexpr float MOVED = 0.01f;
    constexpr float TURNED = 0.0005f;
    // a gun has fewer nodes than this; the walk stops there on anything stranger
    constexpr std::size_t MAX_NODES = 2000;

    std::string escape(const std::string_view text)
    {
        std::string out;
        out.reserve(text.size());
        for (const char c : text) {
            switch (c) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    out += std::format("\\u{:04x}", static_cast<int>(c));
                } else {
                    out += c;
                }
            }
        }
        return out;
    }

    std::array<float, 12> flatten(const RE::NiTransform& t)
    {
        // translation, then the rotation row by row
        return { t.translate.x,
            t.translate.y,
            t.translate.z,
            t.rotate.entry[0][0],
            t.rotate.entry[0][1],
            t.rotate.entry[0][2],
            t.rotate.entry[1][0],
            t.rotate.entry[1][1],
            t.rotate.entry[1][2],
            t.rotate.entry[2][0],
            t.rotate.entry[2][1],
            t.rotate.entry[2][2] };
    }

    bool changed(const std::array<float, 12>& a, const std::array<float, 12>& b)
    {
        for (std::size_t i = 0; i < 3; ++i) {
            if (std::abs(a[i] - b[i]) > MOVED) {
                return true;
            }
        }
        for (std::size_t i = 3; i < 12; ++i) {
            if (std::abs(a[i] - b[i]) > TURNED) {
                return true;
            }
        }
        return false;
    }

    std::string numbers(const std::array<float, 12>& values)
    {
        std::string out = "[";
        for (std::size_t i = 0; i < values.size(); ++i) {
            out += std::format("{}{:.3f}", i ? "," : "", i < 3 ? values[i] : std::round(values[i] * 10000.0f) / 10000.0f);
        }
        return out + "]";
    }

    // every node under root, depth first, with a name unique in the gun ("Name", then "Name#2" ...) and its parent's
    struct Entry
    {
        RE::NiAVObject* object;
        std::string name;
        std::string parent;
    };

    std::vector<Entry> walk(RE::NiAVObject* root)
    {
        std::vector<Entry> out;
        std::map<std::string, int> seen;
        std::function<void(RE::NiAVObject*, const std::string&)> visit = [&](RE::NiAVObject* object, const std::string& parent) {
            if (!object || out.size() >= MAX_NODES) {
                return;
            }
            std::string name = object->name.c_str() ? object->name.c_str() : "";
            if (name.empty()) {
                name = "(unnamed)";
            }
            if (const int count = ++seen[name]; count > 1) {
                name += std::format("#{}", count);
            }
            out.push_back({ object, name, parent });
            if (auto* node = object->IsNode()) {
                const std::string self = name;
                for (auto& child : node->children) {
                    visit(child.get(), self);
                }
            }
        };
        visit(root, "");
        return out;
    }

    RE::BGSAction* reloadAction()
    {
        static RE::BGSAction* action = [] {
            if (auto* handler = RE::TESDataHandler::GetSingleton()) {
                for (auto* candidate : handler->GetFormArray<RE::BGSAction>()) {
                    if (candidate && std::string_view(candidate->formEditorID.c_str()) == "ActionReload") {
                        return candidate;
                    }
                }
            }
            return static_cast<RE::BGSAction*>(nullptr);
        }();
        return action;
    }

    constexpr std::array<std::string_view, 8>
        HAND_BONES{ "LArm_Hand", "RArm_Hand", "LArm_Finger11", "LArm_Finger21", "LArm_Finger31", "RArm_Finger11", "RArm_Finger21", "RArm_Finger31" };
}

namespace vreload
{
    void ReloadRecorder::installEventHook()
    {
        if (_original) {
            return;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            return;
        }
        // the player's own vtable of the sink interface: the player's graph events alone go through it
        auto* sink = static_cast<RE::BSTEventSink<RE::BSAnimationGraphEvent>*>(player);
        auto* vtable = *reinterpret_cast<std::uintptr_t**>(sink);
        _original = vtable[PROCESS_EVENT_SLOT];
        REL::safe_write(reinterpret_cast<std::uintptr_t>(&vtable[PROCESS_EVENT_SLOT]), reinterpret_cast<std::uintptr_t>(&hookProcessEvent));
        logger::info("Reload recorder: hooked the player's animation graph events (vtable {:X})", reinterpret_cast<std::uintptr_t>(vtable) - REL::Module::get().base());
    }

    RE::BSEventNotifyControl ReloadRecorder::hookProcessEvent(RE::BSTEventSink<RE::BSAnimationGraphEvent>* sink, const RE::BSAnimationGraphEvent& event,
        RE::BSTEventSource<RE::BSAnimationGraphEvent>* source)
    {
        if (_collecting.load(std::memory_order_relaxed)) {
            const char* tag = event.tag.c_str();
            const char* payload = event.payload.c_str();
            std::scoped_lock lock(_eventsMutex);
            if (_events.size() < 10000) {
                _events.emplace_back(payload && *payload ? std::format("{}|{}", tag ? tag : "", payload) : std::string(tag ? tag : ""));
            }
        }
        return reinterpret_cast<SinkProcess>(_original)(sink, event, source);
    }

    std::filesystem::path ReloadRecorder::pathFor(const RE::TESObjectWEAP* gun)
    {
        std::string name(RE::TESFullName::GetFullName(*gun));
        for (auto& c : name) {
            if (!std::isalnum(static_cast<unsigned char>(c))) {
                c = '_';
            }
        }
        return std::filesystem::path(config::myGamesPath()) / "F4SE" / "VReload" / "ReloadAnims" / std::format("{:08X}_{}.ndjson", gun->GetFormID(), name);
    }

    std::string ReloadRecorder::pluginOf(const RE::TESObjectWEAP* gun)
    {
        auto* handler = RE::TESDataHandler::GetSingleton();
        if (!gun || !handler) {
            return {};
        }
        for (const auto* file : handler->files) {
            const auto formId = gun->GetFormID();
            // the light plugins share a place (0xFE), told apart by their own
            if (file && file->compileIndex == formId >> 24 && (formId >> 24 != 0xFE || file->smallFileCompileIndex == ((formId >> 12) & 0xFFF))) {
                return file->filename;
            }
        }
        return {};
    }

    bool ReloadRecorder::isGameOwn(const std::string& plugin)
    {
        return _stricmp(plugin.c_str(), "Fallout4.esm") == 0 || _stricmp(plugin.c_str(), "Fallout4_VR.esm") == 0 || _strnicmp(plugin.c_str(), "DLC", 3) == 0;
    }

    bool ReloadRecorder::isReloadable(const RE::TESObjectWEAP* gun)
    {
        return gun && gun->IsGunWeapon() && gun->weaponData.ammo && !gun->weaponData.flags.any(RE::WEAPON_FLAGS::kNotPlayable) &&
               !std::string_view(RE::TESFullName::GetFullName(*gun)).empty() && (gun->weaponData.ammoCapacity > 0 || !isGameOwn(pluginOf(gun)));
    }

    bool ReloadRecorder::playGameReload()
    {
        auto* action = reloadAction();
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!action || !player) {
            return false;
        }
        game::callPapyrusMethod(static_cast<RE::Actor*>(player), "PlayIdleAction", action, static_cast<RE::TESObjectREFR*>(nullptr));
        return true;
    }

    void ReloadRecorder::begin(const RE::TESObjectWEAP* gun, const std::string_view magazineKey, const std::uint32_t capacity, const std::filesystem::path& file)
    {
        end("restarted");
        auto* weapon = game::getWeaponNode();
        if (!gun || !weapon) {
            return;
        }
        const auto path = file.empty() ? pathFor(gun) : file;
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        _path = path;
        _file.open(path, std::ios::trunc);
        if (!_file) {
            logger::warn("Reload recorder: can't write '{}'", path.string());
            return;
        }
        _start = std::chrono::steady_clock::now();
        _frame = 0;
        _reloadEnded = false;
        _last.clear();
        {
            std::scoped_lock lock(_eventsMutex);
            _events.clear();
        }
        _collecting = true;

        const auto* ammo = gun->weaponData.ammo;
        _file << std::format(R"({{"gun":"{}","formId":"{:08X}","plugin":"{}","ammo":"{}","capacity":{},"magazine":"{}","tree":[)",
            escape(RE::TESFullName::GetFullName(*gun)),
            gun->GetFormID(),
            escape(pluginOf(gun)),
            ammo ? escape(RE::TESFullName::GetFullName(*ammo)) : "",
            capacity > 0 ? capacity : gun->weaponData.ammoCapacity,
            escape(magazineKey));
        bool first = true;
        for (const auto& entry : walk(weapon)) {
            // its bound's center in its own space and radius: a point to grab a part by that only turns
            const auto& bound = entry.object->worldBound;
            const auto center = bound.fRadius > 0.0f ? common::MatrixUtils::worldToLocalPoint(entry.object->world, bound.center) : RE::NiPoint3();
            const float radius = entry.object->world.scale > 0.0f ? bound.fRadius / entry.object->world.scale : 0.0f;
            _file << std::format(R"({}["{}","{}",{:.3f},{:.3f},{:.3f},{:.3f}])", first ? "" : ",", escape(entry.name), escape(entry.parent), center.x, center.y, center.z, radius);
            first = false;
        }
        _file << "]}\n";
    }

    void ReloadRecorder::frame(const int ammoCount)
    {
        if (!_file.is_open()) {
            return;
        }
        auto* weapon = game::getWeaponNode();
        if (!weapon) {
            return;
        }
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - _start).count();
        std::string line = std::format(R"({{"f":{},"ms":{},"ammo":{})", _frame++, ms, ammoCount);

        std::vector<std::string> events;
        {
            std::scoped_lock lock(_eventsMutex);
            events.swap(_events);
        }
        if (!events.empty()) {
            _reloadEnded = _reloadEnded || std::ranges::contains(events, "reloadStateExit");
            line += R"(,"ev":[)";
            for (std::size_t i = 0; i < events.size(); ++i) {
                line += std::format(R"({}"{}")", i ? "," : "", escape(events[i]));
            }
            line += "]";
        }

        // the hands, every frame, in the weapon's space
        line += R"(,"hands":{)";
        bool firstHand = true;
        for (const auto bone : HAND_BONES) {
            if (const auto* node = RE::NiNodeUtils::FindNode(game::getFirstPersonSkeleton(), bone)) {
                const auto local = common::MatrixUtils::worldToLocalTransform(weapon->world, node->world);
                line += std::format(R"({}"{}":{})", firstHand ? "" : ",", bone, numbers(flatten(local)));
                firstHand = false;
            }
        }
        line += "}";

        // the gun's nodes that changed since they were last written
        std::string nodes;
        for (const auto& entry : walk(weapon)) {
            const auto local = flatten(common::MatrixUtils::worldToLocalTransform(weapon->world, entry.object->world));
            const bool hidden = entry.object->GetAppCulled();
            auto it = _last.find(entry.name);
            if (it != _last.end() && it->second.hidden == hidden && !changed(it->second.transform, local)) {
                continue;
            }
            _last[entry.name] = { local, hidden };
            nodes += std::format(R"({}"{}":{{"t":{},"h":{}}})", nodes.empty() ? "" : ",", escape(entry.name), numbers(local), hidden ? 1 : 0);
        }
        if (!nodes.empty()) {
            _lastMotion = std::chrono::steady_clock::now();
            line += R"(,"n":{)" + nodes + "}";
        }
        _file << line << "}\n";
    }

    void ReloadRecorder::end(const std::string_view outcome)
    {
        _collecting = false;
        if (!_file.is_open()) {
            return;
        }
        _file << std::format(R"({{"end":"{}","frames":{}}})", escape(outcome), _frame) << "\n";
        _file.close();
        // only a whole reload is kept: a later survey tries the gun again
        if (outcome != "refilled") {
            std::error_code error;
            std::filesystem::remove(_path, error);
        }
    }
}
