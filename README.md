# Midtown 2 Redux

A project to make Midtown Madness 2 (Angel Studios / Microsoft, 2000) playable again on
Linux with Wine or Proton, on the Steam Deck, and on Windows 10/11, with modern resolutions,
high frame rates and modern controllers.

The game is no longer sold. This repository contains **no game files**. It contains tools and
a patch that you apply to a copy of the game you obtained yourself.

**Status: 0.9.1, playable.** Under Wine 11 on Linux the game runs races and
free roam at maximum detail, with a solid picture, sound effects, full window size, a scaled
HUD and plug-and-play Xbox-style pads. It is drawn by a Vulkan renderer of our own, which
keeps the original look or gives it a modern one: sun shadows, ambient occlusion,
reflections on wet roads, cars and water, street lamps and headlights that light the night,
mirroring windows and ground detail, and further effects (temporal smoothing, motion blur,
bloom, sky, volumetric light and more), all on as installed and each to switch in its F9 menu. Four unattended half-hour drives
ended without a crash. It has also run on a second Linux machine with an Nvidia card and,
through Proton, on the Steam Deck. Music does not play yet, and **nothing has been tested
on Windows**. The kit is on the [Releases](../../releases/latest) page; installing it takes
two zips and no tools ([below](#installing-the-fix-into-your-game)). [CHANGELOG.md](CHANGELOG.md) lists the fixes, features and known problems
version by version; [docs/research.md](docs/research.md) has the evidence.

## Pictures

Left the game's own renderer, right ours as installed (the modern look and every Enhanced
option on; motion blur does nothing on a still): the same frozen moment, drawn at 2560x1440,
under Wine on Linux.

**Day, San Francisco.** Shadows of the palms and the cars, the car's paint mirroring its
surroundings, the far city clearer.

![San Francisco by day: the game's renderer and ours](docs/images/day-boulevard-pair.jpg)

**Night and rain, San Francisco.** The wet road mirrors the headlights, the signals and the
shop fronts; the lights glow in the rainy air.

![San Francisco at night in the rain: the game's renderer and ours](docs/images/night-rain-junction-pair.jpg)

**Evening, London.** The sun over the Thames and its glitter on the water, the
balustrade's long shadows, the windows catching the light.

![London at evening on the Thames: the game's renderer and ours](docs/images/london-evening-thames-pair.jpg)

More pairs, each picture at full size, are in [docs/images](docs/images): rain at dusk,
the Golden Gate Bridge at night in the rain, the Thames at night in the rain.

## Goals

In order of priority:

1. **Find out why it is unplayable today**, each cause reproduced and understood.
2. **Stable on Wine/Proton**, including the Steam Deck, and still working on Windows 10/11.
3. **Modern display options**: 1080p, 1440p and 4K, widescreen without stretched HUD or
   menus, and a frame rate well above the original limit (uncapped if physics allow).
4. **Modern controllers**: Xbox One pads, and Steam Input when run through Steam.
5. **Stretch**: a modernised renderer (better anti-aliasing and lighting; ray tracing is a
   distant idea, not a plan), and with it higher-resolution textures and reworked models.
   The original models, textures and maps are kept extractable as the reference for that.

## What you get

One download: the kit, `mm2fix-<version>.zip` (under 1 MB), from this repository's
[Releases](../../releases/latest) page. It works with the RIP version of the game (below)
and nothing else; how to install it is under [Installing](#installing-the-fix-into-your-game).
Installed, it gives the game:

- **A modern window**: borderless at your desktop's resolution (or a race resolution of
  your choice, with bars when its shape differs), menus scaled up, the speed and damage
  display enlarged. `mm2fix-original.ini` keeps the game's own look for those who want it.
- **A renderer of our own (Vulkan)**, on as installed. It draws the game as it always
  looked, or (as installed) in a modern look: sun shadows, ambient occlusion, reflections
  on cars, water and wet roads, street lamps and headlights that light the night, windows
  with glass, ground detail and plants that move in the wind. F10 switches to the game's own
  renderer at any time.
- **The F9 menu** with every graphics setting while you drive: each part of the look,
  race resolution, frame rate limit, edge smoothing (MSAA) and texture filtering, and the
  "Enhanced options", on as installed since 0.9.1: temporal smoothing (TAA), motion blur, bloom,
  automatic exposure, a physical sky, reshaped fog, volumetric light, a lens flare and
  physical materials.
- **Detail from further away**: buildings, props and cars in full detail to three times
  the game's distance.
- **Fixes**: no more hanging starts (the processor speed test), no crash at race load
  with music ticked, no lost traffic cars, sound on the right output, a game that wakes up
  again after losing focus, no flickering sheets across the picture in police chases, and
  a larger game heap. [CHANGELOG.md](CHANGELOG.md) has them all.
- **Game pads without set-up**: Xbox-style pads drive and work the menus.

In the zip: `mm2fix.dll` and `mm2launch.exe` (our code), `mm2fix.ini` (the settings, a
comment on each) and `mm2fix-original.ini` (the same with the modern look off), the
installers `install.sh` and `install.bat`, `README.txt` and `LICENSE.txt`. It contains no
file of the game. One file in it is worked out from the game's pictures:
`mm2fix-masks.bin`, hand-marked glass masks for 430 wall textures (texture names and, per
pixel, glass or not; no colour).

Each version's kit is built by GitHub from this repository and attached to its release
(`.github/workflows/kit.yml`; 0.9 was the first, research 105); `scripts/package.sh` builds
the same kit locally (output in `dist/`). A ready-to-copy overlay zip (the game with the fix
already in it) is planned for personal use only: it holds game files and will never be
published.

## Getting the game files

The game is no longer sold and circulates as abandonware. You need your own copy of the
CD-less "RIP version" as a zip:

```
Midtown-Madness-2_Win_EN_RIP-Version.zip
sha256 9c4f90737828061b34829e927390f87ecb96197c48e4a1326d49ed9966259b7c
```

To play, the zip can be anywhere (see Installing). To develop, place it at
`source/MidtownMadness2/Midtown-Madness-2_Win_EN_RIP-Version.zip`, where
`scripts/unpack.sh` looks for it.

This is the only supported input. It carries game build 3393 (the "XP patch" version),
`midtown2.exe` sha256 `4f24cf2d1ee4f883fc005f875ca0226653a74a8cbef00a871cd1acf7d5174eb0`.
Other editions are not supported; why is explained in
[docs/research.md](docs/research.md#the-downloads).

## Installing the fix into your game

You need two zips and nothing else (no build tools, no copy of this repository): your copy
of the game (the RIP version, above) and the kit, `mm2fix-<version>.zip`, from this
repository's [Releases](../../releases/latest) page.

1. **Unpack the game** anywhere. The zip holds one folder, `Midtown Madness 2 RIP`, with
   `midtown2.exe` in it: that is your game folder (move or rename it as you like).
2. **Unpack the kit** anywhere, for example next to the game folder. It holds one folder,
   `mm2fix-<version>`.
3. **Install** into the game folder:
   - Linux: `sh mm2fix-0.9/install.sh "/path/to/Midtown Madness 2 RIP"`
   - Windows (untested): double-click `install.bat` in the kit's folder and pick or type
     the game folder.

   The installer checks `midtown2.exe` by its sha256 and refuses any other build. It copies
   `mm2fix.dll`, `mm2launch.exe`, `mm2fix-masks.bin` and `mm2fix.ini` (only if the game folder
   has none yet) into the game folder and changes none of the game's own files. Copying those
   four files by hand does the same, but then nothing checks that your exe is the supported one.
4. **Play by starting `mm2launch.exe`** instead of `midtown2.exe` (same folder, same
   command-line switches):
   - Linux with Wine: `cd "/path/to/Midtown Madness 2 RIP" && wine mm2launch.exe`. A plain
     Wine prefix is enough.
   - Steam on Linux or the Steam Deck: *Add a Non-Steam Game*, browse to `mm2launch.exe`,
     then in its *Properties > Compatibility* force a Proton version. Earlier kits ran this
     way on the Steam Deck (with the game's own renderer only); 0.9 has not been tried there.
   - Windows: double-click `mm2launch.exe` (untested).
5. **Press F9 in the game** for every graphics setting (below). Other settings are in
   `mm2fix.ini` in the game folder; the kit's `README.txt` explains them.

As installed the game runs in a borderless window at the desktop's resolution with an
enlarged HUD, drawn by our own renderer in its modern look with every part on, and every
effect beyond it (the "Enhanced options") on too. Each can be switched off in the F9 menu.

**Updating**: unpack the new kit and run its installer on the same folder. Your
`mm2fix.ini` is kept; delete it first to get the new version's defaults (from 0.9 to 0.9.1
that is what switches the Enhanced options on). What you saved in the F9 menu is in
`mm2fix-graphics.ini`, which wins over `mm2fix.ini`: delete it too for a clean start. **Removing**: delete
`mm2fix.dll`, `mm2launch.exe`, `mm2fix.ini`, `mm2fix-graphics.ini`, `mm2fix-masks.bin`,
`mm2fix.log`, `mm2fix.status` and the folder `mm2fix-cache` from the game folder.

## The F9 menu: every graphics setting, while you drive

**Press F9 during a race.** A panel opens over the picture with every setting of our
renderer and the frame rate at the top right. This is where you make the game look and run
the way you want: it is worth opening on the first drive.

- **Arrow keys** (or Page Up/Down, Home/End) choose a line and change it; **Enter**
  switches a switch over. **The mouse** works too: left button more, right button less.
  While the menu is open its keys do not drive the car.
- **First column, the modern look**: sun shadows, ambient occlusion, night lights and
  headlight beams, reflections, rain, window glass, ground and plant detail, each with its
  strength. Under **Picture**: the race resolution, the frame rate limit (30, 60, 80, 100,
  120 or 144 fps, the screen's refresh rate, or unlimited; it applies at once), edge
  smoothing (MSAA) and texture filtering.
- **Second column, "Enhanced options"**: effects beyond the modern look, all on as
  installed (since 0.9.1): temporal smoothing (TAA), motion blur, bloom, automatic exposure, a physical
  sky, reshaped distance fog, volumetric light in fog and rain, a lens flare, physical
  materials.
- **Save as default** (the last line of the first column) keeps your settings for the next
  start, in `mm2fix-graphics.ini` beside the game, which wins over `mm2fix.ini`. Delete that
  file to go back to `mm2fix.ini`. Edge smoothing and texture filtering are saved the
  moment you change them, because they apply only at the next start of the game. The race
  resolution applies from the next race on. While a change waits, the panel says so in
  orange: restart the game, or quit to the race menu and start a race.
- **F8** switches all effects off for the moment (to compare), **F10** switches between our
  renderer and the game's own, **F7** freezes the game without its menu.

## Recommendations and FAQ

**What is switched on?** Everything: the modern look with every part and every Enhanced
option. The F9 menu shows the frame rate at its top right; if it is lower than you like,
lower things in the order below.

**The frame rate is too low. What do I lower first?** In this order:

1. **The race resolution** (Picture, Race resolution). It costs more than anything else,
   because every effect is worked out for every pixel. 1920x1080 (1080p) is the
   recommendation on a larger screen: it has about half the pixels of 1440p and a quarter
   of 4K. Any other size can be set as `Width` and `Height` under `[display]` in
   `mm2fix.ini`, or in `mm2fix-graphics.ini` once you saved in the menu (that file wins).
   "Game setting" takes the resolution from the game's own options;
   a size of another shape than your screen gets black bars instead of being stretched.
2. **Volumetric light** (Enhanced options): it works per pixel through the fog for every
   lamp, and only does anything in the game's fog and rain.
3. **Edge smoothing (MSAA)**: switch it off and let **temporal smoothing (TAA)**, on as
   installed, smooth the edges alone (below). It is 2x as installed.

Then the other Enhanced options one by one, then the modern look's parts (sun shadows cost
most), or the modern look as a whole. `mm2fix-original.ini` in the kit has all of it off.

**MSAA or TAA: what is the difference?** Both smooth the jagged edges of the picture, in
different ways.

- **MSAA (multisample anti-aliasing)** takes 2, 4 or 8 samples per pixel along the edges of
  the city's and the cars' shapes, in the same frame. The picture stays sharp and nothing
  lags behind when things move. But it only smooths the edges of shapes: the cut-out edges
  inside textures (leaves, fences, railings), the grass and the shimmer of fine detail and
  highlights stay as they are. Its cost grows with the number of samples and the resolution
  (it takes memory and bandwidth on the graphics card). It is made when the renderer
  starts, so a change applies at the next start of the game.
- **TAA (temporal smoothing)** blends each frame with the ones before it, following how
  every pixel moved. It smooths everything: edges of shapes, cut-out leaves and fences,
  grass, and the shimmer of fine detail, which also makes the picture steadier. It is
  cheap (about 2 % more load on the graphics card at 1280x960, measured here). The price
  is a slightly softer picture (TAA sharpening, on by default, takes some of that back)
  and, on fast movement, faint trails can show where the history does not fit. It applies
  at once.
- You can use both. For speed: MSAA off and TAA on gives a smooth picture for little
  cost.

**Does it work on my machine?** It has been played under Wine on Linux with AMD and Nvidia
cards, and earlier kits ran through Proton on the Steam Deck. Nothing has been tried on
Windows yet.

**Why is there no music?** Wine and Proton do not play the game's kind of music
(DirectMusic styles), so the kit starts the game without it there. Sound effects work.

**The picture is one flat colour.** F10 brings the game's own picture back. Then set
`CopyToWindow=1` under `[vkr]` in `mm2fix.ini`; the kit's `README.txt` has more.

## Developing (Linux, Nix)

```sh
nix develop
scripts/unpack.sh                       # verifies the zip, unpacks to work/game
scripts/build.sh                        # mm2fix.dll, mm2launch.exe, dinput.dll (32-bit MinGW)
scripts/run-wine.sh baseline -nomovie   # headless test run with screenshots
scripts/test.sh                         # static level, about 45 s; `smoke`, `race`, `soak` go further
scripts/package.sh                      # the kit, in dist/
```

Results land in `work/run/<name>/`. `CLAUDE.md` describes live sessions in gamescope,
remote control, the unattended test driver and the virtual game pad.

## What was found

- See-through geometry came from a depth buffer smaller than the picture where the display
  does not really switch modes. Fixed.
- Race loading hung with sound on because of a Wine bug in unloading its MIDI driver.
  Sidestepped.
- With Music ticked the race crashed at load: Wine could not load a band of the music (the
  game's file stream has no `Clone`), and the game played it anyway. Guarded: a piece of
  music that did not load is skipped. Wine 11.0 plays none of this music (DirectMusic
  styles), so it stays off there.
- Losing focus could freeze the game for good. Fixed.
- The game picks its own sound device, which can be one nobody listens to. Fixed.
- The game's analog throttle only works for its Joystick and Steering Wheel controller
  types; the fix selects Joystick for pads and feeds it XInput values.
- A traffic car removed at the edge of the simulated area could be looked up as an
  intersection that does not exist; the game survives the fault but, as the code reads,
  loses the car. Fixed.
- A start with no window was the game's processor speed measurement repeating without
  end. Replaced.
- The fixed 32 MB heap never filled in our runs (at most 17.7 MB). Enlarged anyway.
- Drawing objects in full detail from further away than the game does (module lod) met
  a parked police car whose wheels the game had not placed yet: each wheel became a sheet
  across the picture in police chases. Our fault, not the game's; fixed, with a guard
  against any draw at a broken position (research 111).
- The crash while driving that started the project was **not reproduced**; the owner has
  not had it since the first kit.

## Approach

The game is a 32-bit DirectDraw / Direct3D 7 program. A small DLL (`mm2fix.dll`, started by
`mm2launch.exe`) loads with the game and fixes it in memory, leaving `midtown2.exe` untouched.
It also carries a Vulkan renderer of our own that takes the game's Direct3D 7 draws and
draws them itself; the game's own path (Wine's Direct3D under Linux) stays as the fallback,
one key away (F10). Wrappers such as dgVoodoo2 or DDrawCompat are tested against, never
shipped or required.

Everything is done in this project: the executable is mapped here and the fixes are written
here, as separate modules that can be switched on and off. The patch depends on no other
community project. Existing work such as [mm2hook](https://github.com/Dummiesman/mm2hook) is
consulted as a cross-check only; it has no licence and none of it is included or required.

The ideal end state is a game that also builds natively for Linux, with the platform-specific
parts replaced piece by piece. That is a long road; stable play through Wine comes first.

## Roadmap

Done in 0.1: diagnosis tooling, the fixes above, display and HUD scaling, pads, the patch kit.
Done in 0.2 to 0.9 (CHANGELOG.md has each step): our own renderer and its modern look,
night lights (also of traffic and police behind the camera), window glass and ground
detail, the F9 menu, the review of research 63 and its guards, the fixes from the sessions
on the Nvidia machine, the first tier of realism as "Enhanced options" (materials, temporal
smoothing, motion blur, bloom, automatic exposure, sky, reshaped fog, volumetric light, lens
flare; depth of field, the lens and the haze were built and dropped by the owner's verdict),
the F9 menu's picture settings, the water, ceiling, mud, fog and police-chase fixes, and
release kits built by GitHub. The owner played 0.9 on both machines, AMD and Nvidia
(2026-11-29).

Next (the review of 2026-11-23, research 63, put stability and tests before further
graphics work; the modern look as of 0.9 is the base, every new effect goes into the F9
menu's "Enhanced options" (all on in the kit since 0.9.1, a new one off until the owner
decides), and optimizations that leave the picture alone are always on):

1. **What is left open**: the modern look on the Steam Deck and its cost there; the
   cause behind the broken lane chain (research 56); with automatic exposure on, pausing
   lightens the picture (the meter reads the pause panel); the DLL is not reproducible bit
   for bit between builds (research 105). (The key-colour picture at 2560x1440 on the
   Nvidia machine, research 64 to 66, is gone since the owner's report of 2026-11-26; its
   cause was never established.)
2. **Step 9 of the graphics mode**: replacement textures next to the originals.
3. **Verify elsewhere**: Windows 10/11 (not tested for now, by the owner's decision),
   Steam Input.
4. **Music**: the crash with Music ticked is guarded (research 81). Under Wine 11.0 the
   music cannot sound: its DirectMusic style track only prints "stub", and all the game's
   music is in style tracks. Making it audible needs a player of our own for styles and DLS
   instruments. That is a large piece of work and not started: the owner's decision.
   Then the remaining HUD items at 1440p and 4K.
5. **Keep mapping the executable** (functions, classes, data) so each fix rests on
   understood code.
6. **Stretch**: an alternate graphics mode next to the original look, upgraded textures and
   models, a VR mode, a native Linux build. The graphics mode has its own plan:

### The graphics mode, step by step

Our own renderer (module `vkr`, Vulkan) draws the game's frames; its "modern" mode is
switched in the menu (F9) and must look like the original wherever a step has not changed it on
purpose. Evidence for each step is in `docs/research.md` under the finding named.

| Step | What | State |
|---|---|---|
| 1 | The original look reproduced, every drawing state covered | done (41 to 44) |
| 2 | The renderer knows what each draw belongs to (ground, car, lamp glow, ...) | done (45) |
| 3 | Modern pipeline: linear light, floating-point picture, tone curve | done (46) |
| 4 | Sun shadows, also from buildings out of sight | done (47, 49) |
| 5 | Ambient occlusion | done (48) |
| 6 | Reflections: wet roads, car paint from a probe of the surroundings, water | done (49) |
| 7 | Night lights: street lamps, headlights and traffic lights light what is near them | done (50): street lamps, lanterns, headlights, signals, tail lights; police (72) and traffic (78) behind the camera |
| 8 | Surface detail: per-texture maps the game never had (see below) | done: rain rings (52), windows from night twins (53), made on the player's machine (55), the owner's glass masks shipped (2026-11-23), windows set back in the wall (58), ground grain (59), joints, wheel tracks and plants (60); more textures next |
| 9 | Asset overrides: replacement textures and models next to the originals | planned |
| 10 | Realism, first tier: motion vectors, the city kept, materials, temporal smoothing, sky and haze, camera effects | done (82 to 89): stills, device report, city draws joined, motion vectors, temporal smoothing; the city kept on the processor's side tried and dropped (85); camera effects: lens, bloom, automatic exposure, motion blur (87; depth of field built, then dropped); sky and haze (88); physical materials (89): the first tier is complete. Then (92 to 98): colours kept, the fog reshaped in place of the haze (95), volumetric light in fog and rain (96), a lens flare of ghosts (97), F7 freezes the game for exact comparisons (98); texture slots given back at each load of the city (99); the bridge's cable lights shine all round (100); a lamp run over goes dark (101); lamps' glows past the fog's end (102), lifting bridges and ships fogged (104), the picture settings in the F9 menu (106), the game's teal water with depth (107), no mirrors on tunnel ceilings (108), mud stays mud (109), the Golden Gate's cut end in the fog (110) |
| 11 | Ray tracing, VR | later (the device offers ray queries under Wine here: 83) |

**Step 8, surface detail.** The game's textures are flat pictures of 64 to 256 pixels.
For realism the modern mode needs, per texture, what the picture is *of*:

- a **normal map** (and, where it pays, a **height map** for parallax occlusion mapping or
  displacement), so that window frames, bricks and kerbs catch light and reflections by
  their shape;
- a **material mask**: which pixels are glass, metal, paint, stone, so that the windows
  of a building front mirror and the wall between them does not;
- for water and wet ground, detail the shader makes itself: **rain drops and their
  rings** on puddles and on the sea, finer ripples.

How the maps are made (research 52 to 55): the DLL carries a generator (`src/mapgen`)
that makes them at the first start from the player's own `mm2tex.ar`, into
`mm2fix-cache/maps` in the game folder, so no map derived from the game is shipped. The one
exception, decided by the owner on 2026-11-23: the glass masks of 430 wall textures,
corrected by hand on a review page (`tools/mapreview.py`), ship as
`packaging/mm2fix-masks.bin`. A classifier trained on those corrections
(`tools/maptrain2.py`) fills in masks for the other textures in development builds; it is
not part of the kit. The originals stay untouched; the maps go in beside them like any
other override (step 9 shares that mechanism). Normal and height maps beyond the windows'
relief, and other materials than glass, are still open.

## Repository layout

| Path | Contents |
|---|---|
| `src/core/`, `src/modules/` | mm2fix: core (log, settings, patch helpers, the module table, the game's addresses in `game.h`) and one file per fix or feature, each with its switch |
| `src/vkr/` | Our Vulkan renderer: the seam (`vkr.h`), the backend and its shaders |
| `src/mapgen/` | The surface-detail map generator the DLL carries |
| `src/launcher/`, `src/proxy/` | `mm2launch.exe` and the `dinput.dll` stand-in |
| `packaging/` | Installers, default `mm2fix.ini`, `mm2fix-masks.bin` and readme for the kit |
| `scripts/` | Unpack, build, run, control, test-drive, benchmark and packaging helpers |
| `tests/` | The test suite (static, smoke, race, soak) and host unit tests in `tests/host/` |
| `tools/` | Readers for the game's archives, textures and road map, map and mask tools, the exe map builder |
| `map/` | Our map of the exe: addresses and names, with how each is known |
| `docs/research.md` | Findings, evidence, file hashes, open questions |
| `docs/images/` | Comparison pictures, the game's renderer and ours (chosen by the owner; not in the kit) |
| `CHANGELOG.md` | Fixes, features and known problems per version |
| `VERSION`, `.github/workflows/kit.yml` | The version number; GitHub's build of the kit and the release |
| `flake.nix` | Development shell with all tools |
| `CLAUDE.md` | Working rules for AI coding agents |
| `source/`, `work/` | Your game files and everything derived from them. Git-ignored |

## Legal

Midtown Madness 2 is the property of its rights holders. This project distributes none of it
and is not affiliated with Microsoft or Angel Studios.

Our own code is under the MIT licence, see [LICENSE](LICENSE).
