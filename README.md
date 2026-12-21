# VReload

> Manual (physical) reloading for Fallout 4 VR.

**This is a beta.** Every gun reloads by hand, but most of them have only been tried in an empty room, not in a fight. If
something goes wrong, please [open an issue](https://github.com/crazychicken0/VReload/issues) with your `VReload.log`.

Eject the magazine, grab a fresh one from your body, seat it in the gun and rack the action, instead of pressing a
button. See [PLAN.md](PLAN.md) for the design and roadmap.

Guns without a box magazine are worked step by step, as the game's own reload animation does it. The part to take glows,
and an arrow shows which way it goes.

The Lever Action Rifle and the Double-Barrel Shotgun load one round at a time, and the lever is worked by the hand on the
gun while the other holds it. The DLC guns reload by hand too, for those who play with the DLC.

A modded gun's magazine that VReload has no entry for is measured from its mesh, shown in your hand and seated where it
goes in. Sits wrong in your hand? Line it up with the
[VReload Magazine Aligner](https://github.com/crazychicken0/VReload-Magazine-Aligner). Other modded guns: see
[docs/ADDONS.md](docs/ADDONS.md).

Built on the [FO4 Common Framework](https://github.com/ArthurHub/FO4-CommonFramework).

## Requirements

- [Fallout 4 VR](https://store.steampowered.com/app/611660/) 1.2.72
- [Fallout 4 VR Script Extender (F4SEVR)](https://f4se.silverlock.org/)
- [VR Address Library for F4SEVR](https://www.nexusmods.com/fallout4/mods/64879)
- Loose files enabled. VReload ships loose meshes and textures, which Fallout 4 VR ignores unless
  `Documents\My Games\Fallout4VR\Fallout4Custom.ini` has:

  ```ini
  [Archive]
  bInvalidateOlderFiles=1
  sResourceDataDirsFinal=
  ```

  Without it, FRIK (which most VR players run) crashes a new game or a save load at `Fallout4VR.exe+0C9039C`
  ([FRIK #106](https://github.com/rollingrock/Fallout-4-VR-Body/issues/106)).

## With ROCK or Heisenberg

- **[ROCK](https://www.nexusmods.com/fallout4/mods/108881)** (0.91 and 1.0.4 tried): press **A** to release the magazine,
  as ROCK reloads with A and can let go of the gun with the grip. `bRockReloadButton` turns that off.
- **Heisenberg** (0.8.6 tried): the grip releases the magazine, as without it, also with ROCK installed beside it.
  Heisenberg carries its own copy of ROCK, and ROCK's log then reports that some of its hooks could not be installed.
  While a reload has the offhand, or it reaches into the pouch, Heisenberg doesn't let it pick things up, so the grip that
  takes a magazine doesn't also grab what lies near; a hand already holding something gets no magazine.

## Installation (dev builds)

With Mod Organizer 2: set `COPY_PLUGIN_BASE_PATH` in `CMakeUserPresets.json` to an MO2 mod folder (e.g.
`.../mods/VReload`) with `POST_BUILD_COPY_PLUGIN` on. Every build then copies the DLL to `F4SE/Plugins/` and `data/mod/`
beside it. Enable the mod in MO2 and run `f4sevr_loader` from MO2.

The log is `Documents\My Games\Fallout4VR\F4SE\VReload.log`.

## Configuration

Settings live in `Documents\My Games\Fallout4VR\Mods_Config\VReload\VReload.toml`, created on first run. Edits apply
live.

| Key                   | Default | What it does                                                        |
| --------------------- | ------- | ------------------------------------------------------------------- |
| `bManualReload`       | `true`  | Reload by hand; off gives the game's own reload back                |
| `bShowHints`          | `true`  | The part to take glows, and an arrow shows which way it goes        |
| `sHintColor`          | `"green"` | The glow and the arrow: green, blue, amber, red, pink, white or `#RRGGBB` |
| `bManualBolt`         | `true`  | A bolt action's bolt is worked by hand after every shot             |
| `bLoadEachRound`      | `true`  | The double barrel and the lever action take one round at a time     |
| `bMagFlick`           | `true`  | Knock the Handmade Rifle's magazine out with the fresh one          |
| `bCockRevolvers`      | `true`  | A revolver's hammer is cocked by hand: stick back, or fan it with the other hand |
| `bRackWhenEmpty`      | `true`  | A gun reloaded from empty has to be racked                          |
| `bRockReloadButton`   | `true`  | With ROCK installed, A releases the magazine instead of the grip    |
| `fFlickSpeed`         | `400.0` | How hard a flick closes a break action or a cylinder (degrees/s)    |

The file describes the rest.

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
