# Midtown 2 Redux

A project to make Midtown Madness 2 (Angel Studios / Microsoft, 2000) playable again on
Linux with Wine or Proton, on the Steam Deck, and on Windows 10/11, with modern resolutions,
high frame rates and modern controllers.

The game is no longer sold. This repository contains **no game files**. It contains tools and
a patch that you apply to a copy of the game you obtained yourself.

**Status: 0.9, playable.** Under Wine 11 on Linux the game runs races and
free roam at maximum detail, with a solid picture, sound effects, full window size, a scaled
HUD and plug-and-play Xbox-style pads. It is drawn by a Vulkan renderer of our own, which
keeps the original look or gives it a modern one: sun shadows, ambient occlusion,
reflections on wet roads, cars and water, street lamps and headlights that light the night,
mirroring windows and ground detail, with further effects (temporal smoothing, bloom, sky,
volumetric light and more) to switch on in its F9 menu. Four unattended half-hour drives
ended without a crash. It has also run on a second Linux machine with an Nvidia card and,
through Proton, on the Steam Deck. Music does not play yet, and **nothing has been tested
on Windows**. [CHANGELOG.md](CHANGELOG.md) lists the fixes, features and known problems
version by version; [docs/research.md](docs/research.md) has the evidence.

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

- **A patch kit**: our own files plus installers that check your copy of the game by hash
  and add the fix next to it. It contains no file of the game. One file in it is worked
  out from the game's pictures: `mm2fix-masks.bin`, hand-marked glass masks for 430 wall
  textures (texture names and, per pixel, glass or not; no colour). From 0.9 on each
  version's kit is built by GitHub from this repository and attached to its release
  (`.github/workflows/kit.yml`; 0.9 was the first, research 105); `scripts/package.sh`
  builds the same kit locally (output in `dist/`).
- **A ready-to-copy overlay zip** for personal use is planned. It will never be published.

## Getting the game files

The game is no longer sold and circulates as abandonware. You need your own copy of the
CD-less "RIP version" as a zip, placed here:

```
source/MidtownMadness2/Midtown-Madness-2_Win_EN_RIP-Version.zip
sha256 9c4f90737828061b34829e927390f87ecb96197c48e4a1326d49ed9966259b7c
```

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
enlarged HUD, drawn by our own renderer in its modern look with every part on. The effects
beyond it (the "Enhanced options") are off until you switch them on in the F9 menu.

**Updating**: unpack the new kit and run its installer on the same folder. Your
`mm2fix.ini` is kept; delete it first to get the new version's defaults (what you saved in
the F9 menu is in `mm2fix-graphics.ini` and stays either way). **Removing**: delete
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
- **Second column, "Enhanced options"**: effects beyond the modern look, all off as
  installed: temporal smoothing (TAA), motion blur, bloom, automatic exposure, a physical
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

**What should I switch on?** Open the F9 menu and switch on everything your machine can
handle: the modern look is on as installed, the Enhanced options are not. Turn them on one
by one and watch the frame rate at the top right of the panel.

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
3. **Edge smoothing (MSAA)**: lower it, or switch it off and switch on **temporal smoothing
   (TAA)** instead (below). It is 2x as installed.

Then the modern look's parts (sun shadows cost most), or the modern look as a whole.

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
scripts/build.sh                        # mm2fix.dll, mm2launch.exe (32-bit MinGW)
scripts/run-wine.sh baseline -nomovie   # headless test run with screenshots
scripts/test.sh                         # static checks, seconds; `smoke`, `race`, `soak` go further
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
- The crash while driving that started the project was **not reproduced**.

## Approach

The game is a 32-bit DirectDraw / Direct3D 7 program. The plan is a small DLL that loads with
the game and fixes it in memory, leaving `midtown2.exe` untouched, plus configuration for the
graphics layer underneath (Wine's own Direct3D, or a wrapper on Windows).

Everything is done in this project: the executable is mapped here and the fixes are written
here, as separate modules that can be switched on and off. The patch depends on no other
community project. Existing work such as [mm2hook](https://github.com/Dummiesman/mm2hook) is
consulted as a cross-check only; it has no licence and none of it is included or required.

The ideal end state is a game that also builds natively for Linux, with the platform-specific
parts replaced piece by piece. That is a long road; stable play through Wine comes first.

## Roadmap

Done in 0.1: diagnosis tooling, the fixes above, display and HUD scaling, pads, the patch kit.
Done in 0.2 to 0.9 (CHANGELOG.md has each step): our own renderer and its modern look,
night lights, window glass and ground detail, the F9 menu, the review of research 63 and
its guards, the fixes from the sessions on the Nvidia machine, the enhanced options, and
release kits built by GitHub.

Next (after the review of 2026-11-23, research 63, which put stability and tests before
further graphics work):

0. **Night lights, what was left** (the owner's choice, 2026-11-26; the items below
   waited for it): done. Lights of traffic behind the camera (research 78), the
   strobing beam of a police car that is not drawn (research 79), the headlight beams'
   soft sides (research 80, the owner's choice of three shapes). Confirmed by the
   owner on the Nvidia machine (kit 7af8485).
0a. **Realism, first tier** (the owner's choice, 2026-11-27, research 82 and 83; it
   displaces items 1 to 4 below until done): groundwork first (the ray-tracing support
   line in the log: done; the city's draws joined: done; motion vectors; the city kept
   between frames: tried on the processor's side, slower, left for ray tracing), then
   materials (done), temporal smoothing (done) and motion blur (done), sky and haze (done,
   the haze since replaced by the reshaped fog, research 95;
   research 88; the owner's eye and the Nvidia machine owed), exposure and bloom
   (done, research 87; depth of field and the lens built and dropped by the owner's verdict, 2026-11-27; the owner's eye and the Nvidia machine
   owed; open: with automatic exposure on, pausing lightens the picture, the meter reads
   the pause panel), materials (done, research 89; the owner's eye and the Nvidia machine
   owed; streets shaded by kept coarse versions of themselves fixed, research 94). The first tier is complete: items 1 to 4 below are next. The owner's first live
   look (2026-11-27): the lights' fade works (research 91, the overtaken car's lights
   fixed since); by day the effects washed the colours out, fixed in research 92 (colour
   from the game, light from the models; the owner's eye owed). Today's modern look is the base: every new
   effect sits in an "Enhanced options" column of the F9 menu, off by default;
   optimizations that leave the picture alone are always on, without a menu line.
   Benchmark place: the Golden Gate mark (`scripts/bench.sh`).
   After the owner's second look (2026-11-27): the lens and the haze dropped, the game's
   fog reshaped in the haze's place (done, research 95), then volumetric light in fog and
   rain (done, research 96, its glows reaching past the fog's end since research 102; the owner's eye on it live and the Nvidia machine owed), then a subtle lens flare (its own switch, no blur; done, research 97, same owed). These come before items 1
   to 4 below.
1. **What the review left open**: the modern look on the Steam Deck and its cost
   there, the cause behind the broken lane chain (research 56). (The key-colour picture
   at 2560x1440 on the Nvidia machine, research 64 to 66, is fixed by the owner's report
   of 2026-11-26; its cause was never established.)
   (`src/vkr/vkr_vk.c` was split into parts on 2026-11-26, research 75.)
2. **Step 9 of the graphics mode**: replacement textures next to the originals.
3. **Verify elsewhere**: Windows 10/11 (not tested for now, by the owner's decision),
   Steam Input.
4. **Music**: the crash with Music ticked is guarded (research 81). Under Wine 11.0 the
   music cannot sound: its DirectMusic style track only prints "stub", and all the game's
   music is in style tracks. Making it audible needs a player of our own for styles and DLS
   instruments. That is a large piece of work and not started: the owner's decision.
   Then the remaining HUD items, 1440p and 4K.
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
| 8 | Surface detail: per-texture maps the game never had (see below) | rain rings (52), windows from night twins (53), made on the player's machine (55) done; relief, more textures next |
| 9 | Asset overrides: replacement textures and models next to the originals | planned |
| 10 | Realism, first tier: motion vectors, the city kept, materials, temporal smoothing, sky and haze, camera effects | done (82 to 89): stills, device report, city draws joined, motion vectors, temporal smoothing; the city kept on the processor's side tried and dropped (85); camera effects: lens, bloom, automatic exposure, motion blur (87; depth of field built, then dropped); sky and haze (88); physical materials (89): the first tier is complete. Then (92 to 98): colours kept, the fog reshaped in place of the haze (95), volumetric light in fog and rain (96), a lens flare of ghosts (97), F7 freezes the game for exact comparisons (98); texture slots given back at each load of the city (99); the bridge's cable lights shine all round (100); a lamp run over goes dark (101) |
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

Where the maps come from is the open question. Painting them by hand for some thousand
textures is out. The idea to try: a small model trained on a few hand-labelled samples
("this is a window, this is wall, the window sits 20 cm back"), run over all textures,
with a page to look through the results and correct the worst, which become new samples.
Two constraints from this project's rules: the maps are derived from the game's
textures, so they are not shipped and are made on the player's machine from their own
game files (the exception, decided by the owner on 2026-11-23: the hand-corrected glass
masks, `packaging/mm2fix-masks.bin`); and the originals stay untouched, the maps go in beside them like
any other override (step 9 shares that mechanism).

## Repository layout

| Path | Contents |
|---|---|
| `src/` | mm2fix: core, one file per module, launcher |
| `packaging/` | Installers, default `mm2fix.ini` and readme for the kit |
| `scripts/` | Unpack, build, run, control, test-drive and packaging helpers |
| `tools/` | Readers for the game's archives and road map, exe map builder |
| `map/` | Our map of the exe: addresses and names, with how each is known |
| `docs/research.md` | Findings, evidence, file hashes, open questions |
| `CHANGELOG.md` | Fixes, features and known problems per milestone |
| `flake.nix` | Development shell with all tools |
| `CLAUDE.md` | Working rules for AI coding agents |
| `source/`, `work/` | Your game files and everything derived from them. Git-ignored |

## Legal

Midtown Madness 2 is the property of its rights holders. This project distributes none of it
and is not affiliated with Microsoft or Angel Studios.

Our own code is under the MIT licence, see [LICENSE](LICENSE).
