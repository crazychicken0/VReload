#pragma once

#include "Resources.h"
#include "core/common/CommonUtils.h"
#include "core/config/ConfigBase.h"

namespace vreload
{
    /**
     * The mod's config: data/config/VReload.toml, embedded as the default and reloaded live from the user's copy.
     */
    class Config : public ConfigBase
    {
    public:
        Config()
            : ConfigBase(Version::PROJECT, IDR_CONFIG)
        {}

        // the values, read in loadConfigInternal with the same defaults

        // Phase 0: log the equipped weapon's loaded ammo on change, and every interval (0 = only on change)
        bool ammoLogEnabled = true;
        float ammoLogIntervalSec = 1.0f;

    protected:
        virtual void loadConfigInternal(const toml::table& config) override;
    };

    inline Config g_config;
}
