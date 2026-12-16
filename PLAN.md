# VReload — Manual Reloading for Fallout 4 VR

Goal: replace the button-press reload in Fallout 4 VR with a physical one. You eject the
magazine, grab a fresh one from your body with your off hand, seat it in the gun, and
rack the action, as in Pavlov, H3VR or Boneworks.

---

## 1. Feasibility summary

**Verdict: doable but hard. Expect several months of part-time work for a solid v1.**
It is achievable because the hard foundations already exist:

| Need | Exists? | Notes |
|---|---|---|
| Native code injection into FO4VR | Yes | F4SE VR (F4SEVR 0.6.x) for runtime 1.2.72 |
| Modern C++ reverse-engineered SDK | Yes | ArthurHub's **FO4-CommonFramework** (formerly F4VRCommonFramework; GPL-3.0 with a modding exception) on **FO4-CommonLib**, the base that recent FRIK builds use |
| Hand/controller tracking, body IK | Yes | **FRIK** (rollingrock / ArthurHub), open source; also owns weapon offsets |
| Physics hands, weapon grips | Yes | **ROCK** (brunocatani, RPS Suite, 2026): HIGGS-style physical hands, grabbing, and weapon grips that follow the animation. GPL, on GitHub. |
| Animated reload hands | Yes | **PAPER** (same author, RPS Suite, 2026): the hands follow the weapon's *vanilla reload animation*, plus bolt/lever cycling and hammer cocking. It exposes reload stages through the "RPS SDK". **It does not do manual reloads: the reload is still button-triggered and animation-driven.** |
| Existing manual-reload mod for VR | **Not released (as of Dec 2026)** | "Virtual Reloads" is referenced as upcoming by Virtual Holsters' changelog and PAPER's page, and PAPER says it will work alongside it. Its author, features and status are unconfirmed. Flat-screen "manual reload" and BCR mods don't apply; BCR is reported not to work in FO4VR. |

### The landscape changes the plan
The user's own mod list already runs FRIK + ROCK + PAPER, which is likely what VReload's
players will run. So:
1. **Integrate, don't compete.** VReload should get hand transforms and grab state from ROCK
   where it's present, and use PAPER's RPS SDK reload stages instead of hooking the same
   things. When it's installed, PAPER animates a *vanilla* reload, but VReload replaces that
   reload, so per-weapon either VReload or PAPER owns the reload. That needs a handshake
   (open question 5).
2. **Watch "Virtual Reloads."** If it ships and does mag-in-hand reloading, VReload's reason
   to exist narrows to what it doesn't cover. Check its status before Phase 2. Until then,
   Phases 0–1 (ammo control) are useful either way.
3. **Read ROCK's and PAPER's source** (GPL, brunocatani on GitHub) before writing hand or
   grab code. They've already solved hand-node access on top of FRIK.

### Why it's hard
1. **The engine has no "magazine" object.** The ammo in a weapon is just a counter on the
   equipped-weapon instance data. We'll fake everything physical: the mag in your hand is a
   cloned mesh, and "inserting" it means writing the counter.
2. **VR-specific reverse engineering.** FO4VR (1.2.72) is a different binary from flat FO4.
   Addresses for the reload path, the ammo counter and input handling must be found or
   confirmed for the VR build. CommonLibF4-VR covers some of this, not all.
3. **Papyrus can't do it.** Papyrus can't read the magazine count, and reload events fire
   too late (Nexus forum thread, see Sources). This must be an F4SE C++ plugin.
4. **Weapon variety.** There are box mags, energy cells, shotgun tubes, break-actions,
   revolvers, the laser musket's crank, fusion-core miniguns, the Fat Man, and hundreds of
   modded guns with arbitrary meshes. A system that works for every weapon is out of reach.
   We support the archetypes and let everything else fall back to the vanilla reload.
5. **FRIK coexistence.** Nearly every FO4VR player runs FRIK. We must not fight it over hand
   or weapon transforms, and ideally we integrate with it.

### Why it's tractable
- We never need new animations: skip the reload animation entirely and set ammo directly.
- Magazine meshes are usually already a separate node on modular weapons (an OMOD at a mag
  attach point). We can find that node in the weapon's 3D, hide it on eject, and clone it
  into the off hand. That gives correct visuals for vanilla *and* most modded guns with no
  per-weapon art.
- Hand positions come straight from the VR node tree (or the FRIK API). Collision is a
  simple distance/cone test, not physics.

---

## 2. Design (v1 player experience)

1. **Eject:** press a configurable button on the weapon hand (default: the vanilla reload
   input, which we intercept). The mag node hides, a dropped-mag mesh falls (cosmetic,
   optional), and the counter is saved to an "unseated" state, so the gun can't fire.
   Optional "realism" setting: rounds left in the ejected mag are lost (as in Tarkov). The
   default keeps them.
2. **Grab:** move the off hand to a configurable **ammo pouch zone** (default: off-side hip
   or chest) and squeeze grip. A clone of this weapon's mag appears in the hand. If there's
   no ammo in your inventory, you get a haptic "empty" buzz and no mag.
3. **Insert:** bring the mag to the **mag well**: the attach-point position on the weapon,
   within a tolerance radius and an alignment cone. It snaps in with a haptic click and a
   sound. The counter becomes `min(capacity, inventory ammo)`.
4. **Chamber:** if the gun was run dry, grab and pull the **charging handle / slide zone**,
   or press a "slide release" button. Optional setting; it can be turned off for casual play.
5. **Fallback:** weapons we can't classify, or that have no mag node, use the vanilla reload,
   unchanged.

All zones, radii, buttons and toggles live in `VReload.ini`. Per-weapon overrides go in
`Data/F4SE/Plugins/VReload/weapons/*.json`, keyed by form ID or editor ID, in the same
spirit as FRIK's offset files.

---

## 3. Technical architecture

```
VReload.dll  (F4SE VR plugin, C++23, CommonLibF4-VR / F4VRCommonFramework)
├── Input        – hook VR controller input; swallow vanilla reload when the weapon is managed
├── WeaponState  – per-equipped-weapon state machine:
│                  Seated → Ejected → MagInHand → Seated(+unchambered) → Ready
├── AmmoBridge   – read/write the loaded-ammo counter and capacity; inventory ammo count;
│                  block firing while there's no mag (zero the counter, restore on seat)
├── MeshTools    – find the mag node in the weapon NiNode tree, hide/show, clone to a hand node
├── Zones        – pouch / mag-well / charging-handle volumes in weapon or body space
├── Haptics+SFX  – OpenVR haptic pulses; play vanilla mag-out/mag-in sound descriptors
├── FrikBridge   – optional: get hand transforms / offsets from the FRIK API if present
└── Config       – INI + per-weapon JSON; hot reload for tuning in-headset
```

### Key engine touchpoints (to confirm on the 1.2.72 binary)
- Equipped weapon instance data / ammo counter (`EquippedWeaponData` / `BGSObjectInstance`
  `ammoCount`) and `TESObjectWEAP` capacity (`InstanceData::ammoCapacity`).
- Player reload request path (the function the reload input / `Actor::Reload` lands in), so
  we can block it per weapon.
- Weapon fire path, or the animation graph event `weaponFire`, to see shots and to enforce
  "no mag, can't fire".
- First-person weapon 3D root, and the VR wand/hand nodes (`PrimaryWandNode`,
  `SecondaryWandNode` or equivalents) in the player's VR node tree.
- OpenVR input: F4SEVR exposes a controller-state callback, which we use for buttons and
  haptics.

---

## 4. Phased plan

### Phase 0 — Toolchain and "hello world" (1–2 weeks)
- [x] Set up the dev install: FO4VR 1.2.72 + F4SEVR, and an MO2 profile with VR Address
      Library, FRIK 0.79.1, ROCK 0.91 and PAPER 1.1. VReload is installed as its own MO2 mod,
      and builds copy into it (`CMakeUserPresets.json`).
- [x] Repo scaffold: CMake + vcpkg, with ArthurHub's FO4-CommonFramework (the renamed
      F4VRCommonFramework; it brings FO4-CommonLib) as a submodule, from its `mod-template`.
      The template's license is GPL-3.0-or-later.
- [x] A plugin that logs to `My Games/Fallout4VR/F4SE/VReload.log` the equipped weapon,
      its ammo type, and loaded/capacity, on change and every `fAmmoLogIntervalSec`. It reads
      only struct fields (`EquippedWeaponData::ammoCount`, `InstanceData::ammoCapacity`) and
      calls no game function, so it touches no unverified VR address. The DLL builds and its
      unit tests pass. **Not yet run in game.**
- [ ] Inventory ammo count: `TESObjectREFR::GetInventoryObjectCount` has no `// VR:`
      marker in FO4-CommonLib, so verify it on VR before calling it.
- [ ] Debug workflow: attach a debugger to `Fallout4VR.exe`. Use x64dbg + ReClass/IDA or
      Ghidra for RE.

**Exit criterion:** the log shows the live ammo count changing as you shoot.

### Phase 1 — Ammo control spike (1–2 weeks) — *the go/no-go gate*
- [ ] Write the ammo counter from the plugin (a debug hotkey fills or empties the mag).
- [ ] Block the vanilla reload for the equipped weapon and confirm nothing desyncs: the HUD
      ammo display, the inventory count, save/load, weapon swap.
- [ ] Confirm "counter = 0, can't fire" works without the game auto-reloading. Some paths,
      such as VATS and auto-reload on empty, may need extra hooks. The flat-screen
      "auto-reload disabler" F4SE plugin is prior art.

**Exit criterion:** we can fully control loaded ammo with the vanilla reload suppressed and
no side effects. If this fails, re-scope to "faster/gesture-triggered vanilla reload".

### Phase 2 — Hands and zones (2–3 weeks)
- [ ] Get hand transforms (VR wand nodes; through FRIK if loaded).
- [ ] Debug-draw the zones: a small mesh or particle at the pouch and mag-well positions.
- [ ] Read buttons and send haptics through F4SEVR's OpenVR hooks.
- [ ] Gesture: grip in the pouch zone gives "has mag". Proximity to the mag well within the
      cone gives "seated" and fills the counter.

**Exit criterion:** an invisible-mag reload works end to end on the 10mm pistol.

### Phase 3 — Visuals (2–4 weeks)
- [ ] Find the magazine node on vanilla weapons. Look for the mag OMOD attach point
      (`ap_gun_Mag`-style) and node-name heuristics (`*Mag*`, `*Clip*`, `*Cell*`).
- [ ] Hide/show the node on eject/seat; clone it onto the off-hand node with a per-weapon
      grip offset.
- [ ] Cosmetic dropped mag (a havok-enabled clone that despawns after N seconds), optional.
- [ ] Sounds: reuse each weapon's own reload sound pieces where we can, or ship generic
      mag-in/mag-out SFX.

**Exit criterion:** visually convincing reloads on all vanilla box-mag guns.

### Phase 4 — Weapon archetypes (3–6 weeks, incremental)
Ship in this order and keep the vanilla fallback for anything not yet done:
1. Box magazine: pistols, SMG, assault rifle, combat rifle, Handmade, Radium.
2. Energy cell: laser and plasma guns (same flow, different mesh).
3. Bolt / charging handle chambering step (all of the above).
4. Revolvers and break-actions: open the action with a flick, then insert rounds
   one at a time from the pouch.
5. Tube-fed and single-loading: Combat Shotgun (drum, treated as a box), Hunting Rifle,
   Pipe guns. Insert one round per pouch grab.
6. Special cases, deferred or vanilla: Laser Musket crank (a crank gesture would be fun),
   Minigun/Gatling, Flamer, Fat Man, Missile Launcher, Junk Jet, Syringer, Cryolator.

### Phase 5 — Modded weapons and polish (ongoing)
- [ ] Per-weapon JSON overrides (mag node name, mag-well offset, archetype) plus an
      in-game "calibrate" mode, as with FRIK's weapon repositioning, that writes the JSON for you.
- [ ] Community patch packs for popular gun mods.
- [ ] MCM (if MCM works in VR for the target setup) or INI-only settings.
- [ ] Compatibility pass: FRIK, Virtual Holsters, Better Scopes VR, VR Weapon Overhaul,
      FO4VR MTO, Tactical Reload style mods (these probably conflict and are best
      disabled for managed weapons).

### Phase 6 — Release
- [ ] Nexus page, FOMOD installer, requirements list, known-issues list.
- [ ] Beta with a handful of FO4VR players (r/Fallout_VR, the FO4VR modding Discords).

---

## 5. Risks and mitigations

| Risk | Impact | Mitigation |
|---|---|---|
| Ammo/reload addresses missing for the VR binary | Blocks Phase 1 | Use Address Library VR plus CommonLibF4-VR. Find them ourselves with IDA/Ghidra by diffing against flat FO4 1.10.163, where the symbols are better known. Budget RE time. |
| The game re-triggers reload on empty (auto-reload, VATS) | Desync, double reloads | Hook every reload entry point, not only the input. Phase 1 gate. |
| Mag node can't be found on many modded meshes | Invisible mags | Fall back to a generic mag mesh per ammo type, plus the JSON override and calibrate mode. |
| FRIK changes break the hand-node assumptions | Crash or misplaced zones | Prefer the FRIK API. Read nodes defensively; version-check FRIK at load. |
| Save-game corruption | Players stuck | Never persist custom data in the save for v1. Hold state in memory only and restore a sane counter on load. |
| Performance | Stutter in VR | All work runs per frame on one weapon. Avoid allocations in the hot path. |

---

## 6. Open questions to answer early
1. Use F4VRCommonFramework directly, or bare CommonLibF4-VR? (Lean towards the framework:
   it's MIT-licensed, maintained by a FRIK maintainer, and already solves VR node access.)
2. Does FRIK expose an inter-plugin API for hand and weapon transforms in its current release?
3. Where should the reload input be swallowed: the OpenVR layer or the game's input handler?
4. Should leftover rounds in ejected mags be tracked per mag, as a "mag inventory"? That
   would be a v2 feature and needs save persistence.
5. How do VReload and PAPER agree on who owns a weapon's reload? Options: VReload suppresses
   the vanilla reload, so PAPER never sees one; or VReload talks to PAPER through the RPS SDK.
   Ask the RPS Suite author (Discord) whether a "reload owned by another mod" hook exists or
   is planned.
6. What is "Virtual Reloads" (author, scope, release date)? Ask in the FO4VR modding Discords.

---

## Sources
- ROCK and PAPER: Nexus mods 108881 and 108883; source at https://github.com/brunocatani
- "Virtual Reloads": mentioned in Virtual Holsters' changelog and on PAPER's Nexus page
- FO4-CommonFramework: https://github.com/ArthurHub/FO4-CommonFramework
- FRIK source: https://github.com/rollingrock/Fallout-4-VR-Body
- F4VRCommonFramework: https://github.com/ArthurHub/F4VRCommonFramework
- CommonLibVR (lfrazer): https://github.com/lfrazer/CommonLibVR
- Papyrus can't read the magazine count; reload-event timing: https://forums.nexusmods.com/topic/9337363-is-there-a-way-to-detect-when-the-player-has-started-reloading
- Flat-screen manual reload mod: https://www.nexusmods.com/fallout4/mods/31933
- BCR reported not working in FO4VR: https://www.nexusmods.com/fallout4/mods/22896/?tab=posts
- Auto-reload disabler (F4SE prior art): https://www.nexusmods.com/fallout4/mods/75162
- FO4VR modlist reference: https://github.com/FWDekker/fo4vr-modlist/
- FO4VR Modern Tactical Overhaul: https://github.com/hitmantb/fo4vrmto
