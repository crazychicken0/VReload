# VReload add-ons for modded guns

How to make a small add-on that lets VReload's manual reload work well with a modded gun. Written for agents (and
people) making one. Keep this file current: each VReload feature that reads per-gun data adds its section here.

## What VReload does, and what it needs from a gun

VReload replaces the game's reload in Fallout 4 VR with a hands-on one:

1. **Eject:** the game's reload button drops the magazine (the gun empties, and its rounds go back to the ammo carried).
2. **Grab:** the offhand squeezes grip at the hip pouch to take a magazine.
3. **Insert:** the offhand brings it to the **mag well**, a zone on the gun, and the magazine seats.

A gun that isn't loaded that way (a shotgun, a revolver, an energy gun) can have its **whole reload step by step** from an
add-on: see [Making one for a modded gun](#making-one-for-a-modded-gun).

For a gun with a magazine, the only data VReload needs is **where the mag well is**: the open end of the magazine, where the hand
holding it meets the gun. VReload finds it, in order:

1. A well the player set by hand for that gun (`kMagWellSetBinding`, saved in the user's config). An add-on never ships
   these: they are keyed by form ID, which depends on the load order.
2. **An add-on magazine file** (this guide), by the magazine's shape name.
3. VReload's built-in table of vanilla magazines (`src/MagazineTable.h`), by shape name.
4. **Measured from its mesh**, while the game has the gun drawn: the magazine's largest shape under the first of those
   nodes that has one (and what lies by it, not a round by its name), its end farthest below the gun, or out to the
   side for one that lies across it. Within about 2 units of the hand-measured ends for the vanilla magazines; the log
   says "measured from its mesh". Not for a gun with a step-by-step reload script that lacks `magazineReload` (below),
   whose ammo isn't a magazine.
5. A guess: below the magazine's mount node, or under the weapon. The log says so.

A magazine is found by its **shape's name** in the gun's first-person mesh, under the gun's `P-Mag`, `WeaponMagazine`
or `CON_Magazine` node. The name doesn't depend on the load order, so one add-on file works for every player.

## The add-on file

One TOML file per add-on, at:

```
Data\F4SE\Plugins\VReload\Magazines\<YourModName>.toml
```

```toml
# VReload magazines for <Your Mod> (<link>)
[Magazines]
MyRifleMagSmall = [0.05, -0.67, -1.80]
MyRifleMagLarge = [0.06, 0.48, -11.60]
"Shape Name With Spaces" = [0.0, 0.0, -6.0]
```

- **Key:** the magazine shape's name as the mesh has it, without the `:0` suffix the game adds. Case doesn't matter. Quote
  it if it has anything but letters, digits, `_` and `-`.
- **Value:** `[x, y, z]`, the magazine's open end in that **shape's own frame** (its vertex coordinates), in game units
  (one is about 1.4 cm). VReload turns it into the world point through the shape's transform in game, so it holds on
  any receiver the magazine fits.
- Files load when the game finishes loading, and again when one has changed, in file-name order; a later file wins a shape two files give, and
  any file wins over the built-in table. `VReload.log` (`Documents\My Games\Fallout4VR\F4SE\`) lists each file and how
  many magazines it gave, or why it was skipped.

Package it as a mod with just that file (`Data\F4SE\Plugins\VReload\Magazines\...`), so it installs with any mod manager.

## Measuring a gun's magazines

`tools/magazines/measure.py` reads meshes (from a `.ba2`, a folder of loose `.nif` files, or `.nif` files) and prints
the `[Magazines]` table. It needs Python 3 with NumPy.

```powershell
# a mod's archive: its first-person magazines (paths with "mag" and "_1.nif", the default filters)
python -I tools\magazines\measure.py "<Data>\MyGunMod - Main.ba2"

# loose meshes, other filters (each --filter must be in the path)
python -I tools\magazines\measure.py "<mod folder>\Meshes\Weapons\MyGun" --filter mag --filter .nif

# one mesh, whatever its name
python -I tools\magazines\measure.py "<mod folder>\Meshes\Weapons\MyGun\Clip_1.nif"
```

Measure the **first-person** meshes (`*_1.nif` in vanilla, often the same in mods): VR shows those, and their shapes can
be named differently from the world meshes (the vanilla pipe gun's magazine is `PipeRifle45Mag001` in the world mesh
and `PipeRifle45MagSmall` in the first-person one).

Each line's comment says how the end was found:

- `rounds`: the magazine has round or casing shapes at its top (the feed lips): the end away from them. Reliable.
- `size variants`: two magazines in one folder share their top: the end only the longer reaches. Reliable.
- `below`: neither: the lowest end of the shape. **Check it in game.**

Find which shape a gun uses in game: draw it with VReload installed, and `VReload.log` names the magazine node and lists
its shapes (`magazine at its mesh's 'P-Mag' node ... The magazine's mesh:`), or says the well came from a table
(`mag well at the open end of its magazine '<shape>'`).

The reader handles Fallout 4's own NIF format (version 20.2.0.7, BS version 130: `BSTriShape`, `BSSubIndexTriShape`,
`NiNode`). A mesh it can't read is listed as unreadable on stderr; measure that one by hand (below).

## Letting an AI agent do the tedious part

Measuring a big weapon pack (finding its first-person magazine meshes, running the tool, checking the `below` lines,
writing the file) is repetitive work an AI coding agent can do for you. Codex, Freebuff and Antigravity all have free
plans with enough credits for an add-on or two; any agent that can read local files and run Python works. Plans and
limits change, so check each one's current terms.

The agent needs to run on your PC, with access to:

- **This repository** (clone it), for this guide and `tools/magazines/`. Python 3 with NumPy installed.
- **The gun mod's meshes:** its `.ba2` archive in the game's `Data` folder (`<game>\Data\<ModName> - Main.ba2`), or, under
  Mod Organizer 2, its folder (`%LOCALAPPDATA%\ModOrganizer\Fallout 4 VR\mods\<ModName>\`), where loose meshes are under
  `Meshes\Weapons\...`. The agent only reads them; nothing in them needs changing.
- **Optionally `VReload.log`** (`Documents\My Games\Fallout4VR\F4SE\VReload.log`) after drawing each gun in game once, which
  names the magazine shapes the game really uses.

Open the agent in the repository folder and give it something like:

> Read docs/ADDONS.md. Make a VReload magazine add-on for the gun mod whose meshes are in `<path to the .ba2 or mod
> folder>`. Find its first-person magazine meshes, run tools/magazines/measure.py on them, and write
> `Data\F4SE\Plugins\VReload\Magazines\<ModName>.toml` in a new folder `addons\<ModName>\` of this repository. For each
> `below` line, open the mesh with tools/magazines/nif.py and check which end is the open one; say which you changed and
> why. `<optional: path to VReload.log>` names the shapes the game uses in first person: make sure each is in the file.
> Don't change anything outside `addons\<ModName>\`.

Then check its file in game (below) before you share it. An agent can't see the game, so the in-game check is yours.

## Checking in game

1. Install VReload and the add-on, start the game, and draw the gun.
2. Eject (the reload button), take a magazine at the hip pouch, and look at the mag well sphere: it should sit at the
   magazine's open end, just under or beside the gun where the magazine goes in.
3. `VReload.log` says where the well came from for that gun.

If it's wrong, or the reader can't read the mesh, set it by hand in game: hold the magazine where it goes in and press
**Set mag well here** (`kMagWellSetBinding`, the offhand thumbstick by default). The log then prints the spot in the
gun's space (`set by hand at [x, y, z] (weapon space)`); that is in the weapon node's frame, not the shape's, so it
doesn't go in an add-on file as is. To turn it into a shape point, measure the shape in a NIF editor (NifSkope): the
open end's vertex coordinates on the magazine shape are the value.

## The visible magazine

A magazine VReload knows (an add-on's or the built-in table's) is also **shown**: the gun's own magazine mesh is
hidden while it's out of the gun, a copy of it falls out on an eject and lies on the floor a while, and a copy is held
in the offhand from the pouch to the well. The same entry does it: no extra data. VReload shows and hides everything
under the mount node's child that holds the measured shape, so a magazine whose rounds are a shape of their own goes
with them. Where the shapes hang from the mount itself (the pipe guns' `P-Mag` holds the magazine, a casing and a
bullet), the whole mount is the magazine, if everything else under it is named as a round (`bullet`, `casing`,
`round`, `shell`, `cartridge`, `ammo`): name a magazine's round shapes so. The copy in hand, a full magazine, shows its
rounds even where the game hides them on the empty gun. A magazine in no table, measured from its mesh (above), is shown
the same way, in the palm unless the gun's script has a hold that fits it; an add-on entry still places its well better.

A skinned magazine mesh (one bound to bones) isn't copied, and the log says so; the gun's magazine is still hidden.

### How the magazine is held

VReload uses the first of these that a magazine has:

1. An add-on's **`[Holds]`** entry, set by hand for that magazine.
2. Its gun's reload script's magazine hold (`holds.magazine`, below): as the game's first-person reload animation
   holds it. See [Hand holds](#hand-holds-holds).
3. The older recorded hold, at the end of this section.

A mod that replaces a gun's mesh and keeps the vanilla animations gets the vanilla hold, which is for another magazine:
if it sits wrong in the hand, give it a `[Holds]` entry. The easy way is
[VReload Magazine Aligner](https://github.com/crazychicken0/VReload-Magazine-Aligner), a page that shows the magazine in
the hand in 3D, lets you drag it into place and writes the add-on (the open end too):

```toml
[Holds]
MyRifleMag = { position = [8.344, -5.813, 2.897], rotation = [[0.315, 0.0039, -0.9491], [0.9434, -0.1108, 0.3127], [-0.104, -0.9938, -0.0386]] }
```

- **Key:** the magazine's main shape, as in `[Magazines]`, in the same file. The shape needs a `[Magazines]` entry too,
  from this add-on or the built-in table, or VReload doesn't show the magazine at all.
- **`position`:** the shape's origin in the space of the left wrist bone (`LArm_Hand`), in game units.
- **`rotation`:** three rows, where the shape's x, y and z axes point in the wrist's space. It has to be a plain turn (no
  mirror, no scale), or the entry is skipped and the log says so.
- It is the left hand's, so it isn't used in left-handed mode.
- The files are read again each time a magazine is taken from the pouch, so a hold can be tuned with the game running.
  VReload's devbench state (`magazineInHand`) gives the hold of the magazine in hand in the same numbers.

`[Holds]` needs a VReload newer than 0.3.0.

#### The recorded hold

Note: FO4VR doesn't animate the hands in its reload (the hand bones stay still while the gun's parts move), so a hold
recorded this way is only where the hand happens to be; it is kept for guns whose animation does move the hand.

The copy in the offhand is held as the gun's own reload animation holds it: VReload records it from the game. Turn
`bManualReload` off, draw the gun, and reload it once the game's way. While the animation moves the magazine with the
first-person skeleton's offhand bone (`LArm_Hand`), VReload takes the magazine in that bone's space, and when the gun
refills it writes a line under `[VReload_MagHolds]` in the user's `VReload.toml`, keyed by the magazine's shape name
(without the `:n`): `"x, y, z"` and the rotation's 9 numbers, column by column. The log says
`recorded how the game's reload holds the magazine`, or why it couldn't (the animation never held it still in the
hand). Turn `bManualReload` back on.

`bRecordHoldsForAllGuns = true` does it for every gun at once, unattended: VReload gives the player each playable gun
that takes ammo in turn (the game's and every plugin's), empties it, plays the game's reload (`PlayIdleAction` with
`ActionReload`), records the hold, takes the gun back, and at the end gives back the player's weapon and turns the
setting off. A magazine that already has a hold is skipped. Each gun is tried with its default parts, so a magazine
only a mod of the gun fits (a large magazine) isn't recorded that way: equip it and reload it by hand. A modded gun with its own reload animation records the same way: put its line in
the add-on's notes, or ship it for players to paste. A magazine with no hold is held in the palm, turned with the
controller.

## Step-by-step reloads: reload scripts

A gun with a **reload script** reloads step by step, as the game's own reload animation does it (`bScriptedReloads`,
on by default): the magazine release starts it, and the offhand does each step. VReload ships scripts for the
vanilla and DLC guns, built from recordings of their animations, in `Data\F4SE\Plugins\VReload\Reloads\`, one file a
gun, `<form ID>_<name>.json`, keyed by the form ID inside. A gun whose magazine VReload knows keeps the magazine
reload unless `bScriptedReloadsForMagazines` is on.

Each step moves one part of the gun (its `driver`, a node of the weapon's mesh) along the path the animation moves
it along:

- `move`: the offhand squeezes grip at the part (a lever, a cover, a bolt, the barrels, a cylinder) and moves it along
  its path; the step is done at the path's end. A move shorter than 1.5 units (a latch) plays by itself once taken.
  A move marked `"closes": true` (it brings its part back to rest: the barrels up, a cylinder in) is also done by
  flicking the gun (`fFlickSpeed`). A move marked `"opens": true` (the move just before a load, that isn't a bolt:
  a break action's barrels, a cylinder) falls open by itself, and the round meshes in the gun's parts (by name:
  shell, case, casing, cartridge, bullet) are thrown out, hidden until the load.
- `eject`: the ammo part (a cell, a canister) slides out and falls, by itself.
- `insert`: the offhand takes ammo from the pouch, brings it to the start of the path's last 10 units (the port), and
  pushes it in along them. A step with no `driver` and a one-point path is a **load**: loose rounds (shells, a
  revolver's rounds) put in at that point, the chamber. With `"each": true` they go in **one at a time**
  (`bLoadEachRound`), each counted as it goes in: see below.

While a reload runs, every moving part of the gun is shown as the animation has it at the moment the steps have
reached, so a part that moves with another one (a cover opening as the cell comes out) moves too. The gun fills when
the last step is done; with a round left in the chamber, a bolt or charging handle step after the insert is skipped.

A load with `"each": true` takes one round from the pouch at a time, and `"round"` names the mesh on the gun that is one
round (`"ShotgunShellR"`, without a `:n`), which is shown in the hand. With a move marked `"opens": true` before it (a double barrel),
the gun opens on the magazine release, throws out only the rounds that were fired, and is closed with any number in, by
the next move or a flick. As the script's **first** step it is a loading gate (a lever action): a round is taken from the
pouch at any time with no release, and the gun can be fired meanwhile unless it was empty, when the moves after the load
(the lever) come first, as soon as the player works them. Moves of the bolt or pump that open and shut before it, with a load without `each` between them,
are an empty gun's: one round straight into the chamber, then the gate; with rounds left they are skipped. A gun that holds more than 10 takes a tenth at a time.

A magazine gun keeps its magazine reload, but when it was fired dry, the magazine seated leaves it empty until the
first `WeaponBolt` move after its script's last insert (the charging handle, the slide, the bolt) is worked.

When that move only closes the bolt (`"closes": true`, a pistol's slide), the slide is shown locked back from the last
shot until it's worked, as the script's `WeaponBolt` part is at the move's `t0`. A gun whose bolt rests forward when
it's empty (a rifle, a submachine gun) needs the move that pulls it back first, then the one that closes it.

A closing move with `"springs": true` (a slide, a charging handle) is done by letting the part go: its spring takes it
home. With no `WeaponBolt` move before it, the slide is locked back, and the hand pulls it back a little first to free it.

A closing move with `"slap": true` (a laser rifle's latch) is also done by the open offhand hitting the part the way it
goes, with no grip.

A single-action revolver's script names the part that is its hammer, beside its `steps`: `"hammer": "WeaponExtra1"`, and
`"hammerSound"`, the sound (by editor ID) it cocks with. After a shot the gun is then held until the player cocks it
(`bCockRevolvers`). Where the hammer is cocked and where a shot drops it come from a `move` of that part that pulls it back
(its start and its end); steps without one need `"hammerTimes": [cocked, dropped]`, the times in the part's `keys` it is
at each. Without either the hammer isn't shown and can't be fanned. The part's `point` is the spur. The gun needs a bolt
animation after each shot, as the .44 has.

A magazine gun's script has `"magazineReload": true` beside its `steps`: it keeps the magazine reload, and a mod's
magazine in its place (a replacer's, under the same form ID) is measured from its mesh, not taken for a step-by-step
reload. Set it in a modded gun's script whose ammo is a detachable magazine.

A gun whose magazine rocks in, as an AK's does, can have `"magFlick": true` beside its `steps`: with the old magazine
still in and some rounds fired, the player can take a fresh one from the pouch and flick it forward into the old one to
knock it out (`bMagFlick`). It needs a magazine VReload knows.

Mark what drops out by itself as an `eject` and what comes from the pouch as an `insert`, not as moves: a move is
something the hand takes hold of. `build_reloads.py` tells them apart by the part's name (`WeaponMagazine`); the vanilla
guns it can't tell right are set by recipes in `tools/reload-anims/tune_reloads.py`, run after it, which is the place to
look for an example (a latch that only turns, a cell under another name, parts of another receiver to leave out).

While a move waits, its part's mesh glows, with a ring at the part's `point`, and once it's held an arrow follows the
step's `path` (`bShowHints`): in the game, the ring off the part means its `point` is wrong.

A **bolt action** (a gun whose shot sends the player's animation graph `boltChargeStart`: the Hunting Rifle, the pipe
bolt-action) has its bolt worked after every shot: each of its script's `WeaponBolt` moves in order, its other steps
skipped, while the trigger is held back from the game; the gun keeps its rounds. The last round fired leaves it to the
reload's own bolt steps. On a gun reloaded step by step, the magazine release during the cycle starts the reload
instead.

A gun whose bolt is worked by another part (a lever action's lever) has `"cycles": true` on that part's moves: they count
as its bolt's. The gun still has to send `boltChargeStart` after a shot.

With `"gunHand": true` as well, the hand on the gun works the part, as a lever action's is: with the offhand holding the
gun ahead of it, the gun hand pushes forward to do the first move and pulls back to do the one marked `"closes": true`
(about 8 cm each), while the gun stays with the offhand. With no offhand on the gun, a flick of it does both.

A turning bolt is taken by its handle's knob, not the middle of its bounds (which `build_reloads.py` takes, a hand's
length in front of the handle): `tools/reload-anims/bolt_handles.py <script filter> <mesh>` measures the knob from the
mesh holding the `WeaponBolt` node (the bolt's vertices farthest from the axis it turns about), writes it as the bolt's
`point`, and redraws the script's bolt steps along it. Its docstring lists the meshes measured for the vanilla guns.
Run it after `build_reloads.py`, for a bolt action of a modded gun too.

### The format

```json
{
  "gun": "Laser", "formId": "0009983B", "ammo": "Fusion Cell", "capacity": 30, "magazine": "",
  "start": 0.41, "stop": 3.47,
  "steps": [
    { "kind": "move", "driver": "WeaponOptics2", "t0": 0.98, "t1": 1.11, "path": [[0, 17.7, 4.7], [0, 14.5, 4.7]],
      "sounds": [{ "at": 0.0, "sound": "WPNRifleLaserReloadBoltOpen" }] }
  ],
  "parts": { "WeaponOptics2": { "point": [0, 0, 0], "keys": [[0.98, 0, 17.7, 4.7, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0]] } }
}
```

- A step's `t0`/`t1` are its span in the animation, in seconds, and its `path` the points the driver's grab point
  passes through, one a frame, in the weapon's space (the `Weapon` node's: x right, y forward, z up, game units).
- `parts` hold each moving part's pose through the animation: `point` is where it's grabbed, in its own space, and
  each key is `[time, x, y, z, the rotation's 9 numbers row by row, hidden (0/1)]`, in the weapon's space.
- `sounds` are the game's sound events in the step, by editor ID, at their place in it (0 to 1), played as the part gets there.

### Hand holds (`holds`)

`holds` says how the game's **first-person** reload animation (the `.hkx` in the game's archive, which, unlike the
recording, moves the hands) holds the gun's parts with the left hand. All in the weapon's space; a rotation is 3 rows
of 3 numbers as the game stores a matrix (transposed: a point turns by the rows' transpose); "the wrist" is the
`LArm_Hand` bone.

```json
"holds": {
  "animation": "LaserPistol/WPNReload.hkx", "matchError": 0.55,
  "magazine": {
    "seatAt": 1.9,
    "slide": { "rest": [-1.781, 6.779, 4.301], "out": [-0.6235, -0.5155, -0.5878], "length": 10.71, "offLine": 3.82 },
    "inWrist": { "translate": [8.344, -5.813, 2.897],
                 "rotate": [[0.315, 0.9434, -0.104], [0.0039, -0.1108, -0.9938], [-0.9491, 0.3127, -0.0386]] },
    "wristDistance": 10.57
  }
}
```

The laser musket's has a `crank` instead: `{ "from": 0.35, "to": 1.133, "wristFromGrip": [-6.641, -3.66, -2.062],
"wristRotation": [[0.3137, 0.9462, -0.0795], [-0.0902, 0.1131, 0.9895], [0.9452, -0.3032, 0.1209]], "spread": 11.08 }`.
`animation` is the matched animation, under `Meshes\Actors\Character\_1stPerson\Animations\`, and `matchError` how
far its gun parts are from the recording's (units, plus degrees / 10); `from`/`to`, `seatAt`, `spread` and
`wristDistance` are checks, not read.

- `crank` (a hand-cranked gun's script with `crank`): the wrist's rotation while the hand winds, and its offset from
  the handle's grip point. While the offhand holds the crank, FRIK puts the hand there, the knob turning in it.
- `magazine`: `slide` is the straight line the animation moves the `WeaponMagazine` bone along over its last stretch
  before it seats (up to 12 units): `rest` the bone's seat, `out` the unit direction away from it, `length`, and
  `offLine` how far the animation strays from the line (a check, not read). `inWrist` (optional: without it the magazine is held in the palm) is the bone's pose in the
  wrist's space as it seats: how the hand holds the magazine.
- `ammo` (a step-by-step gun's): `{ "part", "at", "frames", "inWrist": { "translate", "rotate" }, "fromPalm" }`, the
  part its insert step brings (`part`, a fusion cell, a fuel tank) in the wrist's space at animation time `at`, where
  the animation holds it still for `frames` frames; `fromPalm`, its grip point's distance from the palm, is a check.
  The copy in the offhand sits in the hand so; without it, in the palm.

In game, with a magazine VReload shows (above): the copy in the offhand sits in the hand FRIK draws as `inWrist` has
it, unless that puts the magazine's middle more than 8 units from the palm (the animation is another magazine's: the
SMG's drum, a drum fitted to a pipe gun), when it's held in the palm and the hand is placed on the slide by that hold; carried within 4 units of the slide's line it locks onto it, slides along it as the controller pushes and pulls
(the hand drawn on the magazine), and seats only at the end of the line; pulled 8 units off it, or out past its open
end, it is free again, and letting go of grip on the line drops it. The mag well zone is shown where the controller
is as the slide starts, not at the mesh table's open end or a well set by hand. The eject slides the magazine out along the same
line before it falls. The hand is placed only with FRIK's API v2.3 or later, and only for a right-handed player (the
hold is the left hand's); without a hold the mag well zone seats the magazine, as before.

`tools/reload-anims/hand_holds.py` writes `holds` into each script: it matches the script to the first-person
animation whose gun parts move as the recording's do (no table of names), then measures the holds. It needs the
animations extracted from the game's (or the mod's) archive with `tools/reload-anims/ba2_list.py <archive.ba2>
WPNReload --out .local/hkx` and the first-person skeleton (`Actors\Character\_1stPerson\CharacterAssets\skeleton.hkx`)
beside them; `--hkx <folder>` reads them elsewhere, `--print` only shows the matches. Run it after
`build_reloads.py`, which writes the script without `holds`.

### Making one for a modded gun

VReload makes one by itself (`bLearnReloads`): the first time the magazine release is pressed on a mod's gun with no script,
the game's own reload plays once and is recorded, and the script made of it is used from then on. It is kept in
`Documents\My Games\Fallout4VR\VReload\<name> (<plugin> <form ID>)\`: `reload.json`, the script in the format below, with
`recording.ndjson`, the recording it was made from, and `steps.txt`, its steps in words. `README.txt`, beside the guns'
folders, says how to put one right. The script has more keys: `builder`, the version of the rules it was made by (an older
one is made anew from the recording at the next start); `fixed` (`true`), set when it is changed by hand, so that no version replaces it; and, for a gun with
nothing to learn, `problem`, which says why. Delete the folder and restart the game to have the gun learned again. An
add-on's script for the gun wins over it.

A learned script is a good first draft for an add-on: it goes by the motion alone. To make one by hand:

Scripts are made from the gun's own reload animation, not written by hand. You need this repository and Python 3 with
NumPy. With the mod on in the game:

1. **Record it.** In `VReload.toml`, set `sRecordHoldsPlugin = "MyGun.esp"` (the mod's plugin) and
   `bRecordHoldsForAllGuns = true`. VReload gives you each of the mod's guns, plays its reload, and writes the recording to
   `Documents\My Games\Fallout4VR\F4SE\VReload\ReloadAnims\<form ID>_<name>.ndjson`; a gun that has one is skipped, so
   delete it to record again. Load a save from before it afterwards: it hands out guns and ammo.
2. **Build it.** `python tools/reload-anims/build_reloads.py <part of the gun's name>` cuts the recording into steps,
   prints them, and writes the add-on to `addons\<plugin>\`, a folder that installs as it is.
3. **Try it.** Install that folder with your mod manager and reload the gun. The part to take glows, with a ring where the
   hand takes it, and an arrow shows the way it goes.
4. **Put right what's wrong.** The builder goes by the motion alone, so it can take the wrong part for the one the hand
   works, or have you pull out a cell that should drop. `python tools/reload-anims/part_motion.py <the .json>` shows what
   moves when. Write the steps as they should be in a recipe, and
   `python tools/reload-anims/tune_reloads.py --recipe <recipe.json> <the .json>` rebuilds them from the recording's motion.
   The recipe's format is at the top of `tune_reloads.py`, and its vanilla recipes are examples. Then try it again.
5. **Share it:** zip the folder in `addons\`. It needs VReload and the gun's mod, and nothing else.

The script names its gun by plugin and by the form ID within that plugin, so it works in any load order:

```json
{ "gun": "My Rifle", "plugin": "MyGun.esp", "formId": "000800", "alsoFor": ["000801"], "steps": [], "parts": {} }
```

- `plugin`: the file name of the plugin the gun is from. Without the plugin the add-on does nothing.
- `formId`: the last six digits of the gun's form ID. `alsoFor` (optional) lists more guns of that plugin with the same
  parts and reload, such as a unique version.
- Add-ons go in a folder of their own, `Data\F4SE\Plugins\VReload\Reloads\<YourModName>\`. An add-on wins over VReload's own
  script for the same gun, so one with `"plugin": "Fallout4.esm"` can change a vanilla gun, for a mod that replaces its
  animation.
- `VReload.log` lists each add-on as `Reload scripts: add-on '...'`. One that can't be used is skipped, and the log says why
  (a step without a path, a part that isn't there, a plugin that isn't on).

A gun with a box magazine VReload knows (an add-on's, see [The add-on file](#the-add-on-file)) keeps the magazine reload, and
the script's bolt steps are worked after it's fired dry. So for such a gun, ship both files.
`tools/reload-anims/analyze.py` summarizes a recording (its events, the parts that move, how far and when) for
checking a script's steps. `tools/headless/Test-ScriptedReload.ps1` drives a reload in the game with devbench.
## Features still to come

Each adds its per-gun data, and its section, here when it lands:

- Chambering on magazine guns: racking the slide or the charging handle (their scripts have it; on with
  `bScriptedReloadsForMagazines`).
