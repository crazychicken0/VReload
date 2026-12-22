#include "ReloadScripts.h"

#include "GunFiles.h"
#include "ReloadBuilder.h"
#include "ReloadLearner.h"
#include "core/config/ConfigBase.h"

#include <nlohmann/json.hpp>

namespace
{
    RE::NiTransform transformFrom(const nlohmann::json& values, const std::size_t offset)
    {
        // translation, then the rotation row by row (ReloadRecorder)
        RE::NiTransform t;
        t.translate = RE::NiPoint3(values.at(offset).get<float>(), values.at(offset + 1).get<float>(), values.at(offset + 2).get<float>());
        for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 3; ++col) {
                t.rotate.entry[row][col] = values.at(offset + 3 + row * 3 + col).get<float>();
            }
        }
        t.scale = 1.0f;
        return t;
    }

    vreload::ReloadScript::Kind kindFrom(const std::string& name)
    {
        if (name == "eject") {
            return vreload::ReloadScript::Kind::Eject;
        }
        if (name == "insert") {
            return vreload::ReloadScript::Kind::Insert;
        }
        return vreload::ReloadScript::Kind::Move;
    }

    vreload::ReloadScript parse(const nlohmann::json& json)
    {
        vreload::ReloadScript script;
        script.gun = json.value("gun", "");
        script.plugin = json.value("plugin", "");
        const auto formId = [](const std::string& text) {
            return static_cast<std::uint32_t>(std::stoul(text, nullptr, 16));
        };
        script.formId = formId(json.value("formId", "0"));
        // other guns that reload the same way (a mod's variants of one)
        if (json.contains("alsoFor")) {
            for (const auto& other : json.at("alsoFor")) {
                script.alsoFor.push_back(formId(other.get<std::string>()));
            }
        }
        script.magazine = json.value("magazine", "");
        script.start = json.value("start", 0.0f);
        script.stop = json.value("stop", 0.0f);
        for (const auto& s : json.at("steps")) {
            vreload::ReloadScript::Step step;
            step.kind = kindFrom(s.value("kind", "move"));
            step.driver = s.value("driver", "");
            step.t0 = s.value("t0", 0.0f);
            step.t1 = s.value("t1", 0.0f);
            step.closes = s.value("closes", false);
            step.opens = s.value("opens", false);
            step.slap = s.value("slap", false);
            step.springs = s.value("springs", false);
            step.cycles = s.value("cycles", false);
            step.gunHand = s.value("gunHand", false);
            step.each = s.value("each", false);
            step.round = s.value("round", "");
            if (s.contains("degrees") && s.contains("pivot") && s.contains("axis")) {
                step.degrees = s.at("degrees").get<float>();
                const auto& pv = s.at("pivot");
                const auto& ax = s.at("axis");
                step.pivot = RE::NiPoint3(pv.at(0).get<float>(), pv.at(1).get<float>(), pv.at(2).get<float>());
                step.axis = RE::NiPoint3(ax.at(0).get<float>(), ax.at(1).get<float>(), ax.at(2).get<float>());
            }
            std::vector<vreload::ReloadPath::Point> points;
            for (const auto& p : s.at("path")) {
                points.push_back({ p.at(0).get<float>(), p.at(1).get<float>(), p.at(2).get<float>() });
            }
            step.path = vreload::ReloadPath(std::move(points));
            if (s.contains("sounds")) {
                for (const auto& sound : s.at("sounds")) {
                    step.sounds.push_back({ sound.value("at", 0.0f), sound.value("sound", "") });
                }
                std::ranges::stable_sort(step.sounds, {}, &vreload::ReloadScript::Sound::at);
            }
            script.steps.push_back(std::move(step));
        }
        for (const auto& [name, p] : json.at("parts").items()) {
            vreload::ReloadScript::Part part;
            const auto& point = p.at("point");
            part.point = RE::NiPoint3(point.at(0).get<float>(), point.at(1).get<float>(), point.at(2).get<float>());
            for (const auto& k : p.at("keys")) {
                // [t, 12 numbers, hidden]
                part.keys.push_back({ k.at(0).get<float>(), transformFrom(k, 1), k.at(13).get<int>() != 0 });
            }
            script.parts.emplace(name, std::move(part));
        }
        script.magazineReload = json.value("magazineReload", false);
        script.hammer = json.value("hammer", "");
        script.hammerSound = json.value("hammerSound", "");
        if (json.contains("hammerTimes")) {
            script.hammerCocked = json.at("hammerTimes").at(0).get<float>();
            script.hammerDown = json.at("hammerTimes").at(1).get<float>();
        } else if (const auto pull = std::ranges::find(script.steps, script.hammer, &vreload::ReloadScript::Step::driver); pull != script.steps.end()) {
            // a reload that starts by pulling the hammer: from cocked to as far as a shot drops it
            script.hammerCocked = pull->t0;
            script.hammerDown = pull->t1;
        }
        script.magFlick = json.value("magFlick", false);
        if (json.contains("crank")) {
            const auto& c = json.at("crank");
            const auto point = [&](const char* key) {
                const auto& v = c.at(key);
                return RE::NiPoint3(v.at(0).get<float>(), v.at(1).get<float>(), v.at(2).get<float>());
            };
            script.crank = vreload::ReloadScript::Crank{ .driver = c.value("driver", ""),
                .pivot = point("pivot"),
                .axis = point("axis"),
                .handle = point("handle"),
                .radius = c.value("radius", 0.0f) };
        }
        if (json.contains("holds")) {
            const auto& holds = json.at("holds");
            const auto vec = [](const nlohmann::json& v) {
                return RE::NiPoint3(v.at(0).get<float>(), v.at(1).get<float>(), v.at(2).get<float>());
            };
            const auto rows = [](const nlohmann::json& m) {
                RE::NiMatrix3 r;
                for (int row = 0; row < 3; ++row) {
                    for (int col = 0; col < 3; ++col) {
                        r.entry[row][col] = m.at(row).at(col).get<float>();
                    }
                }
                return r;
            };
            if (holds.contains("crank")) {
                const auto& c = holds.at("crank");
                script.crankHold = vreload::ReloadScript::CrankHold{ .wristFromGrip = vec(c.at("wristFromGrip")), .wristRotation = rows(c.at("wristRotation")) };
            }
            if (holds.contains("ammo")) {
                const auto& pose = holds.at("ammo").at("inWrist");
                RE::NiTransform inWrist;
                inWrist.translate = vec(pose.at("translate"));
                inWrist.rotate = rows(pose.at("rotate"));
                inWrist.scale = 1.0f;
                script.ammoInWrist = inWrist;
            }
            if (holds.contains("magazine")) {
                const auto& m = holds.at("magazine");
                vreload::ReloadScript::MagazineHold hold;
                hold.slideRest = vec(m.at("slide").at("rest"));
                hold.slideOut = vec(m.at("slide").at("out"));
                hold.slideLength = m.at("slide").at("length").get<float>();
                if (m.contains("inWrist")) {
                    RE::NiTransform inWrist;
                    inWrist.translate = vec(m.at("inWrist").at("translate"));
                    inWrist.rotate = rows(m.at("inWrist").at("rotate"));
                    inWrist.scale = 1.0f;
                    hold.inWrist = inWrist;
                }
                script.magazineHold = hold;
            }
        }
        return script;
    }

    /**
     * What a script can't be played with, for its author; empty when it's fine.
     */
    std::string problemWith(const vreload::ReloadScript& script)
    {
        if (script.formId == 0) {
            return "it names no gun (formId)";
        }
        if (script.steps.empty()) {
            return "it has no steps";
        }
        for (const auto& [name, part] : script.parts) {
            if (part.keys.empty()) {
                return std::format("its part '{}' has no keys", name);
            }
        }
        for (std::size_t i = 0; i < script.steps.size(); ++i) {
            const auto& step = script.steps[i];
            if (step.path.empty()) {
                return std::format("step {} has no path", i + 1);
            }
            if (step.t1 < step.t0) {
                return std::format("step {} ends before it starts (t0 {}, t1 {})", i + 1, step.t0, step.t1);
            }
            if (step.driver.empty() && step.kind != vreload::ReloadScript::Kind::Insert) {
                return std::format("step {} has no driver: only an insert of loose rounds goes without one", i + 1);
            }
            if (!step.driver.empty() && !script.parts.contains(step.driver)) {
                return std::format("step {} moves '{}', which isn't in its parts", i + 1, step.driver);
            }
        }
        return {};
    }

    // the form ID in this game: a plugin's own ID goes by where the plugin is in the load order; 0 when it isn't loaded
    std::uint32_t inLoadOrder(const std::string& plugin, const std::uint32_t formId)
    {
        if (plugin.empty()) {
            return formId;
        }
        auto* handler = RE::TESDataHandler::GetSingleton();
        const auto* form = handler ? handler->LookupForm(formId & 0xFFFFFF, plugin) : nullptr;
        return form && form->Is(RE::ENUM_FORM_ID::kWEAP) ? form->GetFormID() : 0;
    }
}

namespace vreload
{
    ReloadScript::Key ReloadScript::Part::at(const float t) const
    {
        if (keys.empty()) {
            return {};
        }
        if (t <= keys.front().t) {
            return keys.front();
        }
        if (t >= keys.back().t) {
            return keys.back();
        }
        const auto next = std::ranges::upper_bound(keys, t, {}, &Key::t);
        const auto& b = *next;
        const auto& a = *(next - 1);
        const float span = b.t - a.t;
        const float f = span > 1e-5f ? (t - a.t) / span : 1.0f;
        // moved toward the next key; turned as the nearer of the two (keys are a frame apart)
        Key key = f < 0.5f ? a : b;
        key.pose.translate = a.pose.translate + (b.pose.translate - a.pose.translate) * f;
        key.t = t;
        return key;
    }

    std::filesystem::path ReloadScripts::learnedFolder()
    {
        return std::filesystem::path(config::myGamesPath()) / "VReload";
    }

    void ReloadScripts::addLearned(const std::filesystem::path& path)
    {
        const auto name = path.parent_path().filename().string();
        try {
            const auto read = [&path] {
                std::ifstream file(path);
                return nlohmann::json::parse(file);
            };
            auto json = read();
            if (!GunFiles::isCurrent(json, ReloadBuilder::VERSION)) {
                if (!ReloadLearner::rebuild(path)) {
                    logger::info("Reload scripts: learned '{}' is from another version of VReload: the gun is learned again", name);
                    return;
                }
                logger::info("Reload scripts: learned '{}' made anew from its recording by this version's rules", name);
                json = read();
            }
            const auto formId = inLoadOrder(json.value("plugin", ""), static_cast<std::uint32_t>(std::stoul(json.value("formId", "0"), nullptr, 16)));
            if (formId == 0 || _scripts.contains(formId)) {
                logger::info("Reload scripts: learned '{}' not used: {}", name, formId == 0 ? "its plugin isn't on" : "the gun has a script");
                return;
            }
            if (json.contains("problem")) {
                logger::info("Reload scripts: '{}' had no reload to learn: {}", name, json.at("problem").get<std::string>());
                _cantLearn.insert(formId);
                return;
            }
            auto script = parse(json);
            if (const auto problem = problemWith(script); !problem.empty()) {
                logger::warn("Reload scripts: learned '{}' skipped: {}", name, problem);
                return;
            }
            script.formId = formId;
            logger::info("Reload scripts: learned '{}' ({:08X}), {} steps{}", script.gun, formId, script.steps.size(), script.magazineReload ? ", a magazine gun" : "");
            _scripts.emplace(formId, std::move(script));
        } catch (const std::exception& e) {
            logger::warn("Reload scripts: can't read learned '{}': {}", name, e.what());
        }
    }

    void ReloadScripts::load()
    {
        _scripts.clear();
        _cantLearn.clear();
        const std::filesystem::path folder = std::filesystem::path("Data") / "F4SE" / "Plugins" / "VReload" / "Reloads";
        // VReload's own first, then the add-ons' (they name their plugin), in path order: a later one wins a gun two give
        std::vector<std::filesystem::path> files;
        std::error_code error;
        for (auto entry = std::filesystem::recursive_directory_iterator(folder, error); !error && entry != std::filesystem::recursive_directory_iterator();
            entry.increment(error)) {
            std::error_code typeError;
            if (entry->is_regular_file(typeError) && entry->path().extension() == ".json") {
                files.push_back(entry->path());
            }
        }
        std::ranges::sort(files);
        std::vector<std::pair<std::string, ReloadScript>> scripts;
        for (const auto& path : files) {
            const auto name = path.lexically_relative(folder).string();
            try {
                std::ifstream file(path);
                auto script = parse(nlohmann::json::parse(file));
                if (const auto problem = problemWith(script); !problem.empty()) {
                    logger::warn("Reload scripts: '{}' skipped: {}", name, problem);
                    continue;
                }
                scripts.emplace_back(name, std::move(script));
            } catch (const std::exception& e) {
                logger::warn("Reload scripts: can't read '{}': {}", name, e.what());
            }
        }
        std::ranges::stable_partition(scripts, [](const auto& named) {
            return named.second.plugin.empty();
        });
        for (auto& [name, script] : scripts) {
            auto guns = script.alsoFor;
            guns.insert(guns.begin(), script.formId);
            for (const auto local : guns) {
                const auto formId = inLoadOrder(script.plugin, local);
                if (formId == 0) {
                    logger::info("Reload scripts: '{}' not used: no gun {:06X} in '{}' (is the plugin on?)", name, local & 0xFFFFFF, script.plugin);
                    continue;
                }
                const bool replaces = _scripts.contains(formId);
                auto& placed = _scripts[formId] = script;
                placed.formId = formId;
                if (script.plugin.empty()) {
                    logger::info("Reload scripts: '{}' ({:08X}), {} steps", script.gun, formId, script.steps.size());
                } else {
                    logger::info("Reload scripts: add-on '{}': '{}' ({:08X}, '{}'), {} steps{}",
                        name,
                        script.gun,
                        formId,
                        script.plugin,
                        script.steps.size(),
                        replaces ? ", in place of the ones it had" : "");
                }
            }
        }
        logger::info("Reload scripts: {} loaded from '{}'", _scripts.size(), folder.string());
        std::error_code learnedError;
        for (auto entry = std::filesystem::directory_iterator(learnedFolder(), learnedError); !learnedError && entry != std::filesystem::directory_iterator();
            entry.increment(learnedError)) {
            std::error_code existsError;
            if (const auto reload = entry->path() / GunFiles::RELOAD; std::filesystem::exists(reload, existsError)) {
                addLearned(reload);
            }
        }
    }

    const ReloadScript* ReloadScripts::find(const std::uint32_t formId)
    {
        const auto it = _scripts.find(formId);
        return it == _scripts.end() ? nullptr : &it->second;
    }
}
