#include "ReloadLearner.h"

#include "Config.h"
#include "GunFiles.h"
#include "ReloadBuilder.h"
#include "ReloadScripts.h"
#include "ReloadSpike.h"
#include "core/game/GameUtils.h"
#include "core/game/PlayerNodes.h"

namespace
{
    // the emptied gun settles before its reload is asked for
    constexpr float EMPTY_TIME = 0.4f;
    // the game's reload never began, or never ended
    constexpr float REFILL_TIMEOUT = 15.0f;
    constexpr float LONGEST = 30.0f;
    // with no word from the animation that it ended: this long after the count last rose and a part of the gun last moved. The
    // game counts all of the rounds with the first of those loaded one at a time
    constexpr float AFTER_REFILL = 3.0f;
    // the game's reload is tried this often on a gun, a run of the game, before it's left as it is
    constexpr int MOST_TRIES = 2;

    float secondsSince(const std::chrono::steady_clock::time_point time)
    {
        return std::chrono::duration<float>(std::chrono::steady_clock::now() - time).count();
    }
}

namespace vreload
{
    bool ReloadLearner::canLearn(const AmmoSnapshot& snap)
    {
        if (!g_config.learnReloads || !g_config.scriptedReloads || !snap.hasWeapon || ReloadScripts::find(snap.weaponFormId) || ReloadScripts::cantLearn(snap.weaponFormId)) {
            return false;
        }
        if (const auto tries = _failures.find(snap.weaponFormId); tries != _failures.end() && tries->second >= MOST_TRIES) {
            return false;
        }
        const auto* gun = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(snap.weaponFormId);
        // the game reloads only with ammo carried (the loaded rounds are a part of that count)
        return gun && !ReloadRecorder::isGameOwn(ReloadRecorder::pluginOf(gun)) && ReloadSpike::carriedAmmo() > 0;
    }

    void ReloadLearner::start(const AmmoSnapshot& snap, const std::string& gunMagazineKey)
    {
        const auto* gun = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(snap.weaponFormId);
        if (!gun || _step != Step::Idle) {
            return;
        }
        _formId = snap.weaponFormId;
        _gun = snap.weaponName;
        const auto folder = ReloadScripts::learnedFolder() / GunFiles::folderName(_gun, ReloadRecorder::pluginOf(gun), _formId);
        _recording = folder / GunFiles::RECORDING;
        _script = folder / GunFiles::RELOAD;
        _recorder.begin(gun, gunMagazineKey, snap.ammoCapacity, _recording);
        if (!_recorder.isRecording()) {
            ++_failures[_formId];
            _done = true;
            return;
        }
        logger::info("Reload learner: '{}' ({:08X}) has no reload script: the game's own reload plays once, to make one of", _gun, _formId);
        game::showNotification("VReload: watching this gun's reload once. The next one is yours.");
        // from empty, so the charging handle is in it
        ReloadSpike::setLoadedAmmo(snap, 0, "reload learner");
        _lastCount = 0;
        go(Step::Empty);
    }

    void ReloadLearner::onFrameUpdate(const AmmoSnapshot& snap)
    {
        if (_step == Step::Idle) {
            return;
        }
        if (_step == Step::Build) {
            finishBuild();
            return;
        }
        if (snap.weaponFormId != _formId || !game::isWeaponDrawn()) {
            giveUp(snap, "the gun was put away", false);
            return;
        }
        _recorder.frame(static_cast<int>(snap.ammoCount));
        if (snap.ammoCount > _lastCount) {
            _countChangedAt = std::chrono::steady_clock::now();
        }
        const bool refilled = snap.ammoCount > 0 || _lastCount > 0;
        _lastCount = snap.ammoCount;

        if (_step == Step::Empty) {
            if (secondsInStep() > EMPTY_TIME) {
                if (!ReloadRecorder::playGameReload()) {
                    giveUp(snap, "the game's reload action wasn't found", true);
                    return;
                }
                go(Step::Reload);
            }
            return;
        }
        if (!refilled) {
            // a long one (a belt) can count its rounds at its very end: waited for while the gun's parts still move
            if (secondsInStep() > LONGEST || (secondsInStep() > REFILL_TIMEOUT && secondsSince(_recorder.lastMotion()) > AFTER_REFILL)) {
                giveUp(snap, "the game's reload didn't play", true);
            }
            return;
        }
        if (_recorder.reloadEnded() || secondsSince((std::max)(_countChangedAt, _recorder.lastMotion())) > AFTER_REFILL || secondsInStep() > LONGEST) {
            _recorder.end("refilled");
            _done = true;
            logger::info("Reload learner: '{}' recorded, making its script", _gun);
            _building = std::async(std::launch::async, &ReloadLearner::build, _recording, _script);
            go(Step::Build);
        }
    }

    ReloadLearner::Built ReloadLearner::build(const std::filesystem::path& recording, const std::filesystem::path& script)
    {
        try {
            std::ifstream in(recording);
            auto result = ReloadBuilder::build(in);
            in.close();
            nlohmann::json json;
            if (result.script) {
                json = std::move(*result.script);
            } else {
                // kept, so the gun's reload isn't played again each session only to fail the same way
                in.open(recording);
                std::string header;
                std::getline(in, header);
                json = ReloadBuilder::identify(nlohmann::json::parse(header));
                json["problem"] = result.problem;
            }
            json["builder"] = ReloadBuilder::VERSION;
            std::filesystem::create_directories(script.parent_path());
            // one that was there, an older version's or changed by hand, is kept beside the new one
            std::error_code error;
            std::filesystem::rename(script, script.parent_path() / GunFiles::RELOAD_BEFORE, error);
            std::ofstream(script.parent_path() / GunFiles::STEPS, std::ios::trunc | std::ios::binary) << GunFiles::describe(json);
            std::ofstream out(script, std::ios::trunc);
            out << json.dump();
            out.close();
            return { script, out ? result.problem : "its script can't be written to " + script.string() };
        } catch (const std::exception& e) {
            return { script, e.what() };
        }
    }

    bool ReloadLearner::rebuild(const std::filesystem::path& script)
    {
        const auto recording = script.parent_path() / GunFiles::RECORDING;
        std::error_code error;
        return std::filesystem::exists(recording, error) && build(recording, script).problem.empty();
    }

    void ReloadLearner::finishBuild()
    {
        if (_building.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            return;
        }
        const auto built = _building.get();
        _step = Step::Idle;
        ReloadScripts::addLearned(built.path);
        if (ReloadScripts::find(_formId)) {
            _result = "learned";
            logger::info("Reload learner: '{}' learned, saved to '{}'", _gun, built.path.string());
            game::showNotification("VReload: reload learned. From now on it's done by hand.");
            return;
        }
        ++_failures[_formId];
        _result = built.problem.empty() ? "its script can't be used" : built.problem;
        logger::warn("Reload learner: no script for '{}': {}", _gun, _result);
        game::showNotification("VReload: this gun's own reload can't be copied. It keeps the plain magazine reload.");
    }

    void ReloadLearner::giveUp(const AmmoSnapshot& snap, const std::string_view why, const bool counts)
    {
        _recorder.end("stopped");
        _result = why;
        if (counts) {
            ++_failures[_formId];
        }
        logger::warn("Reload learner: '{}' not learned: {} ({} loaded)", _gun, why, snap.ammoCount);
        if (counts) {
            // no reload.json, so it is tried again; the reason is there to be found
            std::ofstream(_script.parent_path() / GunFiles::STEPS, std::ios::trunc | std::ios::binary) << GunFiles::describe({ { "gun", _gun }, { "problem", why } });
        }
        _step = Step::Idle;
        _done = true;
    }

    bool ReloadLearner::hasModdedGuns()
    {
        auto* handler = RE::TESDataHandler::GetSingleton();
        return handler && std::ranges::any_of(handler->GetFormArray<RE::TESObjectWEAP>(), [](const RE::TESObjectWEAP* gun) {
            return ReloadRecorder::isReloadable(gun) && !ReloadRecorder::isGameOwn(ReloadRecorder::pluginOf(gun));
        });
    }

    void ReloadLearner::writeReadme()
    {
        const auto path = ReloadScripts::learnedFolder() / GunFiles::README;
        const auto text = GunFiles::readme();
        std::ifstream in(path, std::ios::binary);
        if (in && std::string(std::istreambuf_iterator(in), {}) == text) {
            return;
        }
        in.close();
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        if (!(std::ofstream(path, std::ios::trunc | std::ios::binary) << text)) {
            logger::warn("Reload learner: can't write '{}'", path.string());
        }
    }

    void ReloadLearner::reset()
    {
        if (isRunning()) {
            logger::info("Reload learner: stopped by a load");
            _recorder.end("stopped");
            _step = Step::Idle;
        }
        _done = false;
    }

    ReloadLearner::Status ReloadLearner::status() const
    {
        static constexpr std::array NAMES{ "idle", "empty", "reload", "build" };
        return { NAMES[static_cast<std::size_t>(_step)], _gun, _result };
    }

    void ReloadLearner::go(const Step step)
    {
        _step = step;
        _stepStart = std::chrono::steady_clock::now();
    }

    float ReloadLearner::secondsInStep() const
    {
        return secondsSince(_stepStart);
    }
}
