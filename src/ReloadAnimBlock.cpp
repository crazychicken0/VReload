#include "ReloadAnimBlock.h"

namespace
{
    // NotifyAnimationGraphImpl's slot in IAnimationGraphManagerHolder's vtable, after the destructor
    constexpr std::size_t NOTIFY_SLOT = 1;

    bool isReloadEvent(const std::string_view name)
    {
        constexpr std::string_view prefix = "reload";
        return name.size() >= prefix.size() && _strnicmp(name.data(), prefix.data(), prefix.size()) == 0;
    }
}

namespace vreload
{
    void ReloadAnimBlock::install()
    {
        if (_original) {
            return;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            return;
        }
        // the player's own vtable of the holder interface: the player's events alone go through it
        auto* holder = static_cast<RE::IAnimationGraphManagerHolder*>(player);
        auto* vtable = *reinterpret_cast<std::uintptr_t**>(holder);
        _original = vtable[NOTIFY_SLOT];
        REL::safe_write(reinterpret_cast<std::uintptr_t>(&vtable[NOTIFY_SLOT]), reinterpret_cast<std::uintptr_t>(&hookNotify));
        logger::info("Reload animation block: hooked the player's animation graph notify (vtable {:X}, original {:X})",
            reinterpret_cast<std::uintptr_t>(vtable) - REL::Module::get().base(),
            _original - REL::Module::get().base());
    }

    void ReloadAnimBlock::setBlocking(const bool blocking)
    {
        _blocking.store(blocking, std::memory_order_relaxed);
    }

    void ReloadAnimBlock::setBlockingBoltCharge(const bool blocking)
    {
        _blockingBoltCharge.store(blocking, std::memory_order_relaxed);
    }

    bool ReloadAnimBlock::takeBoltCharge()
    {
        return _boltCharged.exchange(false, std::memory_order_relaxed);
    }

    bool ReloadAnimBlock::takeReloadRequest()
    {
        return _reloadRequested.exchange(false, std::memory_order_relaxed);
    }

    bool ReloadAnimBlock::hookNotify(RE::IAnimationGraphManagerHolder* holder, const RE::BSFixedString& eventName)
    {
        const std::string_view name{ eventName.c_str() ? eventName.c_str() : "" };
        const bool boltCharge = _stricmp(name.data(), "boltChargeStart") == 0;
        const bool block = boltCharge ? _blockingBoltCharge.load(std::memory_order_relaxed) : _blocking.load(std::memory_order_relaxed) && isReloadEvent(name);
        if (boltCharge) {
            _boltCharged.store(true, std::memory_order_relaxed);
        }
        {
            std::scoped_lock lock(_seenMutex);
            if (_seen.emplace(name).second) {
                logger::info("Reload animation block: player animation event '{}'{}", name, block ? " (blocked)" : "");
            }
        }
        if (block) {
            if (!boltCharge) {
                _reloadRequested.store(true, std::memory_order_relaxed);
            }
            logger::sampleInfo(2000, "Reload animation block: dropped the game's reload animation event");
            return false;
        }
        return reinterpret_cast<bool (*)(RE::IAnimationGraphManagerHolder*, const RE::BSFixedString&)>(_original)(holder, eventName);
    }
}
