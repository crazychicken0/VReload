# CLAUDE.md

VReload (`VReload`) is a C++23 F4SE plugin for Fallout 4 VR, built on the [FO4 Common Framework](external/FO4-CommonFramework/README.md).

TODO: one paragraph on what the mod does.

## Build and test

Needs `VCPKG_ROOT` set, Visual Studio 2022 or 2026 (x64), CMake 4.2+, and `git submodule update --init --recursive`.

```bash
cmake --preset default                                    # VS 2026; the vs2022 preset for VS 2022
cmake --build --preset release                            # or debug / tracy / package
ctest --test-dir build -C Release --output-on-failure     # the unit tests
```

- **Presets:** `default` is `cmake-dev + vcpkg + windows + vs2026`, and the `release` / `debug` / `tracy` / `package` build presets build it into `build/`. `tracy` is Release with the Tracy profiler client. In-source builds are blocked.
- **Copy to the game:** `CMakeUserPresets.json` (git-ignored, from `CMakeUserPresets.json.template`) defines a `custom` preset whose `POST_BUILD_COPY_PLUGIN` and `COPY_PLUGIN_BASE_PATH` copy the DLL and PDB to `<path>/F4SE/Plugins/` and `data/mod/`'s content to `<path>/` on each build, for each of several `;`-separated paths (the framework's `f4cf_copy_to_game`, `cmake/copy-to-game.cmake`). The data is copied on every build, even when the DLL is up to date, and only the files that changed; a file deleted from `data/mod/` stays in the game folder. `COPY_PLUGIN_CONFIGURATIONS` limits it to some configurations: `all` (default) or a list such as `Release;Tracy`.
- **Packaging** is its own target, `package_mod` (the `package` preset): it builds the plugin if needed and runs `cmake/package.cmake`, which writes a versioned `.zip` of the DLL, the license and `data/mod/` to `build/package/`, the PDB beside it. A non-Release archive has the configuration in its name.
- **CI:** `.github/workflows/build.yml` builds Release and runs the unit tests on each push and pull request to `main`; `maintenance.yml` runs pre-commit there and commits its fixes back (a fork's pull request is only checked).

### Unit tests

Catch2, in two executables set up in [tests/CMakeLists.txt](tests/CMakeLists.txt), where a new test file and the sources it covers are listed ([the framework's guide](external/FO4-CommonFramework/docs/mod-tests.md)). `MOD_BUILD_TESTS` (ON) builds them.

- `tests/<area>/*Tests.cpp`: **plain std** logic, compiled with the sources it covers and no PCH, F4SE or CommonLibF4. The first choice: keep game-independent logic in a plain-std file of its own and test it here.
- `tests/linked/<area>/*Tests.cpp`: code that needs the framework and CommonLibF4, linked with them and the mod's embedded resources. There is no game in the process: a test that calls the game crashes with an access violation, so nodes, forms, the player and OpenVR stay out of reach.
- The mod's name and the folder start each test's CTest name (`VReload: linked: Config: ...`), which the VS Code Testing panel shows as a tree. A test file's name is unique across the folders.

Behavior in the game is tested by hand, in the game.

## Code style

- After editing code, run `pre-commit run --files <changed files>`: clang-format for `src/` and `tests/`, Prettier for JSON outside `data/config/`, and the repo's other checks (`.pre-commit-config.yaml`). After cloning, `pre-commit install` once.
- clang-format (`.clang-format`): 180 columns, 4-space indent, CRLF, `T* p`, indented namespaces, braces on their own line for classes, functions and namespaces.
- camelCase variables and functions, PascalCase types; all project code in `namespace vreload`.
- Log with the framework's `logger::trace/debug/info/warn/error`.
- Widely used includes go in the precompiled header [src/PCH.h](src/PCH.h).

## Architecture

[src/VReload.cpp](src/VReload.cpp) holds the F4SE exports, which forward to the mod class: a `ModBase` subclass (global `g_vReload`) implementing the framework's lifecycle hooks:

- `onModLoaded()`: F4SE load; register Papyrus functions and install hooks.
- `onGameLoaded()`: once, when the game finishes loading.
- `onGameSessionLoaded()`: on a new game and on every save load.
- `onGameSessionUnloading()`: optional, before each new game and save load, while the old world is still there.
- `onFrameUpdate()`: every frame, at the main menu and while a game loads too: it returns early while `game::isPlayerLoaded()` is false.

| Component  | Files                                                 | Responsibility                                                                    |
| ---------- | ----------------------------------------------------- | --------------------------------------------------------------------------------- |
| **VReload**  | [src/VReload.h](src/VReload.h) / [.cpp](src/VReload.cpp)    | The mod class, the F4SE entry points, the head gesture, the devbench tool's description and state |
| **Config** | [src/Config.h](src/Config.h) / [.cpp](src/Config.cpp) | The mod's TOML config through `ConfigBase` (global `g_config`), reloaded live      |
| **ManualReload** | [src/ManualReload.h](src/ManualReload.h) / [.cpp](src/ManualReload.cpp), [src/MagazineSlide.h](src/MagazineSlide.h) / [.cpp](src/MagazineSlide.cpp) | The manual reload: eject, the hip pouch, the mag well and its placement; a magazine slid in along its animation's line (`holds.magazine`), MagazineSlide the plain-std line maths; a fresh magazine flicked into the old one knocks it out (`bMagFlick`, a script's `magFlick`: the Handmade Rifle) |
| **HandPlacement** | [src/HandPlacement.h](src/HandPlacement.h) / [.cpp](src/HandPlacement.cpp), [src/api/FRIKApiV2.h](src/api/FRIKApiV2.h) | Puts the offhand on the part it works (the crank's knob, a magazine on its slide) through FRIK's API v2 (2.3+), the wrist held in the weapon's space; keeps FRIK's two-handed hold off meanwhile. ROCK turns the gun after the arms are solved, so a hand on a pump it holds is placed by the gun as last drawn (`expectedWeapon`); the log says how far off it was drawn at most. `FRIKApiV2.h` is FRIK's, copied verbatim |
| **GunPlacement** | [src/GunPlacement.h](src/GunPlacement.h) / [.cpp](src/GunPlacement.cpp), [src/GripAlign.h](src/GripAlign.h) | `bAlignGuns`: a gun FRIK has no offset for (a modded one, often held by its stock) is moved each frame, after FRIK places it, until the back of its grip lies in the palm, found in its mesh; a gun with no grip of its own, until its trigger is at the finger (the trigger's mesh, else its node). GripAlign is the plain-std rule, its numbers measured on the vanilla guns |
| **TriggerGate** | [src/TriggerGate.h](src/TriggerGate.h) / [.cpp](src/TriggerGate.cpp), [src/TriggerPull.h](src/TriggerPull.h) | `bTriggerPull`: a drawn gun's trigger is suppressed until a full pull, or a part of one with a hair trigger (the instance's `dn_HasReceiver_FastSemiAuto` keyword, AmmoProbe); the empty gun's and the cocked-down revolver's clicks need the same pull. It can't fire sooner than the game's own point, which the log gives at the first shot. TriggerPull is the plain-std hysteresis |
| **RockCompat** | [src/RockCompat.h](src/RockCompat.h) / [.cpp](src/RockCompat.cpp) | Beside ROCK: reserves the offhand through its provider API (majors 1 and 2) while a reload works it or it is at the pouch (with Heisenberg: turns its grabbing off through Heisenberg's API, and a hand holding an object takes no magazine), and makes A, ROCK's reload button, the magazine release (`bRockReloadButton`); beside Heisenberg, which carries its own ROCK, the grip stays the release. With either, HandPlacement draws the hand at the controller during a reload. A hand that holds the gun as a reload or a pump's stroke begins (ROCK tells FRIK; its grip is a toggle by default, so not squeezed) isn't reserved until it lets go or squeezes again: ScriptedReload's `_gunHeld`, its strokes then measured by the controller, as ROCK draws the hand fast to the gun |
| **MagazineVisuals** | [src/MagazineVisuals.h](src/MagazineVisuals.h) / [.cpp](src/MagazineVisuals.cpp) | What the reload looks like: hides the gun's magazine while it's out, a copy in the offhand (as the reload animation holds it, when the script has the hold), copies that fall to the floor; copied without the magazine's own animations, which copying would start (issue 1) |
| **Magazines** | [src/MagazineTable.h](src/MagazineTable.h), [src/MagazineAddons.h](src/MagazineAddons.h) / [.cpp](src/MagazineAddons.cpp), [src/MagazineGuess.h](src/MagazineGuess.h), [src/MeshReader.h](src/MeshReader.h) / [.cpp](src/MeshReader.cpp) | Each magazine's open end, by shape name: the built-in vanilla table and add-on files; one in neither (a modded gun's) measured from its mesh in memory (MeshReader, also ReloadHints' glow; MagazineGuess the plain-std maths), which can also give how the hand holds it (`[Holds]`, read again as they change; written by [VReload Magazine Aligner](https://github.com/crazychicken0/VReload-Magazine-Aligner)) |
| **HoldSurvey** | [src/HoldSurvey.h](src/HoldSurvey.h) / [.cpp](src/HoldSurvey.cpp) | `bRecordHoldsForAllGuns`: gives the player each gun in turn and plays the game's reload, so MagazineVisuals records how its animation holds the magazine |
| **GunTest** | [src/GunTest.h](src/GunTest.h) / [.cpp](src/GunTest.cpp) | `bTestAllGuns` (`bTestModdedGuns`: only the guns mods add): lends the player each gun with ammo to try at their own pace, then puts the inventory back as it was; saving is off meanwhile. A gun that ended the game while it was drawn (a mod's scope that crashes in VR) is kept in `GunTestCrashes.txt` beside the log and skipped |
| **ReloadHints** | [src/ReloadHints.h](src/ReloadHints.h) / [.cpp](src/ReloadHints.cpp), [src/HintColor.h](src/HintColor.h) | `bShowHints`: the part the hand takes next glows (its mesh, read from the engine's copy in memory), and an arrow shows which way it goes once it's held |
| **GameSound** | [src/GameSound.h](src/GameSound.h) / [.cpp](src/GameSound.cpp) | Plays a game sound by its editor ID at a node, as Papyrus's Sound.Play does: the reload animation's own sounds, as each step or the magazine reaches them |
| **ReloadAnimBlock** | [src/ReloadAnimBlock.h](src/ReloadAnimBlock.h) / [.cpp](src/ReloadAnimBlock.cpp) | Drops the player's reload animation events while the manual reload runs, and the bolt animation after a shot (`boltChargeStart`) on a gun whose bolt the hand works |
| **AnimGuard** | [src/AnimGuard.h](src/AnimGuard.h) / [.cpp](src/AnimGuard.cpp) | Replaces the engine function that ended the game when a part of a running gun animation had no blend slots (issue 1) with one that leaves the part out: a second line behind MagazineVisuals' fix |
| **HammerCock** | [src/HammerCock.h](src/HammerCock.h) / [.cpp](src/HammerCock.cpp), [src/HandSlap.h](src/HandSlap.h) | `bCockRevolvers`: after a shot, a single-action revolver (its script's `hammer`) is held until the gun hand's stick is pulled back (`kCockHammerBinding`) or the open offhand swipes the hammer; the stick also does a reload's own hammer step (`isPulledInReload`, the pipe revolver's last); its hammer is shown by a posed copy, as the game's dropped animation can't be played later. HandSlap is the plain-std swipe, also a latch slapped shut (a step's `slap`) |
| **ReloadRecorder** | [src/ReloadRecorder.h](src/ReloadRecorder.h) / [.cpp](src/ReloadRecorder.cpp) | Records the game's reload animation (the gun's parts, the hands, the animation events) to an `.ndjson` per gun, for `tools/reload-anims/` |
| **ReloadLearner** | [src/ReloadLearner.h](src/ReloadLearner.h) / [.cpp](src/ReloadLearner.cpp), [src/ReloadBuilder.h](src/ReloadBuilder.h) / [.cpp](src/ReloadBuilder.cpp) | `bLearnReloads`: a mod's gun with no script has the game's own reload played once at its first magazine release, recorded and made into a script, kept in `My Games\Fallout4VR\VReload`, a folder per gun with its recording and a `README.txt` for fixing one ([src/GunFiles.h](src/GunFiles.h): names, texts, the `fixed` key). A popup explains it once, the first time the mod runs with modded guns (`bModdedGunsExplained`). ReloadBuilder is the plain-std rules (the ammo part's way out and in, rounds shown again and again or a part each and so loaded one at a time, latches and covers, the bolt, a hinge, parts that move together as one step), scored against the shipped scripts; raise its `VERSION` when they change: the scripts learned before are made anew from their recordings at the next start |
| **ReloadScripts** | [src/ReloadScripts.h](src/ReloadScripts.h) / [.cpp](src/ReloadScripts.cpp), [src/ReloadPath.h](src/ReloadPath.h) / [.cpp](src/ReloadPath.cpp) | Loads the per-gun reload scripts (`Data\F4SE\Plugins\VReload\Reloads\*.json`, built by `tools/reload-anims/build_reloads.py`, their `holds` by `hand_holds.py` from the game's first-person animations); ReloadPath is the plain-std path maths |
| **CrankCharge** | [src/CrankCharge.h](src/CrankCharge.h) / [.cpp](src/CrankCharge.cpp) | A hand-cranked gun (the laser musket, its script's `crank`): the crank is live whenever the gun is drawn, each turn a charge, wound like a ratchet; FRIK's two-handed hold is kept off near it |
| **ScriptedReload** | [src/ScriptedReload.h](src/ScriptedReload.h) / [.cpp](src/ScriptedReload.cpp), [src/LeverPush.h](src/LeverPush.h) | The step-by-step reload a script describes: moves, ejects, inserts and loads by hand, the gun's moving parts shown as copies posed from the recording; a bolt action's bolt worked after each shot (ReloadAnimBlock sees its `boltChargeStart`); rounds put in one at a time (`bLoadEachRound`, a step's `each`: the double barrel, the lever action). A lever is worked by the gun hand while the offhand holds the gun (a step's `gunHand`): LeverPush is its plain-std maths, `HandPlacement::holdGunBack` keeps the gun with the offhand |

Headless testing (no headset): [tools/headless/](tools/headless/) switches SteamVR to its null driver, starts the game into the newest save (`bAutoLoadLastSave`) and drives it with devbench; `Start-HeadlessGame.ps1 -Stop` gives the headset back. `Test-ScriptedReload.ps1` drives one gun's reload by VReload's devbench state (`scriptedReload`, `pouchWorld`).

TODO: add a row for each component as the mod grows.

### Add-ons for modded guns

[docs/ADDONS.md](docs/ADDONS.md) tells other agents how to make an add-on for a modded gun (its magazines'
open ends, in `Data\F4SE\Plugins\VReload\Magazines\*.toml`, and its reload step by step, in `Reloads\<mod>\*.json`, found by plugin
and form ID), with [tools/magazines/](tools/magazines/) to measure
meshes. **Keep it current:** a feature that reads per-gun data (a visible magazine, sliding it in, chambering,
per-round loading) adds its format and how to measure it there, in the same change.

### Config

[data/config/VReload.toml](data/config/VReload.toml) is the shipped config. It is embedded in the DLL (resource `IDR_CONFIG`) and written on first run to `%USERPROFILE%\Documents\My Games\Fallout4VR\Mods_Config\VReload\VReload.toml`.

- The main section is `[VReload]`: it must match `NAME` in `CMakeLists.txt`, which the config reads as both the file name and the default section.
- `[Debug]` holds the framework's keys (log level and pattern, flow flags, data dumps, debug draw): [debug-config.md](external/FO4-CommonFramework/docs/debug-config.md).
- To add a value: a member in `Config.h`, a read in `Config::loadConfigInternal()` (`config[SECTION]["key"].value_or(default)`, the default for a key that is missing or of another type), and the key in the shipped file. Write a float with a decimal point (`1.0`), a string in quotes, and a Windows path in single quotes (`'Textures\VReload\icon.dds'`), where a backslash is not an escape.
- The file is watched and reloaded on change, applied at the start of the next frame, and `loadConfigInternal()` only reads values (an override loads on its setter's thread). Anything that calls into the engine goes in a `subscribeForConfigChangedEvent` callback, which runs on the game thread before the next frame, or in `onFrameUpdate()`.
- `[VReload_HeadActivation]` is the head gesture, an activation sphere: `Config` reads it with `loadWandActivationConfig`, and `VReload::onFrameUpdate()` drives it.
- Bump `iVersion` in `[Debug]` when the shipped file changes, so existing users' files are migrated; a value whose type changes is left to `updateConfigToLatestVersionCustom`. Saves go through `saveConfigValue(s)`, which change only the values and keep the file's comments and layout.

### Installer

`data/fomod/` is the FOMOD installer, staged as `fomod/` in the archive by `cmake/package.cmake`; the mod's files stay at the archive's root, so it installs by hand too. An option is a file of `[VReload]` settings in `options/`, which `ModuleConfig.xml` installs to `Data\F4SE\Plugins\VReload\Installer\<group>.toml`. `Config::applyInstallerChoices()` writes them to the player's config when the game loads, once: `sInstallerChoices` remembers what was applied, so later changes by the player stay until they choose differently in the installer. A new top folder in `data/mod/` has to be listed in `ModuleConfig.xml`.

The loading screen tips are a plugin of their own, `data/fomod/tips/VReload Loading Tips.esp`, which the installer adds or leaves out: LSCR records with a random chance to be shown, as the DLCs have, built by [tools/loading-tips/build_tips.py](tools/loading-tips/build_tips.py), where the texts are. VReload.dll knows nothing of it.

### Mod data

`data/mod/` is the mod's game `Data` tree, packaged beside the DLL. `Meshes\VReload\f4cf\` and `Textures\VReload\f4cf\` hold the framework's assets (activation sphere, binding icons, shared VR UI icons): ship them as they came, and copy them again from `external/FO4-CommonFramework/mod-template/` when updating the framework. The mod's own assets go beside them.

`data/mod/ModsConfigFO4/Config/VReload/spec.json` is the mod's page in Mods Config FO4 VR, a config spec of the settings in the TOML. A key added to, renamed in or removed from the TOML changes its row there, with the same default, which pre-commit's `config-spec-check` checks ([the config spec guide](https://github.com/ArthurHub/FO4-Mods-Config/blob/main/docs/for-mod-authors/README.md)).

## Framework

The framework's [CLAUDE.md](external/FO4-CommonFramework/CLAUDE.md) maps its subsystems and lists its traps: most bugs come from running code on the wrong thread (the render, config load, OpenVR and devbench threads) or from a lifetime that ends too soon. Read the matching README, under `external/FO4-CommonFramework/`, before using a subsystem:

| Need                                                         | Read                                                |
| ------------------------------------------------------------ | --------------------------------------------------- |
| Config values, live reload, overrides, migration             | `src/core/config/README.md`                              |
| Controller input, input suppression, haptics                 | `src/vr/input/README.md`                                |
| Rebindable controller bindings                               | `docs/input-binding.md`                             |
| Activation spheres (reach-into-a-zone gestures)              | `docs/activation-spheres.md`, `src/core/game/README.md`  |
| In-world VR UI: panels and buttons from text and images      | `src/vr/vrui/README.md`                                |
| Lines, images and text drawn over the VR view                | `src/core/render/README.md`                              |
| Dear ImGui content on world-space quads, its themed controls | `src/core/imgui/README.md`, `src/core/imgui/controls/README.md` |
| Game state: nodes, skeleton, weapon and menu state, HUD      | `src/core/game/README.md`                                |
| Papyrus: native functions, calling scripts                   | `src/core/game/README.md` (Papyrus)                      |
| Debug draw overlay, the `[Debug]` config keys                | `src/vr/debug/README.md`, `docs/debug-config.md`       |
| Timing a hot path (`F4CF_PERF_SCOPE`), Tracy                 | `src/core/perf/README.md`                                |
| The mod's devbench tool (drive and inspect the running game): keep its description and `state` current as features land | `src/core/devbench/README.md` |
| The mod's page in Mods Config FO4 VR                         | `src/core/modsconfig/README.md`                          |

## License

GPL-3.0-or-later with the Modding Exception (`LICENSE`, `EXCEPTIONS.md`), the framework's terms: the framework and FO4-CommonLib are linked into the DLL. Code or a library added to the mod is under a GPL-compatible license.

## Dependencies

`vcpkg.json` lists them. Its `builtin-baseline` is the framework's, `5cd4931b18d49c77074703cf293a7837ac7506fa`, which CommonLibF4 builds with: keep it, unless CommonLibF4 is verified to build with the new one.
