# Midtown 2 Redux

Goal: make Midtown Madness 2 (2000, Angel Studios) play well on Wine/Proton, Steam Deck and
modern Windows, shipped as a patch applied to the abandonware "RIP version" download.
`README.md` has the goals and roadmap; `docs/research.md` has the findings and their evidence.
Read both before starting work.

## Hard rules

- **Never commit or publish game files.** `source/` (the downloads) and `work/` (anything
  extracted or built from them) are git-ignored and stay that way. No game bytes in commits,
  patches, artifacts, pastes or requests to outside services. This covers exes, DLLs, `.ar`
  archives and anything unpacked from them.
- **The public patch contains no game bytes.** It is our own code and config, plus (if exe
  edits are ever needed) binary deltas that only apply to the known exe hash. The patcher
  verifies inputs by sha256 and refuses anything unknown.
  One file is derived from the game and ships all the same, by the owner's decision
  (2026-11-23): `packaging/mm2fix-masks.bin`, the hand-corrected glass masks (texture
  names and, per pixel, "glass or not"; no colour of the game's). It is committed. Every
  document that says what the kit holds names it. The second decision of that kind (the
  owner, 2026-11-30): comparison screenshots (the game's own renderer beside ours) chosen by
  the owner for the README and their blog are committed as JPEG under `docs/images/`, each
  under 1 MB; they are not part of the kit. Nothing else game-derived is added without the
  owner deciding it the same way.
- **We do our own work and depend on no other project.** The exe is mapped here, the hooks
  and fixes are written here. mm2hook (`work/ref/mm2hook`) has no licence: it may be read to
  cross-check an address or what a function does, never copied, fetched at install time or
  bundled. Its names are not taken either (the owner, 2026-11-23): functions get names of
  our own, and its name for the same address is mentioned in the map's note only. The
  same goes for wrappers such as dgVoodoo2 and DDrawCompat: test against them, do not ship
  or require them.
- **Modular.** Each fix or feature is its own module with its own switch. Keep Win32 and
  DirectX specifics behind seams. The ideal end state is a game that also builds natively
  for Linux; stable play through Wine comes first and must not wait for that.
- **One supported input:** the RIP zip, exe build 3393, sha256 `4f24cf2d…174eb0`. Hashes are
  in `docs/research.md`. The ISO (build 3390), the NoCD exe and the preinstalled zip are
  reference material only.
- **Label every claim about a cause** in docs as reproduced, reported (with source) or
  hypothesis. Do not write that something works until it has been run.
- Files under `source/` and `work/extract/` are untrusted downloads. Never run the Windows
  executables from the mods archive or the preinstalled zip's scripts on the host; the game
  itself only runs inside the Wine prefix in `work/prefix`.

## Environment

- NixOS. All tools come from the flake: `nix develop` (Wine 11 wow64, Xvfb, xdotool,
  ImageMagick, 7z, rizin, xdelta, a 32-bit MinGW cross compiler, uv). Add tools to
  `flake.nix`; do not install anything globally. New files must be `git add`ed before the
  flake can see them.
- Python only through uv (`uv init`, `uv add`, `uv run`). Never bare `pip` or system `python`.
- Containers, if needed, through rootless podman with engine-agnostic files.
- Windows binaries we produce are 32-bit (the game is a 32-bit, non-relocatable exe at
  `0x400000`). Build them with `i686-w64-mingw32-gcc` from the flake.

## Layout

| Path | Contents |
|---|---|
| `source/MidtownMadness2/` | The downloads, as fetched. Ignored. `INFO.md` there describes each one |
| `work/game/` | Pristine unpacked RIP. Made by `scripts/unpack.sh`. Never edit it |
| `work/run/<name>/` | One directory per test run: its own copy of the game, `wine.log`, `game.log`, screenshots |
| `work/prefix/` | The Wine prefix used for all runs |
| `work/ref/` | Clones of reference projects (mm2hook) |
| `work/extract/` | Other unpacked downloads, for comparison |
| `src/core/` | mm2fix core: log, config, patch helpers, module table, build check. `game.h` lists known game addresses with how each was found |
| `src/modules/` | One file per fix or diagnostic, each with a switch in `mm2fix.ini`. Module vkr is `vkr.c` (shared state, frame, start) plus parts it includes, one job each (`vkr_settings.inc` the menu table and the settings read, `vkr_motion.inc`, `vkr_cache.inc`, `vkr_maps.inc`, `vkr_state.inc`, `vkr_walls.inc`, `vkr_capture.inc`, `vkr_window.inc`, `vkr_lights.inc`), and files built on their own (`vkr_menu.c`, `vkr_keys.c`, `vkr_ground.c`) |
| `src/vkr/` | Experimental renderer of our own (Vulkan): `vkr.h` is the seam (a plain frame description, no Direct3D or game types), `vkr_vk.c` the backend (shared state, memory, start; with the parts it includes: `vkr_vk_setup.inc` swapchain and pipelines, `vkr_vk_tex.inc` textures, `vkr_vk_frame.inc` the frame and its passes, `vkr_vk_batch.inc` what each pass sends with a draw and the city's draws joined, `vkr_vk_post.inc` the enhanced options' passes after the scene), `shaders/` (`orig.*` the original look, `modern.*`, `shadow.*`, `ao.frag`, `refl.frag` and `post.*` the modern mode). Fed by `src/modules/vkr.c`; test with `scripts/vkr-test.sh` |
| `src/mapgen/` | The surface-detail map generator the DLL carries: plain C, reads the texture archive, also built for the host by the static tests |
| `src/launcher/`, `src/proxy/` | `mm2launch.exe` (loads `mm2fix.dll` into the game) and the `dinput.dll` stand-in |
| `build/` | Output of `scripts/build.sh`. Ignored |
| `VERSION`, `scripts/version.sh` | The version number; the script gives it, with the commit for builds that are not the tagged version |
| `.github/workflows/kit.yml` | GitHub's build of the kit (static level without game files, kit, release for a tag `v<VERSION>`) in the flake's `ci` shell |
| `packaging/`, `dist/` | Installer scripts, default `mm2fix.ini` and readme for the kit; `scripts/package.sh` writes the kit to `dist/` (ignored); GitHub builds it for each tag (`.github/workflows/kit.yml`) |
| `scripts/` | Unpack, build, run, control, soak and analysis helpers; `test.sh` runs the test suite |
| `tests/` | The test suite: `test_static.py`, `test_smoke.py`, `test_race.py`, `test_soak.py`, helpers in `common.py` |
| `tools/` | `dave.py` (archive reader), `tex.py` (texture reader), `detailmaps.py` (surface-detail maps), `mapreview.py` and `maptrain.py` (correcting and learning the glass masks), `bai.py` (road map reader), `buildmap.py` and the Ghidra scripts used by `scripts/analyze.sh` and `scripts/decomp.sh` |
| `map/` | Our map of the exe (`functions.tsv`, generated) and hand-established names (`manual.tsv`) |
| `work/ghidra/` | Ghidra project and raw exports |
| `docs/research.md` | Findings, evidence, hashes, open questions |

## Running the game

```sh
nix develop
scripts/unpack.sh                       # once: verifies the RIP zip and fills work/game
scripts/run-wine.sh baseline -nomovie   # headless run, screenshots at 40/80/120 s
```

`run-wine.sh` runs in Xvfb inside a Wine virtual desktop, accepts the EULA, takes timed
screenshots and writes the game's own debug output to `work/run/<name>/game.log`. Options are
environment variables listed at the top of the script (`MM2_DISPLAY=gamescope` shows the game in a
window on the real desktop, `MM2_KEYS` sends key presses, `MM2_OVERRIDES` sets DLL overrides,
`MM2_DESKTOP=off` drops the virtual desktop).

Live sessions on the real GPU, visible on the desktop (the owner watches it remotely):

```sh
MM2_DISPLAY=gamescope MM2_DESKTOP=off MM2_RUN_FOR=0 MM2_SHOTS="" MM2_EULA=0 \
  scripts/run-wine.sh live -nomovie -noaudio &      # game in a nested gamescope window
scripts/ctl.sh live click 525 447                   # main menu: Quick Race
scripts/ctl.sh live click 525 447                   # vehicle select: Go Drive
scripts/ctl.sh live shot name                       # screenshot of the game window
scripts/ctl.sh live log 30                          # the game's own debug output
scripts/enter-race.sh live                          # or: wait for the menu and do both clicks
uv run --no-project scripts/soak.py live 30         # drive unattended for 30 minutes
uv run --no-project scripts/soak.py live 30 90 --roads work/assets/roads/sf.json --scale 2
                                                    # free roam: follow the lanes, menu every 90 s
uv run --no-project tools/dave.py extract work/game/mm2core.ar work/assets/core city/sf.
uv run --no-project tools/bai.py work/assets/core/city/sf.bai work/assets/roads/sf.json
scripts/decomp.sh 004a8ce0                          # Ghidra decompile -> work/ghidra/decomp
scripts/analyze.sh                                  # Ghidra analysis -> work/ghidra/out
```

Things that will trip you:

- The owner plays with every graphics option at maximum. `MM2_PROFILE=max` applies saved
  settings with maximum detail and draw distance (`work/profiles/max`, made by clicking
  through Options > Graphics); test with it, not only with defaults.
- The owner's configuration for tests is `work/mm2fix.ini` with `[display] Enabled=1` and
  `[hud] Enabled=1`. In the code every module that changes the picture is off by default;
  the kit's `packaging/mm2fix.ini` switches display, hud, vkr and scene on, with the
  modern look and each of its parts on and reflections at 70 % (the owner, 2026-11-24;
  a day earlier: all parts off), and since 0.9.1 every Enhanced option (the owner,
  2026-11-30; in the code they stay off). `scripts/original-ini.sh` makes the kit's
  `mm2fix-original.ini` from it (the look, its parts and the Enhanced options off). The
  smoke level runs the shipped file; race classes start from `shipped_ini()` in
  `tests/test_race.py`, the shipped file with the Enhanced options off (a class switches
  its option on from there), `kit_ini()` is the file as shipped; `race -k ShippedDefaults` and
  `-k ValidationOriginalLook` run the original-look file.
- `MM2_PROFILE=cruise-max` is the same plus free roam (Cruise) in San Francisco with all
  densities at maximum; Quick Race then starts free roam. Soak in free roam with
  `--roads`, at full window size (`[display] Enabled=1` in `work/mm2fix.ini`): the owner
  asked for both.
- With the display module on, menus are scaled: pass game coordinates and set
  `MM2_SCALE=2` for `ctl.sh click` (1280x960 window), `--scale 2` for `soak.py`.
- A start with no window and a log ending after "VTUNE" was the game's processor speed
  measurement looping (research 44); module `cpuspeed` replaces it. If it still happens,
  keep the run: it would be a different cause.
- gamescope's `-r 60` only caps the game's own fullscreen mode. With the display module
  the cap is `[display] MaxFps` (default: refresh rate). Setting it to 0 is an uncapped
  run: say so first.
- Game pad tests: `uv run --no-project scripts/vpad.py serve work/vpad.fifo &` makes a
  virtual Xbox pad (system-wide: `echo quit > work/vpad.fifo` when done), `MM2_PROFILE=pad`
  has the bindings, `soak.py --pad work/vpad.fifo` drives through it. `[pad] RawTest=1`
  lets a test set raw axis values through `mm2fix.padraw` in the game folder.
- At the San Francisco cruise spawn a bus hits the car about 8 s in, and reversing from
  there strands it on a verge. Do not read either as a response to input.
- **One game instance at a time, frame-capped.** Two uncapped instances coincided with the
  owner's remote desktop stream dropping (same GPU encodes the stream). gamescope runs default to
  `-r 60`; uncap only for a deliberate frame-rate test and say so first.
- End a game with `pkill -x midtown2.exe` and let gamescope exit by itself: never kill
  gamescope (one stream drop coincided with that; research 12). When the owner has a
  session open for play-testing, do not end it or send it input: ask.
- A second instance also invalidates a running soak (focus, process matching). Use
  `MM2_PREFIX` for a second prefix only when nothing else is running.
- Sound works; music does not (research 36-38, 81: Wine 11 plays no DirectMusic style
  track, and all the game's music is style tracks). Never leave `[wine] NoMusic=0` in
  `work/mm2fix.ini` after a test: with Play Music ticked the game crashed at race load
  before module `music` (`[music] Guard`, research 81), and a run that leaves it on
  differs from what players get. The audio switches are the word at offset 0x14 of
  `players/player0.cfg`: bit 4 Music, 0x800 Ambience. Test aids in `[music]`:
  `TestBandFails`, `TestNoPerformance`, `TestClone` (a Clone for the game's music
  stream, so Wine 11.0 loads everything; its style track then plays only a stub).
- Pads need no profile any more: the `pad` module selects the Joystick controller type
  itself (`[pad] AutoSetup`). `MM2_PROFILE=cruise-max` is fine for the owner's sessions.
- "Vehicle N biffed." (also Opp, Cop, Ped) in the game's output is the game's own
  exception handler around each AI object's update: a fault was caught and the game went
  on. The `EXCEPTION` record just above it in `mm2fix.log` says where (research 43).
- Module `lod` (`[lod] Scale`, percent) multiplies the distances at which the game
  changes an object's version (research 67); on in the kit. It also wraps the car's draw
  (`GAME_CARMODEL_DRAW`): a car whose wheels the game has not placed (a parked police car
  not yet woken, at -415.5 58.9 -525.5 in San Francisco) is drawn in its lowest version,
  without wheels (research 111; `race -k ParkedPolice`).
- Module `worldguard` (on; research 111) leaves out draws of untransformed vertices while the
  world matrix is broken (NaN, or beyond `WORLD_LIMIT`); last in the module table, so its hooks
  run first. The log line "worldguard: broken world matrices from the game so far"; the first
  few give the game's call stack. `[worldguard] Guard=0` lets them through, `TestBreak=n`
  (test switch) breaks every n-th world matrix; `race -k WorldGuard`.
- Fast race start (research 90): module racesetup (test aid, `[racesetup] Enabled=1`, `Time`
  0-3, `Weather` 0-3, `Cops`/`Traffic`/`Pedestrians` percent) sets the race in the game's
  memory; `MM2_FAST=1 scripts/enter-race.sh` then needs only Quick Race and Go Drive.
  `drive()`, `spot.sh` and `bench.sh` use it unless a class needs the Races page
  (MM2_RACE, MM2_RACENAME, MM2_CITY). Race classes end the game when their script is done.
  Run each new class once; the full race level once per package (see memory, the owner).
  Never put `[racesetup]` into a live session's ini: it sets every race, so the owner
  could not start a rainy night (research 94). And an ini switch goes into the section
  already there: a second `[vkr]` section is not read.
- `scripts/enter-race.sh` takes `MM2_RACE` (cruise, blitz, checkpoint, circuit; the last
  two have opponents), `MM2_RACENAME` (clicks on the race name: Blitz 2 = Amazing Grace), `MM2_VEHICLE` (clicks on the vehicle page: -7 the VW New
  Beetle), `MM2_TIME` (-1 morning, 1 evening, 2 night),
  `MM2_WEATHER` (1 cloudy, 2 foggy, 3 raining) and `MM2_CITY` (1 London): clicks on the
  Races page. A change of city puts the page's sliders back to their defaults (police on,
  the owner): the script turns the police down after the city, time and weather
  (`races-page.png` shows it); `MM2_TRAFFIC=0` turns traffic all the way down there too (test
  runs: nothing bumps the car). Pedestrians and traffic are otherwise left as the page has them. `scripts/vkr-compare.sh <seconds> <name>` shows the same paused frame
  through our renderer and the game's; `scripts/vkr-menu.sh` goes race, menu, race.
  "STATE NOT REPRODUCED" in `mm2fix.log` names a drawing state our shaders lack.
- Module `scene` (off by default, `[scene] Enabled=1`) tells `vkr` what each draw
  belongs to (research 45); `[vkr] ShowKinds=1`, the file `mm2fix.kinds` tints the
  picture by kind. A class of moving objects it does not know is logged as
  "NOT IN THE TABLE": add its draw function to `g_known` in `src/modules/scene.c`.
  `scripts/sites.sh` dumps a frame with the code addresses behind every draw and prints
  the call tree (`tools/drawsites.py`): the way to find where the game draws something.
- `[vkr] Modern=1`, the menu or `scripts/ctl.sh <run> modern` switches our renderer to its
  modern mode (research 46: linear light, floating-point target, tone curve; shaders
  `modern.*`, `post.*`). It must keep looking like the original until an effect changes
  that on purpose: compare with `VKR_MODERN=1 scripts/vkr-compare.sh 1 <name>`. New
  effects go into the modern mode only; the original shaders stay as they are.
- The modern mode casts sun shadows (research 47; `[vkr] Shadows=0` or
  `scripts/ctl.sh <run> shadows` turns them off; they need `[scene] Enabled=1` and are
  absent in rain). `scripts/vkr-shadows.sh <name> [seconds ...]` shows them beside the
  game's flat ones at several stops. `vkr-compare.sh` turns them off for its
  like-for-like modern picture (`VKR_SHADOWS=1` keeps them). Beyond the shadow map's reach
  the darker side turned away from the sun fades out too (reach to three times it,
  research 93): far off the game's own light, as with the original renderer. A wall of the
  city in the shade takes the sunlit ground's light too (`city_wall` in `modern.frag`, both
  shade paths; `race -k WallShade`).
- Shadows of what is out of sight (research 49): `[vkr] KeepCasters=0` stops the
  renderer keeping the city's pieces for the shadow map, `[scene] Survey=0` stops module
  scene having nearby out-of-sight blocks drawn once. The line "shadow casters kept" in
  `mm2fix.log` has the numbers. One version of each block casts: the one the game draws now,
  else the finest known (`src/vkr/keepblock.h`, research 94; a kept coarse street cast
  onto the fine one), and while shadows are cast module scene has the game's quad batch
  drawn after each block (`[scene] BlockQuads=0`: once at the end, as the game does) so its
  quads belong to a block. `race -k KeptCasters`.
- The modern mode also has ambient occlusion (research 48; `[vkr] AmbientOcclusion=0`
  or `scripts/ctl.sh <run> ao`; `[vkr] AoShow=1` shows it alone).
  `VKR_TOGGLE=ao scripts/vkr-shadows.sh <name> [seconds ...]` takes with/without pictures;
  `vkr-compare.sh` turns it off together with the shadows.
- The modern mode's reflections (research 49; `[vkr] Reflections=0` or
  `scripts/ctl.sh <run> reflections`; `[vkr] ReflShow=1` shows them alone): wet roads
  only in rain (`MM2_WEATHER=3`), car paint and water always (from a probe of the
  surroundings, `[vkr] ReflShow=2` shows its six views); the game's painted-on car shine is
  left out with them (`[vkr] GameShine=1` keeps it). `VKR_TOGGLE=reflections
  scripts/vkr-shadows.sh` for with/without; off in `vkr-compare.sh` like the others.
- The modern mode's night lights (research 50; `[vkr] Lights=0` or
  `scripts/ctl.sh <run> lights`; `LightStrength` and `HeadlightStrength` in percent, `Headlights=0`, `DuskHeadlights`
  for the beams while the street lamps are not lit): street lamps (found through the game's
  glow draws and kept once seen) and headlight beams (the `c` key switches to the
  bumper camera, where the player's beam comes from the car's placement). Traffic the
  game does not draw (out of view) gets beams and tail lights from where the game has it
  (research 78; `[vkr] TrafficBehind=0` or `scripts/ctl.sh <run> traffic`; the log line
  "traffic not drawn"). `[vkr] SoftBeams=0` (or `scripts/ctl.sh <run> beam`)
  gives the beams their first shape, hard edges from beside the roof (research 80).
  All lights fade in and out instead of popping (research 91; `src/vkr/lightfade.h`,
  `[vkr] LightFade=0` or `scripts/ctl.sh <run> lightfade` for the old way; the log line
  "lights fading in or out"; `race -k LightFade`). Brake lights (the game's `fxltglowred`
  glow) and lamps knocked over switch at once (research 103: `instant`, `lf_drop`; the log
  line "switched at once, not faded").
- Lifting bridges (research 104): the game draws them through its root list after the city's
  frame (`GAME_BRIDGES_VT` slot +4, `0x577FF0`), with fog off and not while paused. Module
  scene wraps that slot (`[scene] Bridges`): their draws count as standing objects, the modern
  look fogs them, and while paused (Esc, F7) module scene draws the bridge objects of the last
  running frame itself. The ships are the same pattern (`GAME_SHIPS_VT`, `0x579820`), drawn
  by the game while paused: marked for fog only. The log line
  "lifting bridges and ships: draws given the fog ..."; `race -k LiftingBridges` (London, on the grass
  by a Thames bridge). Draws the scene module does not know show magenta with `[vkr]
  ShowKinds=1`: `scripts/sites.sh`-style dumps (`ctl.sh <run> dump` with `[d3dtrace]
  Enabled=1`) give their code addresses. `[vkr] ReportSiren=n` logs for n frames the
  police car's glows near the camera and the lights made from them (research 70);
  `[vkr] ReportCar=n` lists every piece of
  the car nearest the camera as we draw it and the lights near it (research 69);
  `[vkr] ReportGlows=n` lists every
  glow of n frames (place, size, texture name) in `mm2fix.log`.
  `MM2_TIME=2 VKR_TOGGLE=lights scripts/vkr-shadows.sh <name> [seconds ...]` for
  with/without; off in `vkr-compare.sh` like the others.
- Surface detail (research 52, 53; `[vkr] Detail=0`, `scripts/ctl.sh <run> detail`):
  `uv run --no-project --with numpy --with pillow tools/detailmaps.py work/game/mm2tex.ar
  work/maps [--sheet N]` makes a map per texture with a night twin (glass, height);
  `run-wine.sh` copies `work/maps` into the run as `mm2fix-maps` (`MM2_MAPS=off`: none;
  then the DLL's own maps are used: `src/mapgen` makes them from `mm2tex.ar` into
  `mm2fix-cache/maps` at the first start, research 55; a file `<name>.none` in
  `mm2fix-maps` means no map at all for that texture.
  The owner's corrections ship in the kit as `mm2fix-masks.bin`: committed as
  `packaging/mm2fix-masks.bin` (glass masks only, decided 2026-11-23); after a round of
  corrections make it anew with `tools/maskpack.py work/game/mm2tex.ar work/maps
  packaging/mm2fix-masks.bin` and commit it. `MM2_MASKS=1` puts it into a test run. After changing the generator:
  `build/host/mapgen maps work/game/mm2tex.ar <dir>` and `tools/mapcheck.py`).
  `tools/mapreview.py work/game/mm2tex.ar work/maps` serves the page for correcting the
  glass masks by hand (http://127.0.0.1:8765/, this machine only; boxes and colours).
  `tools/maptrain.py work/game/mm2tex.ar work/maps` trains and measures the experimental
  classifier on them (`detailmaps.py --model` uses it; not the default).
  `tools/maptrain2.py ... --apply` (needs `--with scikit-learn`) is the one in use: it
  keeps masks for the uncorrected textures in `work/maps/auto`, which `detailmaps.py`
  then uses; rerun both after a round of corrections.
  `tools/tex.py` reads the `.tex` files; `[vkr] DumpTextures=1` writes every texture the
  renderer gets to `mm2fix-tex/` in the run folder. All of it is game-derived: under
  `work/`, never published or sent anywhere. `[vkr] RainRings=0`: no rain rings.
- Ground grain (research 59; `[vkr] GroundDetail=0`, `scripts/ctl.sh <run> ground`):
  made-up fine detail on roads, pavements and grass in the modern mode;
  `VKR_TOGGLE=ground scripts/vkr-shadows.sh` for with/without.
- Module `freeze` (research 98): F7 or `scripts/ctl.sh <run> freeze` sets the game's own pause
  flag (`GAME_ROOT_PAUSED`) without its menu: the same frame with effects on and off; `race -k
  Freeze`.
- The F9 menu's Picture lines (research 106): race resolution (`[display] Width/Height`, saved
  there in `mm2fix-graphics.ini`; `-1` the game's own setting, 0 the screen's; applies at the
  next race), edge smoothing (`[vkr] Msaa`, 2 as shipped since 2026-11-29; the bench
  baselines `base-1280`/`base-2560` were taken at 4) and texture filtering (`Anisotropy`):
  both made at the renderer's start, saved the moment they change; the frame rate limit
  (`[display] MaxFps`, at once: `display_set_max_fps`; `race -k FrameLimit` goes to 30 and
  back, never to unlimited). While a change waits the
  panel shows an orange notice (`menu_set_notice`; log line "vkr: menu: notice:"). Module
  display decides what is a race (`display_in_race`), not the picture's width; a race size of
  another shape gets bars (`vkr_frame.present`).
- Keys of our renderer (research 60): F10 renderer on or off, F9 the settings menu
  (arrows or Page Up/Down choose, right/left or Home/End change, Enter saves; the mouse
  works too: left button more, right button less; last line saves to `mm2fix-graphics.ini` in
  the game folder, which wins over `mm2fix.ini`: a run folder that has one does not
  follow `work/mm2fix.ini` for those settings), F8 all effects off for the moment
  (file `mm2fix.plain`). F2 to F6 no longer do anything (F7: module freeze); the files `mm2fix.<name>`
  (`scripts/ctl.sh`) still switch single parts. Module `where` marks with F11.
- Ground maps and plants (research 60): `src/modules/vkr_ground.c` makes joints and
  wheel tracks from the game's ground pictures ("ground map for" in `mm2fix.log`);
  `[vkr] Joints` (cm), `TyreWear`, `Puddles`, `GrassDepth`, `Wind`, `PlantDetail`.
  The file `mm2fix.ground` switches all ground detail. `vkr-compare.sh` turns wind,
  joints and tracks off.
- `[vkr] Relief` (5 cm by default since research 60, the owner's choice; research 58; `scripts/ctl.sh <run> relief`): the
  marked windows sit back in the wall. Wavy edges with the game's 64-pixel textures.
- Module `warp` (test aid, `[warp] Enabled=1`, needs `scene`) puts the player's car
  somewhere: `scripts/ctl.sh <run> warp x y z [degrees]` (degrees: a turn from where the car points now, not a heading; world metres as in
  `mm2fix.status`; stand still first), or `VKR_WARP="x y z [degrees]"` for
  `scripts/vkr-shadows.sh` (`VKR_KEYS`, `VKR_KEY_EACH=Tab`: keys once, or before every
  picture; Tab steps the map: small, large, off). Take the car's height from the place's camera (`mm2fix.status`) less 2 m: the Golden Gate deck rises from 31 m mid-span to about 38 m near the south end, and a car put under it falls into the bay. A jump into water ends with the game putting the car back at
  the start. Places (San Francisco, cruise start at 40 0 153 facing -z):
  - **Water view** (the owner's spot, 2026-11-21): on the quay looking over the bay to
    the bridge. Camera there 62.7 2.5 80.5 looking along x 0.643, z 0.745; the car about
    6 m ahead of it, near 66.5 0.5 85: `warp 66.5 0.5 85 220` from the cruise start (40 faces the
    quay; research 107). The bay's water there: `race -k WaterColour`; its colour, depth and chop
    are `WATER_*` in `modern.frag` (the owner's choices A and D2).
  - 95 2 95 is in the bay (top-down view of the water for a moment).
  - 22 2 146 is on the boulevard among traffic.
  - **Chinatown** (the owner's spot, 2026-11-22): lantern lamps on both pavements, banners
    over the street. Camera there -770 42.4 -67 looking along -x; the car about 6 m ahead.
  - **Golden Gate** (the owner's mark, 2026-11-27; research 82): south end of the
    bridge, on the grass, looking over the Palace of Fine Arts at the city; the costliest
    view known (about 10,900 draws). Camera -1750.8 27.3 -759.6, heading 42; car warp
    `-1748.1 25.3 -756.5 222`. `scripts/spot.sh <run> ggb [ini]` (`MM2_TRAFFIC=0`: no traffic) starts a game, puts the
    car there, fails unless the camera is within 1 m and 4 degrees of the mark, and sets
    the picture beside the marked one (`<run>/ggb-vs-mark.png`). The benchmark place for
    the processor and graphics card from now on: `scripts/bench.sh <name> [place] [ini]`
    stands there 45 s, keeps the timing lines in `work/report/bench/<name>.txt` and a
    paused picture (baselines `base-1280`, `base-2560`, research 83).
- `[vkr] BatchCity` (on; research 83): the city's pieces drawn in groups of one state.
  `scripts/ctl.sh <run> batch` toggles it (the picture must not change; `race -k
  CityJoined`). Test aids: `[vkr] TestSkipCity` (bits 1 main, 2 shadow, 4 probe),
  `TestSkipCityCapture=1` (ceilings, the picture wrong), `ReportSources=n` (where the
  city's vertices come from). Optimizations that leave the picture alone are always on
  and get no menu line (the owner, 2026-11-27); new effects go into the F9 menu's
  "Enhanced options" column (`MENU_COLUMN`), off in the code; the kit switches the column on
  (0.9.1), a new effect stays off there until the owner decides. Their passes after the
  scene live in `src/vkr/vkr_vk_post.inc`. Motion vectors (research 84) are worked out
  only while one of them needs it; `[vkr] MotionShow=1` is their test view (red across,
  green up and down, magenta not known; `race -k MotionVectors`; shown by the chain's
  final pass: the plain one must not name a picture that a frame without enhanced
  options leaves unwritten, research 87). Temporal smoothing
  (`[vkr] Taa`, `TaaSharpen`; `scripts/ctl.sh <run> taa`; research 86) runs the chain
  compose, smoothing, final (`post.frag` compiled three times); `race -k
  TemporalSmoothing`, `-k ValidationEnhanced` (the layer with every enhanced option on).
  The camera effects (research 87, `src/vkr/vkr_vk_post2.inc`, plain logic in
  `src/vkr/camfx.h`, host test `test_camfx.c`) run in the same chain after smoothing,
  with or without it; the chain runs while any enhanced option is on. The lens (vignette,
  colour fringes, grain) was built and dropped (the owner's verdict: blurry, 2026-11-27).
  Bloom (`[vkr] Bloom`, `BloomStrength`; `scripts/ctl.sh <run> bloom`; `bloom.frag`,
  halvings and back up, added in the final pass): only light above a soft knee spreads
  (`camfx_bloom_part`, research 92); the chain's fourth channel carries the full
  luminance for the light meter; `race -k Bloom` (by day the colours stay, at night the
  lamps glow).
  Automatic exposure (`[vkr] AutoExposure`, `AutoExposureStrength`; `scripts/ctl.sh
  <run> exposure`): a small level of the bloom chain is read back two frames late, the
  meter and the eye's adaptation run on the processor (`camfx.h`); the log line
  "automatic exposure: the meter reads". The pause panel is part of the scene and
  darkens the meter; `race -k AutoExposure` stands at the mark unpaused, by day and night.
  Motion blur (`[vkr] MotionBlur`, `MotionBlurStrength` = the shutter; `scripts/ctl.sh
  <run> motionblur`; `mblur.frag`, depth-aware along each pixel's motion vector; it
  turns the motion vectors on); `race -k MotionBlur` drives off the mark twice (stop
  before a warp: a moving car keeps moving).
  Depth of field was built and dropped (the owner's verdict, 2026-11-27; research 87). `race -k ValidationEnhancedEach`
  switches each enhanced option on alone under the validation layer.
  The sky (`[vkr] Sky`, `SkyStrength`; `scripts/ctl.sh <run> sky`; research 88) is worked
  out in `modern.frag` (no pass of its own; also in the reflection probe's views) from
  `frame_ubo.enh[5]` to `[11]`, filled by `src/vkr/sky.h` (Preetham's clear sky, its
  brightness tied to the game's haze colour; since research 92 the sky keeps the game's
  colour and takes only the model's light, `sky_shaped`; host test `test_sky.c`; the static level
  checks that the shader's copy of its constants matches). Daylight is told from the
  colour of the light the frame takes for the sun (at night that is the moon, higher
  than the morning sun; the seam's `sun_travel`, `sun_color`, set whatever the shadows).
  With a low sun the game's dawn and dusk skies stay and only the sun's disc and glow
  are added. The log line "vkr: sky on, fog on in the last frame". `race -k Sky` (by day,
  facing the evening sun, at night). unittest's `-k` takes one pattern each: `-k Sky -k Fog`.
  The physical haze (research 88) was dropped (the owner: "dull and boring", 2026-11-27).
  Volumetric light (`[vkr] Volumetric`, `VolumetricStrength`; `scripts/ctl.sh <run> volumetric`;
  research 96): in the game's fog and rain only, `src/vkr/volume.h` (host test `test_volume.c`,
  the static level checks `post.frag`'s copy), added in the compose pass (`post.frag`
  COMPOSE, which now reads the depth and the light list): each light at a place scatters into
  the fog along the line of sight, a closed-form integral per light (no noise), beams cut by
  their cone and counted at 30 %; by day in fog the shaded fog loses the sun's share. The
  log line "vkr: volumetric light on in the last frame". `race -k Volumetric` (paused at the
  mark at night: in fog the fog glows, in clear weather nothing; at reach 100 % the far
  part gains less). The lamps' glows reach past the fog's end, fading (`[vkr]
  VolumetricReach`, 400 % in the kit; research 102: `vol_far`, `vol_seen` in `volume.h`,
  `frame_ubo.enh[13]`, the array now 14; the log line "the lamps' glows followed to ... m").
  The statistics line "places for lamps ..., the list cut at ... m" says whether the light
  places are what limits the lamps lit.
  The lens flare (`[vkr] Flare`, `FlareStrength`; `scripts/ctl.sh <run> flare`;
  research 97): `src/vkr/flare.h` (host test `test_flare.c`; the static level checks the
  ghosts' table in `post.frag`), `frame_ubo.enh[12]`: the processor
  puts the sun on the picture, the final pass (`post.frag` FINAL, which now reads the depth:
  is the sun hidden) draws the ghosts (a ring round the sun was dropped: "way too much"). Log line "vkr: lens flare on in the last
  frame". `race -k Flare` (the evening mark facing the sun: a ghost lighter; at night nothing).
  In its place the game's own fog is reshaped (`[vkr] Fog`, `FogStrength`, `FogLow`;
  `scripts/ctl.sh <run> fog`; research 95): `src/vkr/fog.h` (`fog_seen`, host test
  `test_fog.c`, the static level checks `modern.frag`'s copy), `frame_ubo.enh[3]`: clear
  for longer, closing in towards the fog's end, which stays hidden; from half the range back
  to the game's fog, which it is from three quarters on (`FOG_GAME_FROM`, `FOG_GAME_TO`,
  research 110: the game stops drawing the Golden Gate's deck there; `race -k PondMud`); in the game's fog and
  rain it is off. It acts only on draws the game fogs (the pause panel stays out).
  `race -k Fog` (paused at the mark: the far city clearer, near things not; in fog weather nothing).
  Race classes that pause at the mark (`paused_at_ggb`) and a few others run with `[vkr]
  TestStatsEvery=3` (statistics every 3 s) and wait for the lines (`wait_stats`) instead of a
  fixed 22 s (the owner, 2026-11-27: they lingered at the end).
  `race -k Colours` (research 92): unpaused at the mark at noon, each enhanced option alone
  and all on keep the game's colours (chroma: a pixel's largest channel less its smallest;
  `work/colours.py` is the same measurement with a table). The owner's measure for the
  enhanced options: realistic, but the original's vibrancy kept.
  Physical materials (`[vkr] Materials`, `MaterialShine`; `scripts/ctl.sh <run> materials`;
  research 89): `src/vkr/shaders/material.glsl` (included by `modern.frag`, as is
  `noise.glsl`; glslangValidator finds includes beside the file) from `frame_ubo.mat`,
  filled by `src/vkr/material.h` (GGX, Smith, Schlick, Karis' albedo fit; host test
  `test_material.c`; the static level checks the classes' values match). Metal and painted
  surfaces are told by texture name (`src/modules/vkr_texnames.h`, which now holds every
  name rule: water, glass, ground, plants too), the ground's and plants' parts by colour (grass by the colour as drawn, a ratio:
  research 92). On rough dielectrics the specular takes the surface's own colour
  (`mat_tint`, research 92). The sun's specular is as bright as the game's light at the place (the city's baked light
  varies; pi x the sun's colour overshot); the lamps make highlights on the ground only, capped (at
  full strength the night was 39 % brighter). Log line "vkr: materials on in the last
  frame". `race -k Materials` (paused at the mark by day, facing the evening sun, at night).
  `scripts/bench.sh` also records the graphics card's load.
- Comparison stills (research 82): `tools/render_stills.py` path-traces a frame dump in
  Blender (`nix develop .#gfx`), with the game's textures or upgraded content;
  `tools/frametexnames.py` names a dump's textures, `tools/stills_post.py` lays haze
  over a still; `scripts/stills.sh` makes the set. Upscaled textures and CC0
  materials stay in `work/`.
- Vulkan validation: `scripts/test.sh race -k Validation` (the layer comes from the
  flake; `MM2_VALIDATE=<file>` for `run-wine.sh` runs the game, not gamescope, under it).
  One invalid call is made on purpose (`[vkr] TestInvalid=1`) to show the layer listens.
  Messages about `vkMapMemory2KHR` and `vkFlushMappedMemoryRanges` are left out: our
  renderer calls neither (a static test checks that); anything else fails the test.
- `[vkr] TestFail=n` makes every n-th frame of our renderer fail on purpose
  (`race -k RendererFailures`).
- `scripts/gpu-cost.sh [name] [x y z degrees]` measures what each part of the modern
  look costs on the graphics card (three readings per row; refuses a busy card).
- `scripts/cpu-cost.sh <name> <race kind> ['sed']` stands at a race start and prints
  where the processor's time goes (`RACENAME=2` Amazing Grace, `GS=2560x1440 SCALE=3
  XOFF=320`, `PROFILE=1` records 12 s with `perf`); `scripts/cpu-funcs.sh <name>` then
  sums the profile per function of our DLL (research 76). Under Wine our DLL appears as
  "[JIT]" in perf; the log line "our DLL is at" gives its address. Compare the
  statistics lines' parts, not the frame rate alone, and run each pair back to back.
  `[vkr] TestTwice=1` sends each draw's data twice (what one call costs), `=2` none in the
  main pass (the ceiling of research 77); `[vkr] PushRepeats=1` sends every block again.
- Walls in one plane (research 64): `scripts/depth-experiment.sh`, `[vkr]
  TestDepth16=1` (a 16-bit depth buffer), `scripts/ctl.sh <run> layerwalls`, and
  `tools/depthfight.py <frame>` (the calculation on a dumped frame, which settled it).
- `MM2_GRAPHICS_INI=<file>` for `run-wine.sh` puts that file in place as what the menu
  saved. Synthetic key presses for the menu must last (down, a moment, up): an instant
  tap can fall between two looks at the keyboard.
- "LANE CHAIN SHORT" in `mm2fix.log` (module traffic, research 56) is a broken list of
  cars in a lane, caught and put right: keep that log, it is evidence for the cause.
  `[traffic] TestBreakLane=1` breaks one on purpose, `LaneGuard=0` lets the fault happen.
  `[traffic] CheckLanes=1` (diagnostic, off): every change of the lanes' chains is
  followed and checked, all lanes are swept once a second, and the first damage per lane
  is logged as "LANE CHECK" with the ring of changes before it (`traffic_check.c`,
  `lanecheck.h`); run it in drives meant to catch the cause.
- Rare in-race faults: `[hitch] Enabled=1` makes the game stutter on purpose once
  `mm2fix.hitch` exists in the game folder; `scripts/traffic-test.sh` drives with extra
  ini lines and prints the traffic module's lines.
- `WINEDEBUG=+d3d` or `+ddraw` logs reach hundreds of MB per minute. Keep such runs under a
  minute and delete the logs after extracting what you need.
- In zsh a command held in a variable is not word-split; use `sh -c` or a script.

- In Xvfb without the virtual desktop the game fails with "does not have a display adapter
  that meets the minimum requirements", because Xvfb cannot switch modes. Real desktops are
  untested.
- A killed run leaves `MM2.lock` in the game folder. Its effect is not isolated yet; the
  script deletes it before each run to keep runs comparable.
- Key presses and clicks go to the run's own display (Xvfb, or the nested gamescope
  window), never to the user's own windows; `run-wine.sh` refuses a display it does not know.
- `.ar` archives are Angel's `DAVE` format, not zip.
- Xvfb renders with llvmpipe. It is fine for "does it start, does it crash", useless for frame
  rate numbers. Measure performance on the real GPU (`MM2_DISPLAY=gamescope`).
- Screenshots are the only proof of what is on screen. Look at them before claiming a state.

## Our code (mm2fix)

- `scripts/build.sh` builds `mm2fix.dll`, `mm2launch.exe` and `dinput.dll` with MinGW.
  `run-wine.sh` copies them into the run's game folder and starts through the launcher
  when `build/` exists (`MM2_FIX=off` for the untouched game).
- The DLL refuses to patch anything unless the build string at `0x5C28FC` matches 3393.
- A module is one file in `src/modules` exporting an `mm2_module` (name, default, `init`,
  optional `tick`), listed in the table in `src/core/main.c`. `[name] Enabled=0` in
  `mm2fix.ini` turns it off; put a test ini at `work/mm2fix.ini`.
- Never read the game's memory through a pointer taken from the game without
  `mem_read` (core): it returns 0 instead of faulting. `IsBadReadPtr`, `VirtualQuery`
  and the like do not make a read safe (research 49: three crashes). Fixed addresses in
  the exe's own data are fine to read directly.
- Every new address goes into `src/core/game.h` with a comment saying how it was found.
  Code patches check the original bytes first and refuse on mismatch.
- `mm2fix.log` in the game folder holds our messages, the game's own debug output
  (`gamelog`), exception records (`crashlog`) and, on request, one frame of Direct3D draw
  calls with their state (`scripts/ctl.sh <name> trace`). The trace, the frame dump and module
  `where` need `[d3dtrace] Enabled=1` (off by default since research 63).
- The game's software renderer (`-blade`) is the reference for how a scene should look.
- `mm2fix.status` (module `telemetry`) carries tick, frame count and camera position;
  `scripts/soak.py` uses it to steer, to unstick the car and to tell a hang from a crash.
  Do not judge liveness from screenshots.
- Several modules may hook the same Direct3D vtable slot. Always go through
  `hook_vtable`, which installs each hook once per slot; a hand-rolled patch will loop.

## Tests

The suite is a pyramid; run the cheapest level that can show what you changed.

```sh
scripts/test.sh          # static: about 35 s, no game run. After every change
scripts/test.sh smoke    # + headless start to the menu in Xvfb: about 1.5 min. Before handing over
scripts/test.sh race     # + the drives in a gamescope window, one class after another: about 55 min. On demand
scripts/test.sh soak     # the 30-minute drive alone. Only on request, with a reason
scripts/test.sh race -k TrafficRemoval   # one class or test
```

- **static** builds without warnings, compares every module's `expect...[]` bytes and
  every address in `game.h` with the supported exe, checks the module table, the shipped
  `mm2fix.ini` (its defaults, that every menu line is a documented setting, the all-on
  preset), `map/manual.tsv` (also: no name taken from mm2hook), script syntax, that no
  script kills gamescope, that no game file is tracked (the masks file is the one
  exception, by name), the shader rules, and that `work/mm2fix.ini` holds no left-over
  test switch. It builds the kit and runs the Linux installer, and it builds and runs
  the host unit tests in `tests/host/` (each names its sources in a `sources:` line and
  prints `ok`; address and undefined-behaviour checkers on): plain logic belongs there.
- **smoke** runs the shipped settings: the DLL loads, every module installs, the menu
  comes up (through our renderer, on llvmpipe) and frames keep coming; one exception is
  raised on purpose so that "no EXCEPTION record" means something. Software rendering:
  no statement about races or frame rate.
- **race** classes: `FreeRoam`, `TrafficRemoval`, `LaneChain`, `OwnRenderer`,
  `SunShadows`, `ShippedDefaults` (the kit's original-look file, then the look switched
  on part by part), `Mirror` (the rear mirror's view and the road view keep their own fog),
  `DetailDistance` (module lod), `SirenLights` (a police light bar's lamps as lights), `LightFade` (at night at the start: lights come on faint, without the fade at full strength), `CityJoined` (the city's draws joined at the Golden Gate mark: same picture, fewer calls, less time), `MotionVectors` (the test view standing and driving at the mark), `TemporalSmoothing`, `ValidationEnhanced`, `Bloom` (by day the colours stay, at night the dark round the lamps lighter), `AutoExposure` (by day as before, at night brighter within the limit), `MotionBlur` (driving off the mark: the ground near the camera smeared, the car not), `Sky` (paused at the mark by day: the sky changes, darker and bluer overhead, off again as before; the evening sun's glow; the night sky unchanged), `Fog` (paused at the mark: the far city clearer with the fog reshaped, near things not; in fog weather nothing changes), `Volumetric` (paused at the mark at night: in fog the fog round the lights glows, in clear weather nothing changes), `Flare` (the evening mark facing the sun: a ghost lighter; at night nothing), `Freeze` (module freeze at the mark: the frozen picture stands, frames keep coming, an effect shows on it, it runs again), `TextureSlots` (the city loaded three times in one game: the texture slots in use do not grow; research 99), `CableLights` (night, rain, on the bridge deck without traffic: the cable lights round by their model; research 100), `KnockedLamp` (night, no traffic: a street lamp run over goes dark; research 101), `Colours` (unpaused at the mark: each enhanced option and all of them keep the game's colours), `WallShade` (paused on the boulevard: a city wall in the shade lighter and less blue than the ground's shade), `KeptCasters` (the mark, then the Marina, paused: the street not shaded by a kept coarse version of itself), `Materials` (paused at the mark: the asphalt shines towards the noon sun, the metal pole mirrors the sky, nothing burns out by day or at night, off again as before; the road towards the evening sun), `ValidationEnhancedEach` (the layer with each enhanced option on alone, then all), `SirenBehind` (the bar of a car
  that is not drawn, read from the game, and its headlights strobing; research 79), `TrafficBehind` (beams of traffic not drawn;
  research 78), `RaceWithOpponents` (a checkpoint race: the HUD's
  pieces enlarged by us, not by DirectDraw; research 73), `TexturesRefused` (a texture
  the renderer refuses is drawn white and retried once a second; research 74),
  `CarHalves` (a car's two halves lit alike: the evening start with the Beetle),
  `DisplayAndHud`, `SetResolution` and `CopyToWindow` (window, HUD, the picture ours and
  not the key colour; with `[display] Width/Height` set; with `[vkr] CopyToWindow=1`),
  `GameSettingResolution` and `AboveWindowResolution` (`Width=-1`: the game's 640x480 drawn by
  us; 1920x1440 in the 1280x960 window), `ResolutionMenu` (the F9 menu's resolution changed
  between two races: bars, a click through them, the orange notice; research 106),
  `ValidationBars` (the layer at 1280x720 with bars), `FrameLimit` (the menu's frame limit to 30
  and back), `WaterColour` (the bay keeps the game's teal; research 107), `TunnelCeiling` (the Golden Gate
  turnaround tunnel: the ceiling takes no mirror with the materials on; research 108), `ParkedPolice` (police on, 293 m from the
  parked police car: no broken matrix reaches the device; research 111), `WorldGuard` (the test
  switch: sheets without the guard, none with it), `PondMud`
  (the pond by the Golden Gate: its muddy shore stays brown with ground detail and materials,
  and the bridge's cut end stays in the fog with the reshaped fog; research 109, 110), `MenuKeys` (the F9 menu's
  keys stay the menu's; saving), `NoVulkan` (`MM2_NO_VULKAN=1`: the game finds no
  driver), `PadDrive` (a virtual pad, system-wide while it runs), `Validation` and
  `ValidationOriginalLook` (the Vulkan validation layer on the modern look and on the
  shipped settings), `RendererFailures` (frames failing on purpose), `GameMemoryReads`, `MusicOn` (Music
  ticked, `NoMusic=0`: a band that did not load and no DirectMusic performance at all,
  each skipped; research 81).
  The cost limits in them mean something only while nothing else uses the graphics card.
- `race -k GameMemoryReads` is the test for faults in our reads of the game's memory:
  run it after touching anything that walks the game's lists or tables.
- **race** and **soak** open a game window on the desktop. While another game instance
  runs they fail with "NOT RUN" (a skip would read as a pass). They put their own ini in
  place and restore `work/mm2fix.ini`.
- A new code patch needs nothing extra for the static level as long as it follows the
  pattern `static const BYTE expect[...] = {...}` next to its `GAME_...` address. A fix
  for something that happens in a race gets a class in `tests/test_race.py`; if the
  fault is rare, add a test switch that sets up the state (see `[traffic] TestOnRoad`,
  module `hitch`) instead of a longer drive.
- Test switches and test-aid modules are off by default and stay out of
  `packaging/mm2fix.ini` (the static level checks both).

## How we work (revised 2026-11-23, after the review in research 63)

The first four days showed where the method leaked. These rules close the leaks; they
rank above habit.

1. **Test first.** Before a fix or a feature: the test that fails without it. Order of
   preference: a host unit test of the plain logic (static level: `tests/host/`, built
   and run by `test_static.py`), a log line a race class asserts, a picture compared by
   numbers. Only then the change. A thing that cannot be tested gets a test switch that
   sets its state up (the `[traffic] TestOnRoad` pattern), not a longer drive.
2. **A feature is not done until it has its safety net**: a switch, a default in
   `packaging/mm2fix.ini`, a line in the kit's readme, and a test that would notice it
   breaking. No next feature before that. Skipped tests are not passes: a race class
   that could not reach its state fails.
3. **Guard first when touching the game.** Any read through a pointer of the game's goes
   through `mem_read` from the first line written, hooks are installed through
   `hook_vtable` (which stores the original before the slot goes live), and every new
   patch site has its `expect...[]` bytes beside a `GAME_` address so the static level
   checks it.
4. **Pictures: agree on the target before building.** For anything judged by eye, first
   show the owner two or three stills of different approaches (or ask for a reference
   picture) and build the one chosen. Never tune by live trial with the owner watching
   more than once per effect.
5. **More than one graphics card sees every shader change.** The owner's second machine
   has an Nvidia card; this one AMD. Before a shader change is called done: the Vulkan
   validation layer is clean for our renderer (`scripts/test.sh race -k Validation`),
   and the change is in a kit the owner has tried on the Nvidia machine, or it is said
   plainly that this is still owed. In shaders: screen differences only at the top of
   `main`, no sine-based hashes for places in the world (whole-number hashes), no
   normalising of a vector that can be zero.
6. **Measure cost on the graphics card, not only on the processor.** Every effect's entry
   in research says what it costs in GPU load at a named place and size
   (`scripts/gpu-cost.sh`), next to the CPU milliseconds.
7. **One cheap experiment before a workaround.** When a fault has a hypothesis that one
   setting can test (a depth format, a switch), run that first and record it, before
   writing code around the fault.
8. **Evidence is kept.** Every run that shows something gets a name of its own; nothing
   that is cited in research is overwritten by a later run. Logs that show a fault are
   copied to `work/report/` at once.
9. **Documents move with the code, in the same commit**: `CHANGELOG.md`, the README's
   status and step table, `packaging/README.txt` and `mm2fix.ini`, this file, and the
   finding in `docs/research.md`. A statement that became false is corrected where it
   stands, not only contradicted further down. The static level checks the ones it can
   (keys, defaults, counts).
10. **Say what a step displaces.** When the owner sets a priority, say in one line what
    waits because of it, and keep the README's "Next" list true.
11. **Files stay small enough to read.** A module file over about 800 lines is split by
    job (as `vkr_menu.c`, `vkr_ground.c`, or as parts included by the module's main file
    where they share its state: the `vkr_*.inc` files; the tests read both kinds); the seam `src/vkr/vkr.h` gets a field for what
    it carries, never a value hidden in another field.
12. **Nothing personal in the repository**: no description of the owner's machines beyond
    what a finding needs (graphics card vendor, operating system), no network or remote
    access set-up, no names.

## The map

`map/functions.tsv` is our map of the exe: address, size, name, provenance, note. It is
generated by `uv run --no-project tools/buildmap.py` from the Ghidra export plus
`map/manual.tsv`. Put every function or global you identify into `map/manual.tsv` with a
note on how you know. Decompiler output and disassembly are derived from the game and
stay under `work/`.

## Working method

- The crash after minutes of driving that started the project was never reproduced here.
  The owner has not had it since the first kit and takes it as solved (reported,
  2026-11-23; their guess: the enlarged heap). Reaching the menu or the start of a race
  still proves nothing about stability; a drive does.
- Keep tests short: a few minutes aimed at one question. Four 30-minute soaks (see
  research) showed no crash; run another long one only for a concrete reason and say why.
- Reproduce first. For each problem: a named run that shows it, then the fix, then the same
  run showing it gone. Record the result in `docs/research.md` and move the item from
  "reported" to "reproduced".
- Addresses in notes and code are virtual addresses in the 3393 exe. Disassemble with
  `rizin work/game/midtown2.exe`. Names come from our own map (RTTI, assert strings, analysis).
- Keep fixes switchable (config file) so a regression can be bisected by turning them off.
- A later goal is upgraded textures and models (see `docs/research.md`, Assets). Keep the
  original assets extractable and never rewrite the original archives; replacements go in as
  overrides.
- Both platforms count in the code: nothing may be written so that it only works under
  Wine. But nothing is tested on real Windows for now (the owner, 2026-11-23): both of the
  owner's machines run NixOS (this one with an AMD card, the other with an Nvidia card),
  and the Steam Deck runs Proton. Do not write that something works on Windows.
- For parallel work packages use the herdr skill as described in the user's global
  instructions.
- Commit after each finished step, with its tests. Push only when the owner says so.
- Versions: the number is in `VERSION` (`scripts/version.sh` adds the commit to builds that
  are not the tagged version; the DLL logs it, the kit's readme names it). A release: raise
  `VERSION`, give the changelog's newest section that number and the date, commit, tag
  `v<number>` (annotated) and, when the owner says so, push the tag on its own (GitHub starts no
  run for more than three tags at once); `.github/workflows/kit.yml` then checks the tag
  against `VERSION`, runs the static level without game files, builds the kit and publishes it
  as the release. 0.2 to 0.8 were given afterwards to steps of the history (tags on old commits).
- Commits in this repository use the owner's GitHub no-reply address, set in the local git
  config (`git config user.email` must end in `@users.noreply.github.com`). Check it before
  the first commit in a fresh clone or worktree; never commit with any other address.
