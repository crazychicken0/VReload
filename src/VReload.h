#pragma once

#include "AmmoProbe.h"
#include "Config.h"
#include "GunTest.h"
#include "HoldSurvey.h"
#include "ManualReload.h"
#include "ReloadLearner.h"
#include "ReloadSpike.h"
#include "core/ModBase.h"
#include "core/game/GameMenusHandler.h"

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
        virtual void onGameSessionUnloading() override;
        virtual void onFrameUpdate() override;

    private:
        void updateFrame();
        void autoLoadLastSave();
        bool _autoLoadDone = false;
        std::chrono::steady_clock::time_point _mainMenuSince;

        // true from a session's load finishing (F4SE PostLoadGame / NewGame) until the next load starts: the player's
        // process data is rebuilt on a loader thread in between, so it is never read then
        bool _sessionReady = false;

        // F4SE's NewGame message comes before the world has loaded, so also wait for the loading screen to close and
        // the game to run a short while after it
        game::GameMenusHandler _menus;
        std::uint32_t _framesSinceLoading = 0;
        static constexpr std::uint32_t SETTLE_FRAMES = 90;
        bool _probeLoggedActive = false;

        void explainModdedGuns();
        std::uint32_t _framesBeforePopup = 0;
        static constexpr std::uint32_t POPUP_FRAMES = 270;

        // Phase 0: logs the equipped weapon's loaded ammo
        AmmoProbe _ammoProbe;
        ReloadSpike _reloadSpike;
        ManualReload _manualReload;
        HoldSurvey _holdSurvey;
        ReloadLearner _learner;
        GunTest _gunTest;
    };

    // The mod's one instance: constructing it makes it ModBase::get(), which the F4SE exports call
    inline VReload g_vReload;
}
