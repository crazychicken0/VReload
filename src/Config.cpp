#include "Config.h"

namespace
{
    const char* DEFAULT_SECTION = Version::PROJECT.data();
}

namespace vreload
{
    void Config::loadConfigInternal(const toml::table& config)
    {
        // value_or gives the default for a key that is missing or of another type
        ammoLogEnabled = config[DEFAULT_SECTION]["bAmmoLogEnabled"].value_or(true);
        ammoLogIntervalSec = config[DEFAULT_SECTION]["fAmmoLogIntervalSec"].value_or(1.0f);

        logGunState = config[DEFAULT_SECTION]["bLogGunState"].value_or(true);
        vetoVanillaReload = config[DEFAULT_SECTION]["bVetoVanillaReload"].value_or(false);
        emptyMagBinding = getInputBindingValue(config, DEFAULT_SECTION, "kEmptyMagBinding", DEFAULT_EMPTY_MAG_BINDING);
        fillMagBinding = getInputBindingValue(config, DEFAULT_SECTION, "kFillMagBinding", DEFAULT_FILL_MAG_BINDING);
    }
}
