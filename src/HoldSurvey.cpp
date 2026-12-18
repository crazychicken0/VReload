#include "HoldSurvey.h"

#include "Config.h"
#include "ReloadRecorder.h"
#include "ReloadSpike.h"
#include "core/game/Console.h"
#include "core/game/GameUtils.h"
#include "core/game/PlayerNodes.h"

namespace
{
    // how long each step may take before the gun is given up on, and how long a drawn gun settles before its reload
    constexpr float EQUIP_TIMEOUT = 8.0f;
    constexpr float DRAW_ASK_AFTER = 1.5f;
    constexpr float SETTLE_TIME = 1.0f;
    constexpr float EMPTY_TIME = 0.4f;
    constexpr float REFILL_TIMEOUT = 10.0f;
    constexpr float AFTER_REFILL = 0.5f;
    // the animation is recorded past the refill, for the steps after it (closing the cylinder, the bolt forward)
    constexpr float RECORD_AFTER_REFILL = 3.0f;

    // menus that take the game from the survey, closed as they open
    constexpr std::array<std::string_view, 7> BLOCKING_MENUS{ "ExamineMenu", "ContainerMenu", "BarterMenu", "MessageBoxMenu", "LockpickingMenu", "BookMenu", "TerminalMenu" };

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

    std::string gunName(const RE::TESObjectWEAP* gun)
    {
        return std::format("'{}' ({:08X})", RE::TESFullName::GetFullName(*gun), gun->GetFormID());
    }
}

namespace vreload
{
    void HoldSurvey::onFrameUpdate(const AmmoSnapshot& snap, const std::string& gunMagazineKey)
    {
        if (_step == Step::Idle) {
            if (g_config.recordHoldsForAllGuns) {
                start(snap);
            }
            return;
        }
        if (!g_config.recordHoldsForAllGuns) {
            finish("turned off");
            return;
        }

        auto* gun = _index < _guns.size() ? _guns[_index] : nullptr;
        if (!gun) {
            finish("every gun done");
            return;
        }

        // a menu that takes the game stops drawing every gun after it: a unique gun (the Cryolator) opens its inspect
        // screen when picked up, and a container nearby can open its loot menu with no one at the controllers
        if (const auto* ui = RE::UI::GetSingleton()) {
            const auto open = std::ranges::find_if(BLOCKING_MENUS, [&](const std::string_view menu) {
                return ui->GetMenuOpen(menu);
            });
            if (open != BLOCKING_MENUS.end()) {
                if (auto* queue = RE::UIMessageQueue::GetSingleton(); queue && _closingMenu != *open) {
                    logger::info("Hold survey: closing '{}', which opened during {}", *open, gunName(gun));
                    queue->AddMessage(RE::BSFixedString(*open), RE::UI_MESSAGE_TYPE::kHide);
                    _closingMenu = *open;
                }
                _stepStart = std::chrono::steady_clock::now();
                return;
            }
        }
        _closingMenu = {};
        auto* player = RE::PlayerCharacter::GetSingleton();
        _recorder.frame(snap.weaponFormId == gun->GetFormID() ? static_cast<int>(snap.ammoCount) : -1);

        switch (_step) {
        case Step::Equip: {
            const auto* ammo = gun->weaponData.ammo;
            game::console::executeCommand(std::format("player.additem {:08X} 1 1", gun->GetFormID()));
            if (ammo) {
                game::console::executeCommand(std::format("player.additem {:08X} {} 1", ammo->GetFormID(), gun->weaponData.ammoCapacity * 2u + 10u));
            }
            game::console::executeCommand(std::format("player.equipitem {:08X}", gun->GetFormID()));
            _given = true;
            _drawAsked = false;
            go(Step::WaitEquipped);
            break;
        }
        case Step::WaitEquipped:
            if (snap.weaponFormId == gun->GetFormID() && game::isWeaponDrawn()) {
                go(Step::Settle);
            } else if (secondsInStep() > EQUIP_TIMEOUT) {
                logger::warn("Hold survey: {} wasn't equipped and drawn in {:.0f} s; skipped", gunName(gun), EQUIP_TIMEOUT);
                ++_failed;
                go(Step::Next);
            } else if (snap.weaponFormId == gun->GetFormID() && !_drawAsked && secondsInStep() > DRAW_ASK_AFTER) {
                _drawAsked = true;
                game::callPapyrusMethod(static_cast<RE::Actor*>(player), "DrawWeapon");
            }
            break;
        case Step::Settle:
            if (secondsInStep() > SETTLE_TIME) {
                _key = gunMagazineKey;
                _needHold = !_key.empty() && !g_config.magHolds.contains(_key);
                _needAnimation = !std::filesystem::exists(ReloadRecorder::pathFor(gun));
                if (!_needHold && !_needAnimation) {
                    logger::info("Hold survey: {} has its reload recorded{}; skipped", gunName(gun), _key.empty() ? "" : std::format(" and its magazine '{}' a hold", _key));
                    ++_known;
                    go(Step::Next);
                } else {
                    _recorder.begin(gun, _key);
                    ReloadSpike::setLoadedAmmo(snap, 0, "hold survey");
                    _refilled = false;
                    go(Step::Empty);
                }
            }
            break;
        case Step::Empty:
            if (secondsInStep() > EMPTY_TIME) {
                auto* action = reloadAction();
                if (!action) {
                    finish("the game's ActionReload wasn't found");
                    return;
                }
                game::callPapyrusMethod(static_cast<RE::Actor*>(player), "PlayIdleAction", action, static_cast<RE::TESObjectREFR*>(nullptr));
                go(Step::Reload);
            }
            break;
        case Step::Reload:
            go(Step::WaitRefill);
            break;
        case Step::WaitRefill:
            if (snap.weaponFormId == gun->GetFormID() && snap.ammoCount > 0) {
                // the recorder saves on the refill, later this frame: the result is read a moment after
                if (!_refilled) {
                    _refilled = true;
                    _refilledAt = std::chrono::steady_clock::now();
                } else if (std::chrono::duration<float>(std::chrono::steady_clock::now() - _refilledAt).count() > RECORD_AFTER_REFILL) {
                    _recorder.end("refilled");
                    if (!_needHold) {
                        logger::info("Hold survey: {} done, reload animation recorded", gunName(gun));
                        ++_recorded;
                    } else if (g_config.magHolds.contains(_key)) {
                        logger::info("Hold survey: {} done, reload animation and magazine '{}' recorded", gunName(gun), _key);
                        ++_recorded;
                    } else {
                        logger::warn("Hold survey: {} reloaded (animation recorded), but no hold was recorded for '{}' (the log above says why)", gunName(gun), _key);
                        ++_failed;
                    }
                    go(Step::Next);
                }
            } else if (secondsInStep() > REFILL_TIMEOUT) {
                _recorder.end("never refilled");
                logger::warn("Hold survey: {} never refilled in {:.0f} s (the game's reload didn't play); skipped", gunName(gun), REFILL_TIMEOUT);
                ++_failed;
                go(Step::Next);
            }
            break;
        case Step::Next:
            _recorder.end("stopped");
            takeBack();
            ++_index;
            if (_index % 10 == 0) {
                logger::info("Hold survey: {} of {} guns", _index, _guns.size());
            }
            go(Step::Equip);
            break;
        case Step::Idle:
            break;
        }
    }

    void HoldSurvey::start(const AmmoSnapshot& snap)
    {
        _guns.clear();
        if (auto* handler = RE::TESDataHandler::GetSingleton()) {
            for (auto* gun : handler->GetFormArray<RE::TESObjectWEAP>()) {
                if (gun && gun->IsGunWeapon() && gun->weaponData.ammo && gun->weaponData.ammoCapacity > 0 && !gun->weaponData.flags.any(RE::WEAPON_FLAGS::kNotPlayable) &&
                    !std::string_view(RE::TESFullName::GetFullName(*gun)).empty() &&
                    (g_config.recordHoldsPlugin.empty() || _stricmp(g_config.recordHoldsPlugin.c_str(), ReloadRecorder::pluginOf(gun).c_str()) == 0)) {
                    _guns.push_back(gun);
                }
            }
        }
        _index = 0;
        _recorded = _known = _failed = 0;
        _ownWeapon = snap.weaponFormId;
        logger::info("Hold survey: started, {} guns to try (the manual reload is off until it ends)", _guns.size());
        go(_guns.empty() ? Step::Idle : Step::Equip);
        if (_guns.empty()) {
            finish("no guns found");
        }
    }

    void HoldSurvey::finish(const std::string_view why)
    {
        if (_step != Step::Idle && _step != Step::Equip) {
            takeBack();
        }
        _recorder.end("survey ended");
        logger::info("Hold survey: ended ({}): {} recorded, {} already had one, {} failed, of {} guns tried", why, _recorded, _known, _failed, _index);
        if (_ownWeapon) {
            game::console::executeCommand(std::format("player.equipitem {:08X}", _ownWeapon));
        }
        _step = Step::Idle;
        _guns.clear();
        if (g_config.recordHoldsForAllGuns) {
            g_config.recordHoldsForAllGuns = false;
            g_config.saveConfigValue(Version::PROJECT.data(), "bRecordHoldsForAllGuns", false);
        }
    }

    void HoldSurvey::reset()
    {
        if (_step != Step::Idle) {
            logger::info("Hold survey: stopped by a load at gun {} of {}", _index, _guns.size());
        }
        _step = Step::Idle;
        _guns.clear();
        _given = false;
    }

    void HoldSurvey::go(const Step step)
    {
        _step = step;
        _stepStart = std::chrono::steady_clock::now();
    }

    float HoldSurvey::secondsInStep() const
    {
        return std::chrono::duration<float>(std::chrono::steady_clock::now() - _stepStart).count();
    }

    void HoldSurvey::takeBack()
    {
        if (!_given || _index >= _guns.size()) {
            return;
        }
        const auto* gun = _guns[_index];
        game::console::executeCommand(std::format("player.removeitem {:08X} 1 1", gun->GetFormID()));
        if (const auto* ammo = gun->weaponData.ammo) {
            game::console::executeCommand(std::format("player.removeitem {:08X} {} 1", ammo->GetFormID(), gun->weaponData.ammoCapacity * 2u + 10u));
        }
        _given = false;
    }
}
