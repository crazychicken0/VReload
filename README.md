# VReload

> Manual (physical) reloading for Fallout 4 VR.

Eject the magazine, grab a fresh one from your body, seat it in the gun and rack the action, instead of pressing a
button. See [PLAN.md](PLAN.md) for the design and roadmap.

**Status: Phase 0.** The plugin loads and logs the equipped weapon's loaded ammo; it does not change gameplay yet.

Built on the [FO4 Common Framework](https://github.com/ArthurHub/FO4-CommonFramework).

## Requirements

- [Fallout 4 VR](https://store.steampowered.com/app/611660/) 1.2.72
- [Fallout 4 VR Script Extender (F4SEVR)](https://f4se.silverlock.org/)

## Installation (dev builds)

With Mod Organizer 2: set `COPY_PLUGIN_BASE_PATH` in `CMakeUserPresets.json` to an MO2 mod folder (e.g.
`.../mods/VReload`) with `POST_BUILD_COPY_PLUGIN` on. Every build then copies the DLL to `F4SE/Plugins/` and `data/mod/`
beside it. Enable the mod in MO2 and run `f4sevr_loader` from MO2.

**MO2 load-order fix:** MO2 leaves `Fallout4_VR.esm` out of `plugins.txt`, so Fallout 4 VR loads it after every other
plugin, which crashes a new game when any `.esp` is enabled. Add [tools/Launch-FO4VR.ps1](tools/Launch-FO4VR.ps1) as an MO2
executable and launch through it: it puts `*Fallout4_VR.esm` first, then starts `f4sevr_loader.exe`.

The log is `Documents\My Games\Fallout4VR\F4SE\VReload.log`. Phase 0 writes `Equipped:`, `Ammo changed:` and `Tick:`
lines there.

## Configuration

Settings live in `Documents\My Games\Fallout4VR\Mods_Config\VReload\VReload.toml`, created on first run. Edits apply
live.

| Key                   | Default | What it does                                                        |
| --------------------- | ------- | ------------------------------------------------------------------- |
| `bAmmoLogEnabled`     | `true`  | Log the equipped weapon's loaded ammo when it changes               |
| `fAmmoLogIntervalSec` | `1.0`   | Also log every N seconds while a weapon is equipped; 0 = change only |

## Building from source

Needs Visual Studio 2022 or 2026 (x64), CMake 4.2+ (VS 2026 ships one) and `VCPKG_ROOT` set to a vcpkg checkout.

```sh
git clone --recurse-submodules https://github.com/crazychicken0/VReload.git
cd VReload
cmake --preset default                  # VS 2026; the solution is build/VReload.slnx
cmake --build --preset release          # or debug
ctest --test-dir build -C Release       # the unit tests
```

## License

[GPL-3.0-or-later](LICENSE) WITH [Modding Exception AND GPL-3.0 Linking Exception (with Corresponding Source)](EXCEPTIONS.md),
as required by the framework it links. The source must be released along with any binaries.
