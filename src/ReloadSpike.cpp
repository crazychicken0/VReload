#include "ReloadSpike.h"

#include "Config.h"
#include "core/game/PlayerNodes.h"
#include "core/input/InputBindingParser.h"
#include "vr/input/VRControllersManager.h"

namespace
{
    constexpr std::uint32_t GUN_STATE_RELOADING = static_cast<std::uint32_t>(RE::GUN_STATE::kReloading);

    const char* gunStateName(const std::uint32_t state)
    {
        static constexpr std::array NAMES{ "drawn", "relaxed", "blocked", "alert", "reloading", "throwing", "sighted", "fire", "fireSighted" };
        return state < NAMES.size() ? NAMES[state] : "?";
    }

    // the buttons whose holds are logged when a reload starts
    constexpr std::array LOGGED_BUTTONS{ vr::k_EButton_System,
        vr::k_EButton_ApplicationMenu,
        vr::k_EButton_Grip,
        vr::k_EButton_A,
        vr::k_EButton_SteamVR_Touchpad,
        vr::k_EButton_SteamVR_Trigger };
}

namespace vreload
{
    std::uint32_t ReloadSpike::readGunState()
    {
        const auto* player = game::getPlayer();
        if (!player) {
            return 0;
        }
        // ActorState's flags word at +0x0C: gunState is bits 14-17 on flat and one bit higher, 15-18, on VR
        // (Fallout4VR.exe's gun state setter at 0xE77100 masks 0x78000)
        const auto* state = static_cast<const RE::ActorState*>(player);
        std::uint32_t flags = 0;
        std::memcpy(&flags, reinterpret_cast<const std::byte*>(state) + 0x0C, sizeof(flags));
        return (flags >> (REL::Module::IsVR() ? 15 : 14)) & 0xF;
    }

    void ReloadSpike::reset()
    {
        _reloading = false;
        _refillSeen = false;
        _lastCount = 0;
        _lastGunState = 0;
    }

    void ReloadSpike::onFrameUpdate(const AmmoSnapshot& snap)
    {
        const auto gunState = readGunState();
        if (g_config.logGunState && gunState != _lastGunState) {
            logger::info("Gun state: {} -> {}", gunStateName(_lastGunState), gunStateName(gunState));
        }

        if (snap.hasWeapon) {
            const bool reloadingNow = gunState == GUN_STATE_RELOADING;
            if (reloadingNow && !_reloading) {
                onReloadStarted(snap);
            }

            // the refill: the count goes up while (or right after) the vanilla reload runs
            if (_reloading && snap.ammoCount > _lastCount) {
                const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - _reloadStart).count();
                logger::info("Reload refill: {} -> {} at {} ms into the reload (gun state '{}')", _lastCount, snap.ammoCount, ms, gunStateName(gunState));
                _refillSeen = true;
                if (g_config.vetoVanillaReload) {
                    ++_vetoCount;
                    setLoadedAmmo(snap, _countAtReloadStart, "veto of the vanilla refill");
                }
            }

            if (!reloadingNow && _reloading) {
                onReloadEnded(snap);
            }

            handleDebugBindings(snap);
        } else if (_reloading) {
            logger::info("Reload interrupted: weapon unequipped");
            _reloading = false;
        }

        _lastGunState = gunState;
        // read again: a veto or a debug binding may have changed it this frame
        _lastCount = AmmoProbe::read().ammoCount;
    }

    void ReloadSpike::onReloadStarted(const AmmoSnapshot& snap)
    {
        _reloading = true;
        _refillSeen = false;
        _reloadStart = std::chrono::steady_clock::now();
        _countAtReloadStart = snap.ammoCount;
        logger::info("Reload started: '{}' loaded={}/{} carried={} buttons held: {}", snap.weaponName, snap.ammoCount, snap.ammoCapacity, carriedAmmo(), heldButtons());
    }

    void ReloadSpike::onReloadEnded(const AmmoSnapshot& snap)
    {
        _reloading = false;
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - _reloadStart).count();
        logger::info("Reload ended after {} ms: loaded={}/{} carried={} refill seen: {}", ms, snap.ammoCount, snap.ammoCapacity, carriedAmmo(), _refillSeen);
        // a refill that lands after the gun state leaves "reloading" is caught by keeping the window open one more check
        if (!_refillSeen && snap.ammoCount > _countAtReloadStart) {
            logger::info("Reload refill landed as the state changed: {} -> {}", _countAtReloadStart, snap.ammoCount);
            if (g_config.vetoVanillaReload) {
                ++_vetoCount;
                setLoadedAmmo(snap, _countAtReloadStart, "veto of the vanilla refill");
            }
        }
    }

    void ReloadSpike::handleDebugBindings(const AmmoSnapshot& snap)
    {
        auto& controllers = input::controllers();
        if (controllers.check(g_config.emptyMagBinding)) {
            setLoadedAmmo(snap, 0, "debug: empty magazine");
        }
        if (controllers.check(g_config.fillMagBinding)) {
            const auto carried = carriedAmmo();
            const auto fill = (std::min)(snap.ammoCapacity, carried);
            logger::info("Fill: capacity={} carried={} -> {}", snap.ammoCapacity, carried, fill);
            setLoadedAmmo(snap, fill, "debug: fill magazine");
        }
    }

    void ReloadSpike::setLoadedAmmo(const AmmoSnapshot& snap, const std::uint32_t count, const std::string_view why)
    {
        auto* player = game::getPlayer();
        if (!player || !snap.hasWeapon) {
            return;
        }

        player->SetCurrentAmmoCount(RE::BGSEquipIndex{ 0 }, count);
        const auto after = AmmoProbe::read().ammoCount;
        if (after == count) {
            logger::info("Set ammo ({}): {} -> {} via SetCurrentAmmoCount", why, snap.ammoCount, count);
            return;
        }

        // the call didn't take: write the field directly, and say so, since the spike wants to know
        logger::warn("Set ammo ({}): SetCurrentAmmoCount left {} (wanted {}); writing the field", why, after, count);
        auto* middleHigh = player->currentProcess ? player->currentProcess->middleHigh : nullptr;
        if (middleHigh && !middleHigh->equippedItems.empty()) {
            if (auto* data = static_cast<RE::EquippedWeaponData*>(middleHigh->equippedItems[0].data.get())) {
                data->ammoCount = count;
            }
        }
    }

    std::uint32_t ReloadSpike::carriedAmmo()
    {
        const auto* player = game::getPlayer();
        const auto* process = player ? player->currentProcess : nullptr;
        const auto* middleHigh = process ? process->middleHigh : nullptr;
        if (!middleHigh || middleHigh->equippedItems.empty() || !player->inventoryList) {
            return 0;
        }
        const auto* data = static_cast<const RE::EquippedWeaponData*>(middleHigh->equippedItems[0].data.get());
        const auto* ammo = data ? data->ammo : nullptr;
        if (!ammo) {
            return 0;
        }

        // a read on the game thread, which is where the inventory changes
        std::uint32_t count = 0;
        for (const auto& item : player->inventoryList->data) {
            if (item.object == ammo) {
                count += item.GetCount();
            }
        }
        return count;
    }

    std::string ReloadSpike::heldButtons()
    {
        std::string out;
        auto& controllers = input::controllers();
        for (const auto hand : { input::Hand::Primary, input::Hand::Offhand }) {
            for (const auto button : LOGGED_BUTTONS) {
                if (controllers.isPressHeldDown(hand, button)) {
                    out += std::format("{}{}:{}", out.empty() ? "" : " ", hand == input::Hand::Primary ? "primary" : "offhand", input::buttonName(button));
                }
            }
        }
        return out.empty() ? "none" : out;
    }
}
