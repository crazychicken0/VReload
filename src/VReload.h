#pragma once

#include "AmmoProbe.h"
#include "Config.h"
#include "core/ModBase.h"

namespace vreload
{
    class VReload : public ModBase
    {
    public:
        // 64 bytes of trampoline for the mod's own hooks, 14 each; the framework's hooks have theirs beside it
        VReload()
            : ModBase(Version::PROJECT, Version::NAME, &g_config, { .trampolineAllocationSize = 64, .setupMainGameLoop = true })
        {}

    protected:
        virtual void onModLoaded(const F4SE::LoadInterface* f4SE) override;
        virtual void onGameLoaded() override;
        virtual void onGameSessionLoaded() override;
        virtual void onFrameUpdate() override;

    private:
        // Phase 0: logs the equipped weapon's loaded ammo
        AmmoProbe _ammoProbe;
    };

    // The mod's one instance: constructing it makes it ModBase::get(), which the F4SE exports call
    inline VReload g_vReload;
}
