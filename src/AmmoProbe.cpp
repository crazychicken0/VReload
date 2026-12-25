#include "AmmoProbe.h"

#include "core/game/PlayerNodes.h"

namespace
{
    // Fallout4.esm's 'dn_HasReceiver_FastSemiAuto', which names a gun "Hair Trigger": every hair trigger receiver of the
    // game and its DLCs adds it, and nothing else does (.local\scripts\hair_trigger.py), so a mod's made the same way is
    // known too
    constexpr RE::TESFormID HAIR_TRIGGER_KEYWORD = 0x0016303B;
}

namespace vreload
{
    AmmoSnapshot AmmoProbe::read()
    {
        AmmoSnapshot snap;

        const auto* player = game::getPlayer();
        const auto* process = player ? player->currentProcess : nullptr;
        const auto* middleHigh = process ? process->middleHigh : nullptr;
        if (!middleHigh || middleHigh->equippedItems.empty()) {
            return snap;
        }

        const auto& equipped = middleHigh->equippedItems[0];
        auto* weapon = equipped.item.object ? equipped.item.object->As<RE::TESObjectWEAP>() : nullptr;
        if (!weapon) {
            return snap;
        }

        snap.hasWeapon = true;
        snap.weaponFormId = weapon->GetFormID();
        snap.weaponName = std::string(RE::TESFullName::GetFullName(*weapon));

        // the instance (with its mods) has the real capacity; the base form's is the fallback
        const auto* instance = static_cast<const RE::TESObjectWEAP::InstanceData*>(equipped.item.instanceData.get());
        snap.ammoCapacity = instance ? instance->ammoCapacity : weapon->weaponData.ammoCapacity;
        snap.isGun = (instance ? instance->type : weapon->weaponData.type).get() == RE::WEAPON_TYPE::kGun;
        // the receiver's keywords are the instance's; a gun that has one built in carries it on its own form
        snap.hairTrigger = (instance && instance->keywords && instance->keywords->HasKeywordID(HAIR_TRIGGER_KEYWORD)) || weapon->HasKeywordID(HAIR_TRIGGER_KEYWORD);

        if (const auto* data = static_cast<const RE::EquippedWeaponData*>(equipped.data.get())) {
            snap.ammoCount = data->ammoCount;
            if (data->ammo) {
                snap.ammoName = std::string(RE::TESFullName::GetFullName(*data->ammo));
            }
        }
        return snap;
    }

    const RE::BGSSoundDescriptorForm* AmmoProbe::dryFireSound()
    {
        const auto* player = game::getPlayer();
        const auto* process = player ? player->currentProcess : nullptr;
        const auto* middleHigh = process ? process->middleHigh : nullptr;
        if (!middleHigh || middleHigh->equippedItems.empty()) {
            return nullptr;
        }
        const auto& item = middleHigh->equippedItems[0].item;
        const auto* weapon = item.object ? item.object->As<RE::TESObjectWEAP>() : nullptr;
        if (!weapon) {
            return nullptr;
        }
        const auto* instance = static_cast<const RE::TESObjectWEAP::InstanceData*>(item.instanceData.get());
        return instance ? instance->attackFailSound : weapon->weaponData.attackFailSound;
    }

    void AmmoProbe::onFrameUpdate(const float logIntervalSec)
    {
        const auto now = std::chrono::steady_clock::now();
        const auto snap = read();

        if (!snap.sameLoadout(_last)) {
            if (snap.hasWeapon) {
                logger::info("Equipped: '{}' ({:08X}) ammo='{}' loaded={}/{}", snap.weaponName, snap.weaponFormId, snap.ammoName, snap.ammoCount, snap.ammoCapacity);
            } else {
                logger::info("Equipped: no weapon");
            }
        } else if (snap.hasWeapon && snap.ammoCount != _last.ammoCount) {
            const auto delta = static_cast<std::int64_t>(snap.ammoCount) - static_cast<std::int64_t>(_last.ammoCount);
            logger::info("Ammo changed: '{}' {} -> {} ({:+}) of {}", snap.weaponName, _last.ammoCount, snap.ammoCount, delta, snap.ammoCapacity);
        }

        if (logIntervalSec > 0 && snap.hasWeapon && now - _lastPeriodicLog >= std::chrono::duration<float>(logIntervalSec)) {
            _lastPeriodicLog = now;
            logger::info("Tick: '{}' loaded={}/{}", snap.weaponName, snap.ammoCount, snap.ammoCapacity);
        }

        _last = snap;
    }
}
