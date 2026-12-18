#include "GunTest.h"

#include "Config.h"
#include "core/game/Console.h"
#include "core/game/GameUtils.h"
#include "core/game/PlayerNodes.h"
#include "vr/input/VRControllersManager.h"

namespace
{
    constexpr float DRAW_ASK_AFTER = 1.5f;
    constexpr float EQUIP_TIMEOUT = 8.0f;
    // the inventory settles before what's left is counted and the next gun comes
    constexpr float RETURN_TIME = 0.5f;

    // plenty to try a gun with: this many magazines, and at least this many rounds
    constexpr std::uint32_t MAGAZINES = 6;
    constexpr std::uint32_t FEWEST_ROUNDS = 20;
    // a fusion core is a whole magazine: the gun's capacity counts its charge, not cores
    constexpr std::uint32_t FUSION_CORE = 0x75FE4;

    // the inventory didn't always take a removal: asked again this many times
    constexpr int RETURN_TRIES = 6;

    // playable in the game's data, but not guns anyone holds: artillery, and the bare frame of the pipe guns
    constexpr std::array<std::string_view, 3> NOT_HELD{ "Mortar", "Nuke", "Handmade Gun" };

    std::string nameOf(const RE::TESObjectWEAP* gun)
    {
        return std::string(RE::TESFullName::GetFullName(*gun));
    }

    // how many the player carries, read on the game thread, where the inventory changes
    std::uint32_t carried(const RE::TESForm* form)
    {
        const auto* player = game::getPlayer();
        if (!player || !player->inventoryList) {
            return 0;
        }
        std::uint32_t count = 0;
        for (const auto& item : player->inventoryList->data) {
            if (item.object == form) {
                count += item.GetCount();
            }
        }
        return count;
    }

    // the ammo the gun in hand takes, as modded
    const RE::TESAmmo* equippedAmmo()
    {
        const auto* player = game::getPlayer();
        const auto* process = player ? player->currentProcess : nullptr;
        const auto* middleHigh = process ? process->middleHigh : nullptr;
        if (!middleHigh || middleHigh->equippedItems.empty()) {
            return nullptr;
        }
        const auto* data = static_cast<const RE::EquippedWeaponData*>(middleHigh->equippedItems[0].data.get());
        return data ? data->ammo : nullptr;
    }
}

namespace vreload
{
    void GunTest::onFrameUpdate(const AmmoSnapshot& snap)
    {
        if (_step == Step::Idle) {
            if (_savingBlocked) {
                blockSaving(false); // a save loaded during a test
            }
            if (g_config.testAllGuns && !game::isGameMenuTakingInput()) {
                start(snap);
            }
            return;
        }
        // the settings are changed in a menu: acted on once it's closed
        if (game::isGameMenuTakingInput()) {
            return;
        }

        const bool next = input::controllers().check(g_config.nextTestGunBinding);
        if (_step == Step::WaitEquipped || _step == Step::Try) {
            const auto asked = static_cast<std::size_t>(std::clamp(g_config.testGunNumber, 1, static_cast<int>(_guns.size()))) - 1;
            if (!g_config.testAllGuns) {
                _ending = "turned off";
            } else if (asked != _index) {
                _index = asked; // set in the config: that gun next
            } else if (next && _index + 1 < _guns.size()) {
                ++_index;
            } else if (next) {
                _index = 0;
                _ending = "every gun tried";
            } else {
                if (_step == Step::Try) {
                    return;
                }
                if (snap.weaponFormId == _gun->GetFormID() && game::isWeaponDrawn()) {
                    // a gun modded to another caliber (one of the player's own) gets that too
                    lendAmmo(equippedAmmo(), snap.ammoCapacity);
                    go(Step::Try);
                } else if (secondsInStep() > EQUIP_TIMEOUT) {
                    logger::warn("Gun test: '{}' wasn't equipped and drawn in {:.0f} s", nameOf(_gun), EQUIP_TIMEOUT);
                    game::showNotification(std::format("VReload: '{}' didn't equip. Equip it yourself, or go to the next gun.", nameOf(_gun)));
                    go(Step::Try);
                } else if (!_drawAsked && secondsInStep() > DRAW_ASK_AFTER) {
                    _drawAsked = true;
                    game::callPapyrusMethod(static_cast<RE::Actor*>(RE::PlayerCharacter::GetSingleton()), "DrawWeapon");
                }
                return;
            }
            saveNumber();
            _returnTries = 1;
            takeBack();
            go(Step::CheckReturned);
            return;
        }

        if (_step == Step::CheckReturned) {
            if (secondsInStep() > RETURN_TIME) {
                if (!isReturned() && _returnTries < RETURN_TRIES) {
                    ++_returnTries;
                    takeBack();
                    go(Step::CheckReturned);
                    return;
                }
                checkReturned();
                _gun = nullptr;
                _lent.clear();
                if (_ending.empty()) {
                    go(Step::Give);
                } else {
                    finish(_ending);
                }
            }
            return;
        }

        // Step::Give
        _gun = _guns[_index];
        _gunsBefore = carried(_gun);
        _drawAsked = false;
        lendAmmo(_gun->weaponData.ammo, _gun->weaponData.ammoCapacity);
        if (_gunsBefore == 0) {
            game::console::executeCommand(std::format("player.additem {:08X} 1 1", _gun->GetFormID()));
        }
        if (snap.weaponFormId != _gun->GetFormID()) {
            game::console::executeCommand(std::format("player.equipitem {:08X}", _gun->GetFormID()));
        }
        logger::info("Gun test: {} of {}, '{}' ({:08X}){}", _index + 1, _guns.size(), nameOf(_gun), _gun->GetFormID(), _gunsBefore > 0 ? ", the player's own" : "");
        game::showNotification(std::format("VReload gun {} of {}: {}{}", _index + 1, _guns.size(), nameOf(_gun), _gunsBefore > 0 ? " (your own)" : ""));
        go(Step::WaitEquipped);
    }

    GunTest::Status GunTest::status() const
    {
        if (_step == Step::Idle) {
            return {};
        }
        return { .running = true, .number = _index + 1, .count = _guns.size(), .gun = _gun ? nameOf(_gun) : "", .ready = _step == Step::Try };
    }

    void GunTest::start(const AmmoSnapshot& snap)
    {
        _guns.clear();
        if (auto* handler = RE::TESDataHandler::GetSingleton()) {
            for (auto* gun : handler->GetFormArray<RE::TESObjectWEAP>()) {
                if (gun && gun->IsGunWeapon() && gun->weaponData.ammo && gun->weaponData.ammoCapacity > 0 && !gun->weaponData.flags.any(RE::WEAPON_FLAGS::kNotPlayable) &&
                    !nameOf(gun).empty() && !std::ranges::contains(NOT_HELD, nameOf(gun))) {
                    _guns.push_back(gun);
                }
            }
        }
        _ending.clear();
        _ownWeapon = snap.weaponFormId;
        if (_guns.empty()) {
            finish("no guns found");
            return;
        }
        _index = static_cast<std::size_t>(std::clamp(g_config.testGunNumber, 1, static_cast<int>(_guns.size()))) - 1;
        g_config.testGunNumber = static_cast<int>(_index) + 1;
        blockSaving(true);
        logger::info("Gun test: started at gun {} of {}; saving is off until it ends", _index + 1, _guns.size());
        go(Step::Give);
    }

    void GunTest::finish(const std::string_view why)
    {
        logger::info("Gun test: ended ({})", why);
        if (_ownWeapon) {
            game::console::executeCommand(std::format("player.equipitem {:08X}", _ownWeapon));
        }
        blockSaving(false);
        game::showNotification(std::format("VReload: gun test ended ({}). Saving is back on.", why));
        _step = Step::Idle;
        _guns.clear();
        if (g_config.testAllGuns) {
            g_config.testAllGuns = false;
            g_config.saveConfigValue(Version::PROJECT.data(), "bTestAllGuns", false);
        }
    }

    void GunTest::reset()
    {
        if (_step != Step::Idle) {
            logger::info("Gun test: stopped by a load at gun {} of {}", _index + 1, _guns.size());
        }
        _step = Step::Idle;
        _guns.clear();
        _gun = nullptr;
        _lent.clear();
    }

    void GunTest::go(const Step step)
    {
        _step = step;
        _stepStart = std::chrono::steady_clock::now();
    }

    void GunTest::lendAmmo(const RE::TESAmmo* ammo, const std::uint32_t capacity)
    {
        if (!ammo || std::ranges::contains(_lent, ammo, &Lent::ammo)) {
            return;
        }
        _lent.push_back({ .ammo = ammo, .before = carried(ammo) });
        const auto rounds = ammo->GetFormID() == FUSION_CORE ? MAGAZINES : (std::max)(capacity * MAGAZINES, FEWEST_ROUNDS);
        game::console::executeCommand(std::format("player.additem {:08X} {} 1", ammo->GetFormID(), rounds));
    }

    void GunTest::takeBack()
    {
        // one lent and since dropped isn't taken from the player's own: there were none
        if (_gunsBefore == 0 && carried(_gun) > 0) {
            game::console::executeCommand(std::format("player.removeitem {:08X} {} 1", _gun->GetFormID(), carried(_gun)));
        }
        // what's left of the ammo lent; rounds of their own fired after it ran out come back
        for (const auto& lent : _lent) {
            const auto now = carried(lent.ammo);
            if (now > lent.before) {
                game::console::executeCommand(std::format("player.removeitem {:08X} {} 1", lent.ammo->GetFormID(), now - lent.before));
            } else if (now < lent.before) {
                game::console::executeCommand(std::format("player.additem {:08X} {} 1", lent.ammo->GetFormID(), lent.before - now));
            }
        }
    }

    bool GunTest::isReturned() const
    {
        return carried(_gun) == _gunsBefore && std::ranges::all_of(_lent, [](const Lent& lent) {
            return carried(lent.ammo) == lent.before;
        });
    }

    void GunTest::checkReturned() const
    {
        std::string counts = std::format("gun {} -> {}", _gunsBefore, carried(_gun));
        for (const auto& lent : _lent) {
            counts += std::format(", {} {} -> {}", RE::TESFullName::GetFullName(*lent.ammo), lent.before, carried(lent.ammo));
        }
        if (isReturned()) {
            logger::info("Gun test: '{}' returned, the inventory as it was ({}){}", nameOf(_gun), counts, _returnTries > 1 ? std::format(", asked {} times", _returnTries) : "");
        } else {
            logger::warn("Gun test: '{}' returned, but the inventory isn't as it was ({})", nameOf(_gun), counts);
        }
    }

    void GunTest::saveNumber() const
    {
        g_config.testGunNumber = static_cast<int>(_index) + 1;
        g_config.saveConfigValue(Version::PROJECT.data(), "iTestGunNumber", g_config.testGunNumber);
    }

    void GunTest::blockSaving(const bool block)
    {
        // saving, waiting, and the message that the controls are disabled
        if (game::callPapyrusGlobalFunction("Game", "SetInChargen", block, false, false)) {
            _savingBlocked = block;
        }
    }

    float GunTest::secondsInStep() const
    {
        return std::chrono::duration<float>(std::chrono::steady_clock::now() - _stepStart).count();
    }
}
