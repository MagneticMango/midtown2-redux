# Changelog

What mm2fix changes for a player. Evidence for each entry is in `docs/research.md`
(finding numbers in brackets). Everything was tested under Wine 11 on Linux in a nested
gamescope session. **Nothing has been run on Windows yet.**

## 0.1 (2026-11-20): first playable milestone

Input: Midtown Madness 2 "RIP version", exe build 3393. The game's files are not modified;
`mm2launch.exe` loads `mm2fix.dll` into the game, and every item below has a switch in
`mm2fix.ini`.

### Fixes

- **See-through cars and buildings.** The depth buffer is created in the picture's real
  size where the display does not switch resolution (gamescope, Steam Deck style
  set-ups). Module `zbuffer`. [8]
- **Race load hanging with sound on, and the freeze when ticking "Play Music"** (Wine).
  The cause is Wine's MIDI driver unload, which never returns on machines without MIDI
  devices; that one request is now answered by the fix. Module `audio`,
  `[wine] MidiUnloadFix`. [7, 35, 36]
- **Game frozen for good after losing focus.** The game is woken up when it is paused and
  no other application is in front. Module `focus`. [24]
- **No sound, or sound on the wrong output.** The game opens the system's default sound
  device instead of its own pick. Module `audio`. [34]
- **Loading picture stuck in the top-left corner** at higher resolutions (with `display`). [26]

### Features

- **Game pads without set-up** (XInput, Xbox-style). Analog steering, throttle on the
  right trigger, brake on the left, A handbrake, B horn, X camera, Y map. The game's
  Joystick controller type is selected automatically while a pad is connected. Module
  `pad`, `[pad] AutoSetup`. [29, 39]
- **Menus with the pad.** Left stick moves a pointer, A clicks, B goes back; in a race
  Start opens the menu, the d-pad moves through it, A picks. `[pad] Menus`. [32, 33]
- **Full window size and widescreen** (off by default: `[display] Enabled=1`). Borderless
  window, menus scaled, races rendered at the real resolution (checked at 1280x960 and
  1920x1080), frame rate limited to the display's refresh rate (`MaxFps`). [13, 25, 28]
- **HUD scaled to the resolution** (off by default: `[hud] Enabled=1`), size adjustable
  with `SizePercent` (default 60). [30]
- **Larger game heap**: 256 MB instead of 32 MB (`[heap] SizeMB`). Headroom; no run came
  near the original limit. [16, 23]
- **Diagnostics**: `mm2fix.log` with the game's own debug output, exception records with
  stack, a dump of the stuck thread when the game hangs, a status file with position,
  frame count and heap use, and on request one frame of Direct3D draw calls. Modules
  `gamelog`, `crashlog`, `hangwatch`, `telemetry`, `d3dtrace`.
- **Patch kit** (`scripts/package.sh`): DLL, launcher, commented `mm2fix.ini`, readme,
  installers for Linux and Windows. No game bytes; the installers verify the exe by
  sha256 and refuse an unknown one. [31]

### Tooling

- Scripted runs under Wine in Xvfb or gamescope, with screenshots and remote control
  (`scripts/run-wine.sh`, `ctl.sh`, `enter-race.sh`).
- Unattended test driver that follows the city's lanes (`scripts/soak.py`), virtual game
  pad (`scripts/vpad.py`).
- Readers for the game's archives (`tools/dave.py`) and AI road map (`tools/bai.py`).
- Our own map of the exe (`map/`), built from Ghidra analysis plus hand-established names.

### Known problems

- **Music does not play.** Under Wine the launcher starts the game with `-nomusic`, which
  is safe. With `[wine] NoMusic=0` and Play Music ticked the game crashes at race load. [37, 38]
- **The crash while driving that started this project was not reproduced**: four
  30-minute unattended runs, no crash. No entry above is proven to be its cure. [11]
- The game sometimes stalls at start without a window (2 of 14 starts on one day); start
  it again. Cause unknown. [20, 27]
- HUD: the "Check: 0/11" text is not scaled; dashboard view, full-screen map and
  widescreen are unchecked. The loading picture is stretched on widescreen.
- Pad: both triggers together cancel out with the stock bindings (bind Throttle and
  Brakes to the triggers themselves to avoid it); no pad pointer in the in-race menu;
  keyboard driving with a pad plugged in needs `[pad] AutoSetup=0`.
- Untested: Windows 10/11, Steam Deck, Proton, Steam Input, London, multiplayer, sessions
  longer than 30 minutes, 1440p and 4K.
