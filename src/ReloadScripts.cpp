#include "ReloadScripts.h"

#include <nlohmann/json.hpp>

namespace
{
    RE::NiTransform transformFrom(const nlohmann::json& values, const std::size_t offset)
    {
        // translation, then the rotation row by row (ReloadRecorder)
        RE::NiTransform t;
        t.translate = RE::NiPoint3(values[offset].get<float>(), values[offset + 1].get<float>(), values[offset + 2].get<float>());
        for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 3; ++col) {
                t.rotate.entry[row][col] = values[offset + 3 + row * 3 + col].get<float>();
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
        script.formId = static_cast<std::uint32_t>(std::stoul(json.value("formId", "0"), nullptr, 16));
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
            step.springs = s.value("springs", false);
            if (s.contains("degrees") && s.contains("pivot") && s.contains("axis")) {
                step.degrees = s.at("degrees").get<float>();
                const auto& pv = s.at("pivot");
                const auto& ax = s.at("axis");
                step.pivot = RE::NiPoint3(pv[0].get<float>(), pv[1].get<float>(), pv[2].get<float>());
                step.axis = RE::NiPoint3(ax[0].get<float>(), ax[1].get<float>(), ax[2].get<float>());
            }
            std::vector<vreload::ReloadPath::Point> points;
            for (const auto& p : s.at("path")) {
                points.push_back({ p[0].get<float>(), p[1].get<float>(), p[2].get<float>() });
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
            part.point = RE::NiPoint3(point[0].get<float>(), point[1].get<float>(), point[2].get<float>());
            for (const auto& k : p.at("keys")) {
                // [t, 12 numbers, hidden]
                part.keys.push_back({ k[0].get<float>(), transformFrom(k, 1), k[13].get<int>() != 0 });
            }
            script.parts.emplace(name, std::move(part));
        }
        if (json.contains("crank")) {
            const auto& c = json.at("crank");
            const auto point = [&](const char* key) {
                const auto& v = c.at(key);
                return RE::NiPoint3(v[0].get<float>(), v[1].get<float>(), v[2].get<float>());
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
                return RE::NiPoint3(v[0].get<float>(), v[1].get<float>(), v[2].get<float>());
            };
            const auto rows = [](const nlohmann::json& m) {
                RE::NiMatrix3 r;
                for (int row = 0; row < 3; ++row) {
                    for (int col = 0; col < 3; ++col) {
                        r.entry[row][col] = m[row][col].get<float>();
                    }
                }
                return r;
            };
            if (holds.contains("crank")) {
                const auto& c = holds.at("crank");
                script.crankHold = vreload::ReloadScript::CrankHold{ .wristFromGrip = vec(c.at("wristFromGrip")), .wristRotation = rows(c.at("wristRotation")) };
            }
            if (holds.contains("magazine")) {
                const auto& m = holds.at("magazine");
                vreload::ReloadScript::MagazineHold hold;
                hold.slideRest = vec(m.at("slide").at("rest"));
                hold.slideOut = vec(m.at("slide").at("out"));
                hold.slideLength = m.at("slide").at("length").get<float>();
                hold.inWrist.translate = vec(m.at("inWrist").at("translate"));
                hold.inWrist.rotate = rows(m.at("inWrist").at("rotate"));
                hold.inWrist.scale = 1.0f;
                script.magazineHold = hold;
            }
        }
        return script;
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

    void ReloadScripts::load()
    {
        _scripts.clear();
        const std::filesystem::path folder = std::filesystem::path("Data") / "F4SE" / "Plugins" / "VReload" / "Reloads";
        std::error_code error;
        for (const auto& entry : std::filesystem::directory_iterator(folder, error)) {
            if (!entry.is_regular_file() || entry.path().extension() != ".json") {
                continue;
            }
            try {
                std::ifstream file(entry.path());
                auto script = parse(nlohmann::json::parse(file));
                if (script.formId == 0 || script.steps.empty()) {
                    logger::warn("Reload scripts: '{}' has no gun or no steps; skipped", entry.path().filename().string());
                    continue;
                }
                logger::info("Reload scripts: '{}' ({:08X}), {} steps", script.gun, script.formId, script.steps.size());
                _scripts[script.formId] = std::move(script);
            } catch (const std::exception& e) {
                logger::warn("Reload scripts: can't read '{}': {}", entry.path().filename().string(), e.what());
            }
        }
        logger::info("Reload scripts: {} loaded from '{}'", _scripts.size(), folder.string());
    }

    const ReloadScript* ReloadScripts::find(const std::uint32_t formId)
    {
        const auto it = _scripts.find(formId);
        return it == _scripts.end() ? nullptr : &it->second;
    }
}
