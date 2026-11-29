# Research: why Midtown Madness 2 is hard to play today

State as of 2026-11-23. Every finding carries one of three labels:

- **Reproduced**: seen on this project's machine (NixOS, Wine 11.0 wow64; Xvfb for
  starts, a nested gamescope window on an AMD card for races).
- **Reported**: stated by a named source; not yet reproduced here.
- **Hypothesis**: our reading; needs a test.

Races and free roam run here; the findings below are numbered in the order they were
made, so the early ones describe a state that later ones changed. The crash while driving
that started the project was never reproduced here; the owner has not had it since the
first kit and takes it as solved (reported, 2026-11-23). Finding 63 is a review of the
whole and what it changed.

## The downloads

All six files come from the MyAbandonware page for the game. Game executables carry a build
string (`Angel: <build> / <date>`), which is how the builds are told apart.

| Download | What it contains | Exe build |
|---|---|---|
| RIP version | Installed game folder, cracked exe, no extras | 3393 (Nov 3 2000) |
| Preinstalled | Same game files as the RIP plus dgVoodoo2, IPXWrapper, DirectPlay and launcher scripts | 3393, byte-identical exe to the RIP |
| ISO version | Nero image of the retail CD, installer, SafeDisc files, a `crack/` folder | 3390 (Aug 27 2000), version 1.0 |
| XP patch | Microsoft's `mm2xppat.exe`: replaces `midtown2.exe` and `midtown2.icd` only, sets version 2.01 | Encrypted, so the build string is unreadable. PE timestamp is Nov 3 2000, which matches 3393 (hypothesis) |
| NoCD | A single cracked exe with an extra PE section of unknown origin | 3393 |
| Mods/cities/cars | Add-on content, no engine files | n/a |

`midtown2.icd` is the SafeDisc-encrypted game exe; the cracked `midtown2.exe` in the RIP has
the same section layout without the encryption. The RIP's `.icd` and the XP patch's `.icd`
have different hashes; why is not known.

**Chosen base: the RIP version.** Reasons:

- Its exe is build 3393, the only build the community hook (mm2hook) supports. mm2hook's
  `src/mm2.h` marks 3393 as supported and 3390 (the CD's 1.0) as "don't see a point in
  supporting this".
- It has no SafeDisc, which cannot run on Windows 10/11 or Wine at all.
- It is a plain folder: no installer, no registry dependency for unpacking.
- The preinstalled download has the same exe and data, so a patch for the RIP also applies to
  it once its bundled third-party DLLs are set aside.

Data files: `mm2core.ar` and `mm2tex.ar` are identical across RIP, preinstalled and ISO. The
RIP's `mm2aud.ar` and `mm2audex.ar` have the same size as the ISO's but different hashes (they
were touched in 2016); what changed is not yet known.

### Hashes of the supported input (sha256)

| File | sha256 |
|---|---|
| `Midtown-Madness-2_Win_EN_RIP-Version.zip` | `9c4f90737828061b34829e927390f87ecb96197c48e4a1326d49ed9966259b7c` |
| `midtown2.exe` (build 3393, cracked) | `4f24cf2d1ee4f883fc005f875ca0226653a74a8cbef00a871cd1acf7d5174eb0` |
| `mm2core.ar` | `d4768421c7435faba1e17773a39053227deb87ffbcbba2931cf47b061c21505e` |
| `mm2tex.ar` | `5d24906bebf634804804d1108bd7307a96f80d1530ad35d81b5765ca1961a42b` |
| `mm2aud.ar` | `d3e28d0319d21b4c9ccee1cf2744dc2a00dbe13ce6c5ffca7ed023257e3bd788` |
| `mm2audex.ar` | `4b6acadd79f267c80d3ab8b989ac1322d5f806630f4b432df804e6f545e198d7` |
| `blade.dll` | `93a83c06273c93a9c846cc474e17441034a3fb2227a5f855af6e17bb7bf6ffb5` |
| `mmlang.dll` | `1726d4848e7c6bd879fad808618981ae81f9bf9f99884f1681916e4e2d38ac0a` |

Reference only (not supported inputs): preinstalled zip `dd058d83…7a843`, ISO zip
`5179c65c…5e604`, ISO 1.0 crack exe `93afb6c0…f98a2`, NoCD exe `a71978d3…e0e68`.

## How the game is built

- 32-bit Windows exe from 2000, Angel Game Engine (AGE), image base `0x400000`, not relocatable.
- Imports: `DDRAW` (loaded at run time), `DINPUT`, `DSOUND`, `DPLAYX`, `WINMM`. Rendering is
  DirectDraw plus Direct3D 7 (`IDirect3D7`, `DrawPrimitiveStrided`), with a software
  rasteriser in `blade.dll` (`-blade`, the "Safe Mode" shortcut).
- Game data sits in four `.ar` archives in Angel's own `DAVE` container format (not zip; 7z
  cannot open them). mm2hook shows that loose files in a folder can override
  archive contents.
- Command-line switches, from the string tables next to the code that parses them (not
  all tried): renderer `-ref -blade -bladed -swage -sw -sysmem -triple -nomultitexture
  -nomt -novblank -nohwtnl -tex32 -primary -display -single -window -max -fs -fullscreen
  -width -height -cdepth -zdepth`; start-up `-nomovie -nolog -nolockcheck -noime -archive
  -checkalloc -level -car`; audio `-noaudio -nosoundfx`; `-config` redetects video.
- `gfxconf.dat` caches the detected video devices and the list of allowed resolutions.
  `badvideo.txt` is a blacklist of old cards by PCI id.

## Findings

### Reproduced here

1. **"Your machine does not have a display adapter that meets the minimum requirements."**
   Seen in headless Xvfb only, which cannot switch display modes at all: the video
   autodetect calls `SetDisplayMode`, Wine answers `80004001`, and the game gives up before
   the menu. Inside a Wine virtual desktop, where mode switches are emulated, the same
   build reaches the menu. The same message is reported by Windows 10 users, and the
   project owner reports the game normally starts under Wine on a real desktop. Whether
   this failure happens on any real desktop or on the Steam Deck is untested.
2. **Video memory overflows.** The game logs `Total video memory: -614401`: it reads the
   amount into a signed 32-bit number, and a modern card's memory does not fit.
   Whether this later disables features or textures is not yet known.
3. **Resolution list is capped.** The game logs `Max display resolution restricted to
   1600 x 1200`, and only offers modes from its own detection pass.
4. **A killed run leaves `MM2.lock` behind.** What the lock does on the next start was not
   isolated here. The game's README (3.01) says a troubleshooting document opens on the
   next start after a crash.
5. **EULA dialog on first start** in a fresh prefix (state lives in the registry).
6. **It does start.** Wine 11.0 with built-in wined3d, no wrappers: intro skipped with
   `-nomovie`, archives load, DirectSound initialises, the menu renders at 640x480.

7. **Race load hangs with sound on: located, worked around** (Wine 11, PipeWire).
   Reproduced three times out of three; with `-noaudio` the race loads.
   - Where: our `hangwatch` module dumped the stuck main thread. It is in the game's
     DirectMusic set-up (game `0x5160F1`, reached from the function that checks the
     `nomusic` switch at `0x433F40`), inside Wine's `dmime.dll` -> `dmusic.dll` ->
     `winmm.dll` -> `mmdevapi.dll`, waiting on something that never comes, while a Wine
     audio thread spins. Wine's old bug 21249 for this game was in the same DirectMusic
     area.
   - Workaround, verified: `-nomusic` keeps sound effects and the race loads. The
     launcher adds it by itself when it runs under Wine (`[wine] NoMusic=0` disables).
   - Open: what exactly DirectMusic plays in this game (so what is missing under Wine),
     whether sound is actually audible (only checked that nothing hangs), whether the
     hang also happens on Proton or with other audio back ends, and a real fix.
8. **Geometry renders see-through: cause found and fixed** (module `zbuffer`). Car wheels
   showed through bodies and, in races, distant objects through near buildings.
   - Cause: the game sizes its Z-buffer from the display mode it asked for (640x480 in the
     menus). Under gamescope, and anywhere else the mode switch is not real, the back
     buffer keeps the true display size (1280x960 in our runs). Wine drops a Z-buffer that
     is smaller than the render target, so nothing is depth-tested, although the game's
     depth render states are all correct (enable 1, write 1, less-or-equal).
   - How it was found: the game's own software renderer (`-blade`) draws the same screen
     solid, which proved the scene data is fine. A frame trace from our `d3dtrace` module
     showed correct depth state, a sane projection (near 1, far 101) and no translucent
     materials. Running with a 640x480 display made the car solid, which isolated the size
     mismatch.
   - Ruled out on the way: Z-buffer bit depth (`-zdepth 32`), colour and texture depth
     (`-cdepth 32 -tex32`), hardware T&L (`-nohwtnl`), alpha blending of opaque surfaces.
   - Fix: at the single call that creates the Z-buffer (`0x4A9C0E`), request the render
     target's actual size. Verified by screenshot at 1280x960: the car is solid.
   - Not yet checked: in a race; under Xvfb with Wine's virtual desktop; on Windows, where
     real mode switches make the sizes match and the module should do nothing.
   - Side finding: cars get a second, additive reflection pass (environment texture,
     camera-space-normal texture coordinates, strength from the material's shininess).
     That is by design and gives the glossy look.
9. **No mode-switch failure under gamescope.** The game starts in a nested gamescope
   session without Wine's virtual desktop, which is the Steam Deck's setup. The menu draws
   at 640x480 in the corner of the larger surface; the race view likewise.
10. **Menu and race are reachable by script.** Mouse clicks at fixed window coordinates
   (Quick Race, then Go Drive) get from the main menu into a race; arrow keys drive.

11. **Soak 1: 30 minutes without a crash.** Quick Race (blitz), San Francisco, sound off,
   60 fps cap, 640x480 16-bit, `zbuffer` fix on, feedback-driven driver: 15.9 km driven,
   175 back-outs, 24 race restarts, no exceptions recorded, memory flat at 213 MB. The
   crash the project owner knows does not show up under these conditions. Untested
   suspects: sound on, uncapped or high frame rates, London, cruise mode with dense
   traffic, native resolution, opening the in-race menu, losing focus (the owner
   remembers crashes around menus and tabbing out, but also without either).
    **Soak 2: 30 minutes without a crash**, same race with sound on (`-nomusic`) and the
   in-race menu opened and closed every 90 seconds: 12.9 km, 30 restarts, 19 menu cycles,
   no exceptions.
    **Soak 3: 30 minutes without a crash**, same race with every graphics option at
   maximum (`MM2_PROFILE=max`), sound on, menu every 90 seconds, 640x480: 12.8 km, no
   exceptions, heap flat at 13.3 MB.
    Correction to soaks 2 and 3: a second Escape does not close the in-race menu, so
   each of the 19 menu openings left the menu up until the driver's stuck handler clicked
   Restart Race about 25 seconds later. The menu was exercised; the driving time was
   roughly a third shorter than 30 minutes. From soak 4 on the driver closes the menu
   with its Resume Driving button.
    **Soak 4: 30 minutes without a crash** in the configuration the owner plays: free
   roam (cruise) in San Francisco, every graphics option and all three densities at
   maximum, 1280x960 through the `display` module, sound on (`-nomusic`), not frame-capped
   (about 94 fps on average, see finding 25),
   lane-following driver, in-race menu opened and closed 19 times. 15.9 km, 30 unsticks,
   2 restarts, no exceptions, heap flat at 17.7 MB, process memory flat at 256 MB.
   About 69 % of the time within 6 m of the lane centre.
12. **Two uncapped game instances disturb the desktop stream.** The project owner's
   remote desktop session dropped three times while two instances rendered uncapped on the GPU
   that also encodes the stream; no drops with one instance. Not proven, but runs are now
   one at a time and capped at 60 fps by default.
   Later the drops turned out to have nothing to do with the game: the owner found the
   cause in their own set-up (reported, 2026-11-22). What stays from it as a rule: one
   instance, frame-capped; and a game is ended with `pkill -x midtown2.exe`, letting
   gamescope exit by itself (one earlier drop coincided with killing both together; a
   static test now refuses a script that kills gamescope).

13. **Display module works on gamescope** (`display`, off by default). The game runs in a
   borderless window; menus render at 640x480 and are scaled to the screen; races render
   at the desktop size (1280x960 in the test) through the game's own windowed present
   path; mode switches are swallowed; mouse positions are scaled back for the menus.
   Verified by screenshots and by clicking through the scaled menus into a race. Not yet
   checked: widescreen sizes (field of view, HUD placement), 1080p/1440p/4K, Xvfb,
   Windows, a long run.
14. **Loading screen background does not scale.** At a race resolution above 640x480 the
   loading picture sits in the top-left corner while the progress bar is placed for the
   full size (seen by the project owner at 1280x960). To fix.
15. **HUD text and gauges keep their pixel size** at higher resolutions, so they shrink
   relative to the picture. To decide: scale them or leave as is.

16. **The game heap is one fixed 32 MB block**, sized by a constant at `0x4015D7`. A race
   uses 10.7 MB of it at the start on default detail and 13.3 MB with every graphics
   option at maximum. Telemetry now logs heap use. The `heap` module can enlarge the
   block (256 MB default when on; the limit is the 32-bit program's 2 GB address space,
   the exe has no large-address flag). Whether the heap ever fills during play is what
   the maximum-detail soaks are for.
17. **Screenshots through the X window go stale under gamescope** (seconds behind, or
   stuck). `ctl.sh shot` now asks gamescope itself for the picture.
18. **Menu lists cannot be chosen with the mouse in our automation**; arrow keys and
   Return work. Not checked by hand, so it may be an artefact of synthetic input.

19. **Heap use depends on the mode, and does not grow in a blitz race.** Maximum detail:
   13.3 MB in the blitz race for the whole 30 minutes; 17.6 MB in free roam (cruise) with
   pedestrian, traffic and police density at maximum, of 32 MB.
20. **The game sometimes stalls at start** (2 of 6 starts in a row on 2026-11-20): the
   process runs, no window appears, and the game's log stops after "VTUNE 3.0 not
   detected", before the "Avail Phys" line. Seen with and without a wait after the
   previous session ended; the same settings started fine on the next try. Cause unknown.
   A stalled run is kept in `work/run/cruise-starthang`.
21. **The city's road map can be read** (`tools/bai.py`, from `city/<name>.bai` in
   `mm2core.ar`, extracted with `tools/dave.py`): 379 roads for San Francisco with lane
   centre lines in driving direction. `scripts/soak.py --roads` follows them with key
   presses. First trial in free roam: 1.9 km in 3 minutes, never stuck, median 1 to 3 m
   from the lane centre.
22. **The in-race menu scales with the resolution**, the front-end menus and the loading
   screen do not (the `display` module scales the former; the loading background is
   still open).

23. **The enlarged heap works**: with `[heap] SizeMB` at 256 and at 512 the game starts,
   loads free roam at maximum detail and drives (90-second runs each, 2026-11-20,
   telemetry shows 17.7 of 255 and of 511 MB). The module is now on by default at
   256 MB. No run so far has come near the original 32 MB, so this is headroom (and
   room for later asset upgrades), not a fix for an observed failure.

24. **Losing focus can freeze the game for good** (reproduced 2026-11-20, gamescope,
   Wine 11). The game pauses while it is not the active application: its window procedure
   (`0x4A88F0`) sets bit 2 of `0x683114` on `WM_ACTIVATEAPP(FALSE)` and the message loop
   (`0x4A9110`) then blocks in `GetMessage` until `WM_ACTIVATEAPP(TRUE)` clears it. When
   another window (a Wine notepad) took the foreground and was closed again, the second
   message never arrived. In the game's own fullscreen mode it stayed frozen on its last
   frame even after a click on its window; with the `display` module a click woke it.
   No exception in either case: a freeze, not a crash. Fix: module `focus` sends the
   missing activation when the game is paused and no other application is in front.
   Same test after the fix, both modes: three focus losses, the game resumes about half
   a second after the other window closes. Whether this is the owner's "crash when
   tabbing out" is a hypothesis; real alt-tab on a desktop compositor is untested.
25. **With the `display` module the game was not frame-capped.** The scaled windowed copy
   does not wait for the display, and gamescope's `-r 60` does not throttle it: 380 to
   500 counted frames per second standing still, about 94 on average in soak 4. The
   module now limits frames (`[display] MaxFps`, default the display's refresh rate,
   0 = none); measured 57 to 60 per second while driving. Side effect of the oversight:
   soak 4 already covered 30 minutes at an uncapped rate without a crash.

26. **Loading picture in the top-left corner at higher resolutions** (reported by the
   owner, with the `display` module): BeginPhase resizes the picture to the resolution
   the game chose (`call 0x4AEDC0` at `0x401C75`), which the module then replaces with
   the window's. The module now redirects that call to resize to the real resolution.
   Reproduced fixed at 1280x960: the picture fills the window, progress bar in place.
   On a widescreen display it will be stretched; untested.
27. **The start stall (finding 20) did not recur** in 8 consecutive starts on the same
   day. `hangwatch` now records the main thread's stack when no frame has been drawn 30
   seconds after start, so the next occurrence leaves evidence.

28. **Widescreen works with the `display` module** (1920x1080 in gamescope, free roam,
   maximum detail, one short run): menus are scaled 4:3 with bars left and right, the
   race fills 16:9 and is not stretched (the car is as wide relative to the picture
   height as at 4:3, so the view gains width), the in-race menu is centred. The loading
   picture is stretched to 16:9. HUD elements keep their pixel size and get small.

29. **Game pads: analog steering, throttle and brake work through our `pad` module**
   (reproduced 2026-11-20 under Wine 11 with a virtual Xbox 360 pad made through uinput,
   `scripts/vpad.py`; a real pad, Steam Input and Windows are untested).
   - Without the module: Wine presents the pad to DirectInput as "Controller (XBOX 360
     For Windows)" with 5 axes, both triggers on one axis. In the binding screen the two
     triggers collide ("Duplicate key or button").
   - The game reads the joystick with `GetDeviceState` and the short `DIJOYSTATE` (80
     bytes), axes X, Y, Z and Rz only, ranges -2000..2000. It enables Z and Rz only when
     `SetProperty(RANGE)` succeeds (`0x5305C0`); the pad has no Rz, so the module answers
     that call itself.
   - The module reads XInput and replaces the state: left stick on X/Y, right trigger on
     Z (centre down to the bottom), left trigger on Rz (centre up to the top), d-pad on
     the POV, buttons 1 A, 2 B, 3 X, 4 Y, 5 LB, 6 RB, 7 Back, 8 Start.
   - The game uses a bound axis from its centre outward (`0x530970`: Z is negated, R is
     not; `0x52D610` clamps to 0..1). **A throttle axis is honoured only for the
     controller types Joystick and Steering Wheel, not Game Pad** (`0x52D610`, the
     branch on the controller type). With Game Pad selected the right trigger did
     nothing in any mapping; with Joystick: full trigger 21.9 m/s after 4 s, 40 % 7.4
     m/s, stick half left/right about 43 degrees of turn in 2 s each way, nothing
     pressed: no movement.
   - Set-up in the game: Options > Control > Joystick, then Customize Controls: Throttle
     = right trigger, Brakes = left trigger. Saved as `work/profiles/pad`.
   - Acceptance: 3 minutes of lane following driven only through the pad's stick and
     triggers: 1.2 km, 6 unsticks, 1 restart, no exceptions.
   Two traps found while testing: with Auto Reverse on, holding the brake at standstill
   reverses, and the verge behind the San Francisco cruise spawn point traps the car; a
   bus rams the car at that spawn point about 8 seconds after the start.

30. **HUD size at higher resolutions** (reproduced and fixed at 1280x960, module `hud`,
   off by default like `display`). The HUD is not drawn through Direct3D: one traced
   frame has no screen-space draws. It is copied onto the render surface with
   `IDirectDrawSurface7::BltFast` and a source colour key, at fixed pixel sizes and fixed
   pixel offsets from the screen edges (logged in free roam at 1280x960: 41x56 speed
   digit at 102,846; 20x23 gear at 16,906; 10x43 damage bar at 8,901; 129x12 label at
   8,948). The module turns each copy into a stretched `Blt`, enlarged by frame height /
   480 times `[hud] SizePercent` (default 60: the owner found full size too big next to
   modern games), keeping its scaled distance to the nearest edge, or to the middle for items in
   the middle third (the race timer's digits). Checked by screenshot: speed, gear,
   damage meter, race timer. Not scaled: the "Check: 0/11" text (drawn another way).
   Not checked: dashboard view, full-screen map, widescreen, multiplayer HUD.

31. **Patch kit** (`scripts/package.sh` -> `dist/mm2fix-<version>.zip`): `mm2fix.dll`,
   `mm2launch.exe`, a commented `mm2fix.ini`, `README.txt`, `install.sh` and
   `install.bat`. No game bytes; the installers verify the exe's sha256 and only add
   files. Run on Linux 2026-11-20: installs into a fresh copy, refuses a wrong exe, and
   the packaged (stripped) binaries with the packaged settings reach a race under Wine.
   **Windows is untested**: `install.bat`, the launcher, every module and the frame
   limiter (which now asks for 1 ms timer steps) have never run there.

32. **Menus with the pad** (module `pad`, `[pad] Menus`, reproduced under Wine/gamescope
   with the virtual pad; the owner's real pad, passed through a remote desktop stream, drove the game the same day,
   reported: "now that it doesn't crash").
   - The module hooks BeginPhase (`0x401AA0`) to know whether the front-end or a race is
     up. Front-end: left stick moves the pointer (`SetCursorPos` plus a `WM_MOUSEMOVE`;
     relative `SendInput` moves were not picked up), A clicks, d-pad sends arrow keys, B
     Escape. Race: Start sends Escape (opens the in-race menu), d-pad arrow keys, A Enter.
   - Checked: stick moved the pointer, A on Quick Race and Go Drive entered free roam,
     Start opened the menu, d-pad moved the highlight, A on Resume Driving resumed. A
     while driving stays the handbrake with no side effect seen.
   - All connected XInput pads are merged into one.
   - Found on the way: the `hud` module moved the pause menu's labels (also `BltFast`
     copies). It now leaves copies that lie wholly in the middle of the screen alone.
   - Not done: the pointer does not move in the game's own fullscreen mode if that reads
     the mouse through DirectInput (untested); B does not close the in-race menu.

33. **Pad follow-ups after the owner's first session with a real pad** (Xbox One S pad
   through a remote desktop stream, 2026-11-20):
   - Reported: menus worked with the pad, driving no longer did. Cause (reproduced from
     the log): the game had opened my virtual test pad as its DirectInput joystick
     ("Controller (XBOX 360 For Windows)") and I removed that pad while the game ran.
     The game calls `Poll` before `GetDeviceState` and skips the read when `Poll` fails.
     The module now answers `Poll` and `Acquire` itself for the joystick device while
     any XInput pad is connected. The fix is not yet re-tested by unplugging a pad.
   - Reported: no visible pointer when the pad moves it. In nested gamescope the pointer
     on screen is the host's; a pointer warp inside the nested display moves only the
     logical position. The module now draws its own arrow at the end of the Direct3D
     scene while the pad was the last thing to move the pointer. First version was
     clipped to the small viewport the menu leaves set (reported by the owner: visible
     only in part of the screen); it now sets a full-frame viewport for its own draw.
     Checked by screenshot in five places on the main menu, corners included.
     **Withdrawn by the owner 2026-11-24** (finding 66): the missing pointer was the
     remote desktop's doing; on the real screen our arrow stood beside the system's.
     The arrow is off (`[pad] DrawPointer`, default 0).

34. **No sound on the owner's stream** (reported and fixed 2026-11-20). The game played
   into a 5.1 surround sink while the system default, which the stream captures,
   was a stereo sink (`wpctl status`). The game rates every DirectSound device
   (`DirSnd::SetDeviceRating`) and opens its own pick. Module `audio` replaces the device
   in `DirectSoundCreate` (imported by ordinal, slot `0x5B0020`) with the default one;
   the stream then showed the game on the stereo sink and the owner confirmed hearing it.
35. **"Play Music" in Options > Audio freezes the game under Wine** (reported by the
   owner as a crash; reproduced as the DirectMusic hang of finding 7, same stack through
   `0x5160F1`). `-nomusic` only covers the start. Forcing `DMusicObject::InitPerformance`
   (`0x516050`) to fail is no fix: the game logs "InitPerformance() error", then faults
   at `0x517A0C`, and the owner saw a "FindHeap failed" error box in that run (link to
   the experiment likely, that run's log was overwritten). Fixed by finding 36. (The
   fault at `0x517A0C` and two more after it are guarded since finding 81: with the
   performance made to fail the race now loads.)

36. **The music hang is a Wine bug in unloading its MIDI driver, and can be sidestepped**
   (reproduced and fixed 2026-11-20, Wine 11.0, winepulse, a machine where Wine finds no
   MIDI devices). Trace (`+winmm,+mmdevapi,+dmusic`) and symbols of Wine's own DLLs:
   DirectMusic lists its ports -> winmm `MMDRV_GetNum` -> `MMDRV_Install('mmdevapi')` ->
   0 aux, 0 MIDI in, 0 MIDI out -> `CloseDriver` -> `DRIVER_RemoveFromList` ->
   mmdevapi `DriverProc` (+0x156) -> wait that never ends; no other thread does anything
   afterwards. Which object it waits on is a hypothesis (its MIDI notification thread).
   The `audio` module points mmdevapi's exported `DriverProc` at a wrapper that answers
   `DRV_FREE` itself (`[wine] MidiUnloadFix`). Result: with music enabled (`NoMusic=0`)
   a race loads in 2 seconds and runs at 60 fps, and ticking Play Music in Options >
   Audio no longer freezes; the wrapper logged one skipped unload each time.
   Whether Proton or a machine with MIDI devices hits the hang at all is untested.
37. **Music still does not play, for a different reason**: with the hang out of the way
   the game logs "DMusicObject::ScanDirectory no files found". Its DirectMusic set-up
   (`0x515F60`) points the DirectMusic loader at the hardcoded directory
   `\mm2\shop\aud\dmusic` (a path on the drive's root, apparently from the developers'
   machines). **Corrected by finding 81**: the loader is the game's own, it reads the
   music from `mm2aud.ar`, and its scan is a stub that fails on every system without
   harm. The reading below (that DirectMusic's loader cannot look into the archive) was
   wrong. No loose music files exist in any of the downloads.
   Hypothesis for a fix (tried in 38, no effect; moot after 81): unpack `aud/dmusic` from
   the player's own archive next to the game and redirect that directory.
   The launcher's `-nomusic` under Wine stays for now.

38. **Music: state after the owner's listening test (2026-11-20). Not working; safe with
   defaults.**
   - The disc image has a second, audio track of 103 seconds (NRG footer: track 2, 2352
     byte sectors, 18,218,592 bytes). The exe imports `mciSendCommandA` and contains
     "cdaudio". What that track is used for is not established.
   - With the launcher's `-nomusic` off and Play Music ticked, at race load the game
     reads through a null pointer at `0x5179B1` (stack through `aud_music_setup`
     `0x433F7F`), then shows "memMemoryAllocator::FindHeap failed on ptr ...". Reproduced
     twice by the owner; the first time I wrongly put it down to my own experiment.
     **Corrected by finding 81**: this was written down as the scan's fault (it asks for
     `*.sgp`, `*.bnp`, `*.dlp`). The scan is a stub that fails harmlessly on every
     system. The null pointer is a band that Wine could not load, because the game's file
     stream has no Clone. Guarded since then (module `music`).
   - Unpacking `aud/dmusic` next to the game and redirecting the hardcoded directory
     changed nothing (wrong extensions) and was removed.
   - Wine's synthesizer refused the game's sound buffer ("Failed to query
     IDirectSoundNotify iface"); creating the game's secondary buffers with
     `DSBCAPS_CTRLPOSITIONNOTIFY` under Wine removes that error (`[wine] SynthBufferFix`).
     Still no audible music (owner).
   - With defaults (launcher adds `-nomusic` under Wine) a ticked Play Music is safe:
     the scan error is logged, the race loads and runs, no exception (run 2026-11-20).
   - Open: how the retail game gets from `.sgt` in the archive to what the scan wants,
     what the two music paths in `aud_music_setup` (flag bits 4 and 0x800 of `0x6B1670`)
     are, and whether music works on Windows at all with this RIP. (The first two are
     answered in finding 81: the scan is never needed, bit 4 is Music and 0x800
     Ambience. Windows is still untried.)

39. **Pads work without any set-up** (reproduced 2026-11-20, Wine, virtual pad; fresh
   game copy with the RIP's stock player settings).
   - The stock Joystick preset binds Throttle to "Joy Y-Axis Up", Brakes to "Joy Y-Axis
     Down", handbrake, horn, camera and map to buttons 1 to 4. The module now puts the
     triggers on Y as one pedal axis (right trigger up, left trigger down) in addition to
     their own Z and Rz axes.
   - The game selects its controller type in one function, `0x52C380` (writes
     `0x6B1D14`, sets the input mode). The module hooks it and turns any type other than
     Joystick or Steering Wheel into Joystick while an XInput pad is connected
     (`[pad] AutoSetup`). Writing the variable after the fact did not work: the race
     had already set its input up for Game Pad.
   - Result on stock settings: no movement at idle; right trigger 0.6 -> 15.1 m/s over
     2.5 s; stick right and left turn opposite ways; left trigger brakes to a stop.
     Same sequence with the saved profile that binds the triggers' own axes: same result.
   - Limits: with the stock bindings both triggers together cancel out; binding
     Throttle and Brakes to the triggers themselves (Z and R) allows both at once.
     A player who wants to use the keyboard while a pad is plugged in must set
     `AutoSetup=0` (whether keys still drive in the Joystick type is not checked).
40. **Steam Deck: runs, pad works, frame rate below 60 looking over the city** (reported
   by the owner, first run outside this machine). The 0.1 build with `display` and `hud`
   on, started through Proton as a non-Steam game: no crash, controller input fine
   without set-up, frame rate fine at the cruise start but well below 60 coming from the
   Golden Gate Bridge with the city in view. Deck LCD model, Proton left at Steam's
   default (version not recorded), no frame numbers yet. Parked at the owner's request
   (2026-11-20); the `perf` module is in place for when it is taken up again.
   - Measured here (new module `perf`, run `perf`: free roam at the San Francisco spawn,
     all options at maximum, 1280x800, 60 fps cap): a frame takes 9.5 to 10 ms of work on
     this desktop, about 9 ms of it between BeginScene and EndScene, with single frames of
     35 to 39 ms several times in each 10 s. 58.7 to 60.1 frames per second.
   - One traced frame at the spawn: 2,491 draw calls for 25,977 vertices, about 10
     vertices per call.
   - Hypothesis: the cost is CPU time per draw call in the Direct3D layer (wined3d), which
     grows with the number of objects in view and is several times higher on the Deck's
     processor. Not shown yet: no measurement at the bridge and none from the Deck. The
     frame limiter as the cause is not excluded until a Deck log shows the work time.
41. **Renderer spike: one frame's Direct3D draw stream is enough to rebuild the scene
   and light it anew** (reproduced, run `spike`: San Francisco cruise spawn, all options
   at maximum, 1280x800). `scripts/ctl.sh <run> dump` makes the `d3dtrace` module write
   every draw of one frame (vertices, indices, matrices, material, lights, main render
   states, texture pixels) to `mm2fix.frame`; `tools/framedump.py` reads it and
   `tools/render_frame.py` rebuilds it in Blender (`nix develop .#gfx`) and path-traces
   it. Pictures in `work/report/spike/`.
   - The stream: 2,245 draws, 14,021 triangles, 22,593 vertices, 233 textures (182 of
     them 64x64, 16-bit). All vertices are untransformed; one view and one projection
     matrix for the whole frame; 1,434 draws with an identity world matrix. All vertex
     buffers and textures could be read back.
   - The rebuilt scene seen through the game's camera matches the game's screenshot
     (`compare.png`), and gets cast shadows, sky light and glossy paint from the path
     tracer with no information beyond the stream (`modern.png`, `clay.png`).
   - The game's world is right-handed, y up: the view matrix has determinant -1 and
     carries the mirror into Direct3D's left-handed clip space.
   - 811 of the 2,245 draws are a second, alpha-blended pass over geometry already drawn
     opaque, all with the same 128x128 texture of mean alpha 0.14. Hypothesis: the cloud
     shadows. A renderer of our own would do this in a shader, which removes over a third
     of the draws. Another 31 draws repeat opaque geometry with additive blending (a
     different effect, not identified).
   - Without those copies there are 1,402 draws. 839 (60 %) are pre-lit without normals,
     sent as fans and strips: the city. 90 % of their vertex colours are grey levels
     (10th percentile 0.46, 23 % white), read here as baked light (hypothesis) and left
     out of the render. 563 draws carry normals; 437 of them are drawn with lighting and
     a material (378 with a specular colour above 0.5), 126 with lighting off.
   - The HUD is on the screenshot but not in the stream: no pre-transformed vertices,
     and the only draw without depth test is the sky. So the HUD does not go through
     Direct3D draws; it must use the 2D (DirectDraw) path, which a renderer of our own
     has to carry too.
   - Limits seen in `overview.png` and `overview_clay.png`: the stream holds only what
     the game chose to draw. Ground outside the view and behind buildings is missing,
     and many buildings show no roof or back faces from above. Whether those faces are
     culled per frame or absent from the models is not determined; either way shadows
     from a sun behind such a building would be wrong.
   - Left out of `modern.png` by the script, not by any limit: the sky dome, additive
     glows (traffic lights), the overlay pass, vertex colours.
   - Not shown by this: real-time cost (the path tracer is offline; 14,000 triangles are
     trivial for any GPU, but that is an argument, not a measurement), and a renderer
     running inside the 32-bit game process next to its DirectDraw window on Wine, Proton
     and Windows.

42. **Renderer prototype: our own Vulkan renderer draws the race inside the game process,
   with the original look, at a third of the frame cost** (reproduced under Wine 11 in
   gamescope, run `vkr`, `scripts/vkr-test.sh`; module `vkr`, off by default). Proton and
   Windows are untested.
   - How it works: the module remembers the game's Direct3D state as it is set, does not
     pass the draw calls on, turns each into a plain draw record (`src/vkr/vkr.h`) and
     at the end of the scene hands the frame to a Vulkan renderer (`src/vkr/vkr_vk.c`,
     about 500 lines, shaders that do what the fixed pipeline did). The picture goes to
     a child window over the game's; F10 or `scripts/ctl.sh <run> vkr` switches back to
     the game's own picture at once.
   - Vulkan is usable from the 32-bit game process: `vulkan-1.dll` loads, the device is
     the real GPU (RADV), present mode mailbox.
   - Picture: screenshots of the same standing scene with the renderer on and off match
     (`work/report/vkr/compare.png`, taken before the HUD was added).
   - HUD, pause menu and other 2D output (reproduced: speed, gear and damage meter in a
     race, and the pause menu's entries, by screenshot): while the renderer is on, the
     game's render surface is cleared to a key colour (magenta) instead of receiving
     the 3D picture, and the game's own colour clears are withheld. The game draws its
     2D output there as always. When it presents (its copy of the render surface to the
     window), the module reads the surface back, turns everything that is not the key
     colour into an overlay and draws it over our picture; the game's copy is skipped.
     Only bands of 16 rows that hold content are converted and uploaded. Cost at
     1280x800 with the race HUD: 0.4 ms per frame. Because it works on the finished
     surface it does not depend on how the game draws a 2D element, and the `hud`
     module's scaling carries over. A paused game draws no 3D; the last frame is kept
     and shown under the menu. Not checked: text drawn with smoothed edges (would show
     a magenta fringe), the map, the dashboard view, cost at 4K.
   - Cost, same scene, same run, 60 fps cap, all options at maximum, 1280x800, about
     3,900 draws per frame: with the renderer a frame's work is 3.5 to 4.0 ms (worst
     6.5 ms, no frame over 20 ms); with the game's own Direct3D path 10.7 to 12.4 ms
     (worst 45 to 48 ms, 16 to 32 frames over 20 ms in each 10 s). Of the renderer's
     share, capturing takes 0.7 ms and drawing 1.4 ms of CPU time per frame.
   - Where the original cost sits: with the draw calls merely dropped
     (`[vkr] Swallow=1`) a frame at the spawn costs 1.3 to 1.7 ms instead of 9.5 to 10.
     So about 8 ms and the 35 to 39 ms spikes are spent below the Direct3D interface
     (Wine's Direct3D), not in the game's own code. This supports the hypothesis of
     finding 40 for this machine; the Deck is still unmeasured.
   - Second pass on the picture (same feature set, better quality), after the owner saw
     flickering shadows and poor filtering on the road:
     - Flicker, cause found in the dump: the game's shadows are blended polygons, not
       written to the depth buffer, lying exactly in the road's plane (same height to
       the millimetre), with ZBIAS 0. Hypothesis for why the original does not flicker:
       its coarser depth buffer rounds both to the same value. Fix: such draws get a
       small depth offset towards the viewer. The base and overlay passes are
       bit-identical in position and world matrix and are kept on the same depth with an
       invariant position in the shader.
     - The game has linear vertex fog on for most draws (600 to 1000, colour a0aac8 at
       the spawn); now drawn. One frame's states (`[vkr] Report=N`): depth function
       always LESSEQUAL, ZBIAS always 0, filters linear/linear/linear, texture times
       colour for every draw.
     - 16x anisotropic filtering and 4x anti-aliasing (`[vkr] Anisotropy`, `Msaa`).
     - Result: reported by the owner watching the run: looks like the original with
       better filtering. Whether the shadow flicker is gone is not confirmed yet.
   - Checks: remembered state against what Direct3D reports over 120 frames: no
     mismatch. No skipped draws, one camera per frame, no exceptions in a 2-minute run.
   - Drive through the city (reproduced, `VKR_DRIVE=1 scripts/vkr-test.sh 150` at
     1280x960, lane-following driver, renderer on): 1,537 m in 150 s and 3,362 m in
     300 s in separate runs, no exception from our code, no state mismatch. Final
     build: a frame's work 4.2 to 5.9 ms per 10 s window, worst frame 6 to 17 ms; the
     game's own path at the end of the same run 12.5 ms, worst 45 ms.
   - What the drives turned up, in the order found:
     - Hitches of 90 to 300 ms every 10 to 20 s. Not the DirectDraw read-back alone:
       creating Vulkan memory per texture (allocate, map) costs 15 to 60 ms each from
       the 32-bit process under Wine. Now a texture's image lives in a shared 16 MB
       block, a texture of unchanged size is updated in place, and pixel copies ride in
       the next frame's commands through one staging buffer per frame slot. Nothing
       waits for the GPU any more.
     - How the game fills textures: it locks a system-memory texture, writes it, and
       calls `IDirect3DDevice7::Load` into a video-memory texture; while driving it
       also calls Load with a destination offset thousands of times per 10 s (what for
       is not identified). The module copies the pixels at the game's Unlock and
       follows Load (whole and partial), so a texture is never read back from video
       memory: 0 read-backs in the last runs.
     - **The game changes the viewport's depth range inside a frame.** Most draws use
       0..0.999999; a group (33 draws in the frame looked at) uses 0.001..0.998999,
       which brings them nearer by about 0.001 in depth: the game's own way of layering
       what lies on or against other surfaces. Ignoring it is the likely cause
       (hypothesis until the owner confirms by eye) of the reported flickering shadows,
       the flicker on buildings near the ground and pedestrians showing through cars
       and buildings. The range is now applied per draw; the earlier depth offset for
       shadows is removed. The game's depth buffer is 16-bit (`SetRes(.., 16, 16)`).
     - Draws not handled: line lists (primitive type 2, 128 vertices; what they show
       is not identified) and, seen in the paused comparison, the translucent panel
       behind the pause menu, which is missing in our picture (not identified how it
       is drawn).
   - **Map (Tab) broke the picture** (reported by the owner on the Deck, reproduced:
     `map-Tab-vkr.png` against `map-Tab-game.png` in `work/run/vkr`). With the map on
     the game draws two views per frame: the road view into the upper half of the
     picture and, after a clear, the map with its own camera into the lower half. The
     prototype knew one camera and no viewport rectangle. The frame description now
     carries a list of passes (camera, rectangle, fog, clears) and each draw names its
     pass; after the change the two pictures match by eye (same run names).
   - **Walls drawn twice in one plane** (reproduced as geometry with
     `tools/coplanar.py` on dumped frames; the flicker itself was reported by the owner
     on the Deck and has not been seen in our screenshots). The game draws a building
     front and then, in the same plane, a strip filling the gap down to sloping ground,
     with other vertices and often the same texture mapped differently; hundreds of
     such pairs per frame. (Reproduced by calculation in finding 64: with 16 bits the
     later draw wins in every pixel where the two depths disagree.) Hypothesis at the time: with "less or equal" and a 16-bit depth buffer
     the later draw won, while our 32-bit buffer tells them apart by rounding noise.
     `[vkr] LayerWalls` (default 1) brings each later opaque draw in a wall plane
     already used in the frame nearer by 4e-6 of the depth range per layer (at most
     3), less than one step of a 16-bit buffer. The owner marked two places in a live
     session (camera at -1071, 8.5, -656 and -1048, 9.1, -658, looking 273 degrees;
     frames kept in `work/run/marks`). At the first, draws 556 and 557 are one wall
     drawn twice with the same texture: y 12.45 to 24 with v 0 to 3, then y 9.4 to
     19.5 with v -2.5 to 0, overlapping over 7 m of height. With LayerWalls on,
     three screenshots of the standing view are identical and both places look
     steady (`wall.png`, `wall2.png`); the game's own picture shows fine stripes in
     the strip above the sidewalk at the second place. Whether it still flickers in
     motion is for the owner to say. Earlier check, not confirmed: a still comparison at
     the spawn (`lw.png`) shows no visible difference with it off or on.
   - **Pedestrians drawn over cars and buildings** (reported by the owner; cause found
     in the frame marked by the owner, `work/run/marks3`, fix not yet confirmed by
     eye). Nearby pedestrians are drawn with `DrawPrimitiveStrided` /
     `DrawIndexedPrimitiveStrided` (35 draws for one pedestrian 11 m from the camera),
     which the module did not hook. They went to the game's render surface and came
     back through the 2D layer, on top of everything like the HUD. Both calls are now
     captured (663 strided draws per 10 s at the spawn). Confirmed by the owner in a live
     session: pedestrians are hidden correctly. Distant pedestrians are
     ordinary draws and were never affected. The game's "nearer" depth range is used
     for the flat shadows under vehicles, not for pedestrians.
   - Wall layering, later rounds with the owner at the marked places: a fixed offset
     was not enough at flat angles (now a slope-scaled depth bias per layer), and the
     game's shadow pass (a blended draw with exactly the corners of each wall piece,
     one 128x128 texture) was left behind the moved piece, which made walls brighter
     and left a seam. Each shadow draw now takes the layer of the opaque piece with
     the same corners, and a piece is layered only above earlier pieces it really
     overlaps (bounding boxes in the plane), so stacked pieces do not use up the
     layers. F8 switches layering at run time. Confirmed by the owner in a live
     session for the build before the overlap test: wall texture and shadow steady,
     a slight flicker left at one place; the overlap test has only had a 90 s drive
     (1,057 m, no mismatches), not the owner's eye.
   - Cruise tests start without police: `scripts/enter-race.sh` goes through the Races
     page and turns the cop density slider to zero (the setting is not kept in the
     saved profile). `scripts/vkr-live.sh` starts a session for the owner to drive.
   - Pause menu panel: the translucent panel behind the pause menu was one of the
     strided draws; it shows since they are captured (`vkr-pause.png`, reproduced).
   - Line draws: sparks at the car when it scrapes something (line list, 128 vertices,
     about 0.1 to 0.2 m long, half-transparent pale yellow fading to nothing, blended,
     depth-tested without writing, in bursts of some 25 frames). Now drawn as line
     segments one pixel wide (`VKR_LINES`); seen in `spc.png` after driving into a
     building. Not compared against the game's own sparks side by side.
   - Module `where` (off by default): camera position at the top of the picture under
     both renderers; F9 writes the position to the log and the frame's draw stream to
     `mm2fix.markN.frame`. `d3dtrace` now sits after `vkr` in the module table so a dump
     also works while `vkr` withholds the draws. With `where` on, a frame's work under
     `vkr` rose from about 5 to about 8.7 ms in one run (drawing text on the surface).
   - `scripts/vkr-compare.sh` pauses the game and screenshots the same frame through
     both renderers with a difference mask. The pause panel tints the game's own
     picture, so the mask is only a rough guide so far.
   - The unattended driver never moved the car in the earlier runs: a real game pad was
     plugged in, the `pad` module had switched the game to its Joystick type, and the
     driver's key presses were ignored (seen by the owner; `scripts/vkr-test.sh` now
     sets `[pad] AutoSetup=0`). "driven=12m" in those logs is the bus pushing the car.
   - **Other conditions than a clear noon** (2026-11-21; reproduced, each by the same
     paused frame through both renderers, `scripts/vkr-compare.sh 1 <name>` with
     `MM2_TIME`, `MM2_WEATHER`, `MM2_CITY`; pictures `work/run/vkr/<name>-pair.png`, the
     chosen options in `<name>-races-page.png`). Compared at the spawn: San Francisco at
     noon (clear, foggy, raining), in the evening (cloudy), at night (clear), London at
     noon (clear). In all six the two pictures match by eye; the difference mask shows
     outlines only (our edges are smoothed, the game's are not). Rain streaks, the
     night's lamp glows and the fog are there. Not compared: snow (the Races
     page offers Clear, Cloudy, Foggy, Raining in both cities; where the exe's "snow"
     comes in was not looked for). Morning was added later with the map shown
     (`morning-all.png`): the three pictures match, anything away from the spawn in these conditions other than by the
     drive below.
     - The module now logs every state combination the shaders do not reproduce
       (`STATE NOT REPRODUCED`, once per combination, counted in the statistics line):
       blend factors other than alpha and additive, depth and alpha comparisons, texture
       stage operations and arguments, a second texture stage, fog modes, specular,
       light types and count, material colour sources, generated texture coordinates.
       It is what the comparisons rest on besides the eye.
     - **What it found, already at noon: the game changes its lights within a frame**
       (reproduced). About 13 changes per frame at the spawn: the three directional
       lights with ambient 282832 for most lit things, and for others the lights off and
       only an ambient light of some strength (b2b2b2, 989898, 727272, 323232, d8d8d8).
       The prototype took the lights once per frame. Also about 72 draws per frame are
       lit but have no normals (vertex format 1e2, blended, textured); Direct3D gives
       those no light from any direction, only ambient light times the material's
       ambient colour, with the alpha from the vertex colour (colour-from-vertices is
       on, diffuse source 1). The prototype drew them with their vertex colour instead.
       No difference was visible in the screenshots before or after the change, and a
       dumped frame says why: the draws of this kind in it are the dark layer over
       distant fixed objects, white vertices with a texture that is black with an
       alpha channel, so both ways give black. The formula is Direct3D's rule; a case
       where it changes the picture was not found.
     - Now: the frame carries a list of light sets (at most 64; 5 to 9 seen) and each
       lit draw names its set; the vertex shader uses Direct3D's formula, with the
       vertex colour in place of the material's diffuse colour where the game asks for
       that. After the change: 0 draws in a state not reproduced, 0 skipped draws, 0
       state mismatches in all six comparisons.
     - Race, back to the Races page, race again with the renderer on
       (`scripts/vkr-menu.sh`, reproduced): our window is hidden over the menus, the
       second race is drawn by the renderer again (`menu-all.png`). The menus themselves
       are still the game's own picture.
     - Two minutes along the lanes on a rainy night with the renderer on: test class
       `OwnRenderer` (`scripts/test.sh race -k OwnRenderer`), which fails on any state
       not reproduced, skipped draw, state mismatch or exception.
     - Replays: the pause menu in the shipped game has no replay entry (screenshots; the
       text "Instant Replay" exists in `mmlang.dll` but is not shown). Not reachable, so
       not tested. The results screen after a finished race was not looked at.
   - Not tested or not done: window resize (gamescope fixes the size; the code path that
     rebuilds our swapchain has only run at start), the dashboard view, text
     with smoothed edges in the 2D layer, a machine without Vulkan beyond the code path
     that turns the module off, Proton, Windows.

43. **A traffic car taken off the map is looked up as if it stood in an intersection**
   (first seen once in play on 2026-11-20; the code path is reproduced with a test
   switch and fixed, module `traffic`; what puts a car into the faulting state in
   ordinary play is a hypothesis).
   - **What was seen** (run `vkr`, free roam in San Francisco at maximum densities, about
     a minute into a drive with the lane-following driver, experimental renderer on):
     the game printed `Warning: Returning a NULL Intersection. Idx: 308`, then read
     address 0x24 through a null pointer at `0x54A0D3`, return address `0x56E324`. The
     game went on. Not seen in four later drives. That log has since been overwritten;
     whether the earlier 30-minute soaks had the line is unknown, they ran before it was
     searched for.
   - **The code** (decompiled, names ours, in `map/manual.tsv`). Each traffic car keeps
     its place on the map: a number (car +0xDC) and what it numbers (+0xDE: 1 road,
     3 intersection). The place tracking (`0x568410`) moves the car between an
     intersection's list of cars and the list of a road section, and tests the kind
     before every look-up; so do its three siblings and the function that empties a
     road (`0x547C00`). One place does not. In `0x56DDB0`, when a car has crossed an
     intersection, the next road is not among the live roads around the player
     (`0x537F30`) and the road it came along has no lanes the other way (flag bit 0 at
     road +0x40, the fifth short of the first side in the `.bai`; set on 118 of the 379
     roads in San Francisco's main file, 108 of them without lanes on that side), the car is taken off the map: popped off
     its lane, then `aiMap::Intersection(place number)` and `RemoveVehicle`, then handed
     back to the pool of free cars (`0x53A5B0`). The place number is used as an
     intersection number without looking at the kind.
   - **Why it faults.** San Francisco has 214 intersections and 428 roads by the game's
     own counters, logged by the module (the main `.bai` holds 379 roads; that the other
     49 come from the supplemental file is an assumption). A car whose place
     is a road with a number below 214 gets some unrelated intersection, is not found in
     its list and nothing happens. From 214 on the look-up prints the warning and returns
     0, and `RemoveVehicle` reads the list head at +0x24 of a null pointer. 308 is a
     road: it runs from intersection 100 to intersection 71, and 71 is where two one-way
     roads (64, 69) end.
   - **What the fault costs.** The game calls every traffic car's update inside its own
     exception handler (`0x543FC0`), which prints `Vehicle 227 biffed.` and goes on with
     the next car (reproduced: four faults in run `traffic-before`, game still running).
     The car's update stops before the car is handed back to the pool, so it is lost for
     the rest of the race (read from the code; the effect on screen was not looked at).
     **This makes the fault an unlikely cause of the crash while driving** (hypothesis:
     the handler is the game's own and should behave the same on Windows; not run there).
   - **How often.** In ordinary play the car's place at that moment is the intersection
     it has just crossed: 20 of 20 logged removals in a first 5-minute drive, 100 of 100
     in a second, 41 of 41 in a third with a deliberate 300 ms stutter every second
     (module `hitch`), 4 of 4 in four minutes parked (run `traffic-before`, `[traffic]
     Guard=0`: the game's code unchanged, only logged; no warning, no exception in any
     of them; these four used one run name, so their logs are overwritten and only the
     counts noted here remain; `traffic-default` with 40 of 40 and `test-race` are
     on disk). So neither driving on nor long frames brought the faulting state.
     Hypothesis for ordinary play: a collision pushes a traffic car across the
     intersection's edge on to the next road just before it is removed; the place
     follows the car's position, the rail does not.
   - **Reproduced with a test switch.** `[traffic] TestOnRoad=1` moves each car that is
     about to be removed on to its next road, with the game's own list functions and the
     same fields the place tracking writes, and then lets the game's unchanged code run
     (`Guard=0`). Run `traffic-before`, 3 minutes: 4 cars, each with a road number of 214
     or more (258, 258, 289, 289), each followed by `Returning a NULL Intersection.
     Idx: <road number>`, the read of address 0x24 at `0x54A0D3` and `Vehicle N biffed.`
     (`work/run/traffic-before/mm2fix-before.log`, copies of this and the "after" log in
     `work/report/`). The same signature as the fault seen
     in play, whose return address `0x56E324` is this call site.
   - **Fix** (module `traffic`, on by default). The two calls at `0x56E318` are replaced
     by our own function: a car in an intersection leaves that intersection's list as
     before; a car on a road leaves its road section's list (`0x5470B0`, what the place
     tracking does when a car leaves a road; `[traffic] LeaveRoad=0` skips this and
     leaves the car in the list, which is what the game has always done for road numbers
     below 214). Run `traffic-after`, same 3 minutes with `TestOnRoad=1`: 12 cars
     removed, 9 with a road number of 214 or more, no warning, no exception, no
     "biffed". Run `traffic-default`, 3 minutes without the test switch: 40 cars
     removed, all in an intersection, nothing logged by the game, 1,788 m driven.
     Repeatable as `scripts/test.sh race` (class `TrafficRemoval`) or by hand with
     `scripts/traffic-test.sh`.
   - Not checked: London, races with opponents and police (their own rail code has no
     such call), Windows.

44. **The start stall (finding 20) is the game's processor speed measurement** (the
   place is reproduced: the same stack in three stalled starts on 2026-11-21, runs
   `live` and `play`; what makes a start unlucky is not reproduced). First thing in
   WinMain (`0x401208`) the game calls `0x4C9470`, which measures the clock rate as
   time-stamp counter ticks across `Sleep(100)` divided by `timeGetTime` milliseconds
   (`0x4C93B0`) and repeats until three measurements in a row agree within 5 MHz. A
   millisecond clock makes one measurement good to about 1 %, 30 MHz at 3 GHz, so
   agreement depends on the sleeps coming out equal to a fraction of a millisecond.
   hangwatch found the main thread in that `Sleep` every time. On 2026-11-21 four
   starts in a row stalled when launched detached from the shell; starts from the test
   scripts worked before and after. Attempts to provoke it failed: 40 busy loops on
   32 threads, the game pinned to one core shared with three busy loops, and with or
   without the run timer all reached the menu. Module `cpuspeed` (on by default)
   replaces the call with one measurement against the high-resolution counter (logs
   "3000 MHz, measured once" here). Since the loop cannot be provoked, "fixed" rests
   on the code reading and on the loop no longer being called, not on a before/after
   run.

45. **What the game draws when: one function draws the city, in a fixed order** (read
   from the code and reproduced as a tagged picture, 2026-11-21; module `scene`, off by
   default). Needed before any modern effect: shadows, reflections and lighting must
   know whether a triangle is road, a car, the sky or one of the game's flat shadows,
   and Direct3D only sees triangles.
   - How it was found: the frame dump now writes, for every draw, the values on the
     stack that point into the game's code (`<dump>.sites`); `tools/drawsites.py` keeps
     those that follow a call instruction whose target fits and prints the frame as a
     tree of functions (`scripts/sites.sh`, run `sites`: 2,357 draws). All but 5 draws
     of that frame came from nine places in one function, `0x445820` (`cityLevel::DrawRooms`;
     the exe has no class names of its own, the name is the one mm2hook has for this
     address, looked up afterwards as a cross-check, as were the sky, terrain and class
     draw functions below: all agree).
   - The order (decompiled), for the list of rooms in view: ground and buildings of
     each room (`0x448330`; 1,244 draws, about four vertices each, every piece followed
     by a blended copy) and the batch they leave (`0x4A5B80`, 224); the objects that
     stand still (virtual function +0x2C, 153); a first batch of transparent effects
     (`0x465630`, 8); every object's flat shadow (virtual +0x30, 22), inside the nearer
     depth range of finding 42; the moving objects (+0x2C, 587); objects with
     see-through parts put off until then (`0x442B50`, 18); the glows of lamps and
     lights (+0x38, 49); the particles (`0x465630` again, 47). The sky comes before all
     that (`0x464FB0`, one draw). Each room also sets its own ambient light
     (`0x4457B0`, from a colour at room +0x1C), which is where the light changes of
     finding 42 come from (read from the code).
   - Module `scene` wraps the direct calls at their call sites and puts its own
     functions into the draw, shadow and glow slots of every object class it meets
     (the objects of the rooms in view are walked at the start of the function). While
     a wrapped call runs, "kind" and the object's address are set, and `vkr` stamps
     them on each draw it captures (`kind`, `object` in `src/vkr/vkr.h`). Classes met
     so far, told apart by their draw function: traffic car `0x552160`, player's car
     `0x4CE040`, pedestrian `0x57B5F0`, prop `0x4415E0`, traffic light `0x53C960`,
     fixed object `0x467420`, moving scenery `0x579A00` and `0x579F30`; London adds
     two standing ones (`0x467BA0`, `0x443E00`) that are counted by the list they are
     in. A third drive met a rail vehicle (`0x541680`). To get ahead of such finds the
     exe's read-only data was scanned for class tables sharing the shadow and glow
     functions of the ones met: 26 tables; the draw functions not yet in the module's
     table were added where the code around them says what they are (`0x543BA0` rail
     vehicle, `0x578240` moving scenery, neither seen drawing), the rest
     (`0x43F650`, `0x43F860`, `0x43FAD0`, never met) are counted by their list.
     The rain is the weather's own particle object (pointer at `0x62770C`), drawn
     at the very end through its second virtual function; a rainy night had up to 195
     draws of no kind per frame until that was wrapped too (found by the race test). Which class is what was read off the code around each and off the
     tinted picture; the names are ours.
   - Result (reproduced): with `[vkr] ShowKinds=1` (or F7) every draw is tinted by its
     kind; sky, ground, buildings, cars, palms, traffic lights and glows come out in
     their own colours (`work/run/vkr/kinds.png`). Per frame in San Francisco, driving
     with police on: ground and buildings about 1,800 to 2,000 draws, standing objects
     115, vehicles 150 to 200, pedestrians 130 to 220, props 160, the game's shadows 25,
     glows 55, effects 140, not known 7 (the 4 seen in the dumped frame come through
     `0x441700` from `0x57954C`, next to the ferry code, outside `DrawRooms`). London:
     not known 0 to 15 of about 4,000.
   - Not done: ground and buildings are one kind (the split is inside the 34 KB
     function `0x448330`); whether police and opponent cars use the traffic car's
     class was not seen (no unknown moving class appeared in a drive with police on,
     but no police car was confirmed in view); the map's second view and mirrors were
     not looked at; the wrappers have only run under Wine.

46. **A modern frame pipeline next to the original look** (reproduced under Wine 11 in
   gamescope, 2026-11-21; `[vkr] Modern=1`, F6 or `scripts/ctl.sh <run> modern` switches
   at run time; off by default). The plumbing that shadows, reflections and real
   lighting need; by itself it is meant to look like the original.
   - What it does: the scene is drawn into a 16-bit floating-point target in linear
     light, with room above white; a second pass applies exposure and a tone curve
     (unchanged below 0.85, a shoulder above instead of a cut-off), converts to display
     values and lays the game's 2D layer on top. Lit surfaces are lit per pixel (the
     normal is interpolated, not the colour). The lighting sum is still cut off at
     white as Direct3D does: a first version without the cut made surfaces whose
     lights add up to more than white visibly brighter (reproduced, London in rain: a
     lit floor at 74 percent red against 63 in the original look; with the cut the
     same patch is back in line, see the numbers below).
   - What it deliberately keeps: the game's colours, lights and materials were made
     for arithmetic on display values, so a surface's own colour (texture times colour,
     the lighting sum, fog) is still worked out on display values and converted
     afterwards. Doing the lighting sum in linear light with the same numbers would
     darken lit surfaces (ambient 0.16 plus diffuse 0.8 gives 0.96 on display values and
     0.81 the other way; arithmetic, not a run).
   - Blending is the part that cannot be kept exactly. The game mixes display values
     (layer times amount plus what is behind times the rest); the same amount applied
     to linear light gives another picture, and its flat shadows would fade. No single
     linear mix equals the game's for every background. The shader therefore hands
     over, per colour channel, the mix that agrees with the game's for a dark and a
     bright background (0.15 and 0.85), using blending with a second colour per pixel
     where the device has it. Exact where the layer is black (shadows), close
     elsewhere. Additive draws (glows) are weaker when added in linear light; they are
     multiplied by `[vkr] GlowGain` (150 percent, chosen by eye at night).
   - Compared with the original look of our renderer, same paused frame
     (`VKR_MODERN=1 scripts/vkr-compare.sh 1 <name>`, pictures
     `work/run/vkr/m-all.png`): pixels differing by more than 6 percent: noon 0.34
     percent of the picture, rain 0.19, night 0.02 (before the cut-off at white was
     restored), morning with the map shown 0.18, London in rain 0.16 (after). Measured at noon inside the
     translucent pause panel over the sky: 18.5, 26.3, 54.4 percent (red, green, blue)
     against 24.3, 27.8, 56.4; outside it the two agree within one percent. At night
     the glows are larger than in the original (by eye).
   - Cost (test drive on a rainy night, 60 fps cap, 1280x960, 4x anti-aliasing): the
     renderer's CPU time per frame is the same in both modes (0.7 to 1.3 ms for 1,800
     to 3,000 draws) and the frame rate stays at the cap. GPU time was not measured.
   - Not done or not checked: textures are still filtered as display values (a
     linear-light filter needs a second view of every texture); no bloom; nothing uses
     the headroom yet except glows; the paused frame was seen only in the comparisons above, the map's second view in
     one (`morning-*.png`, Tab pressed); exposure other than 1;
     a device without a floating-point target falls back to the original look (code
     path not run); whether the blended world layers look right in motion is for the
     owner's eye.
47. **Sun shadows in the modern mode** (reproduced under Wine 11 in gamescope,
   2026-11-21; on with the modern mode when module `scene` is on; `[vkr] Shadows=0`, F5
   or `scripts/ctl.sh <run> shadows` turns them off). The first effect that changes the
   picture on purpose.
   - What it does: before the scene, everything solid of the road view is drawn once
     more as the sun sees it, depth only, into a 4096 x 4096 map (shaders `shadow.*`)
     that covers the part of the view within `ShadowDistance` (120 m) of the camera;
     cut-out textures (leaves, fences) cast cut-out shadows. "Solid" cannot mean "not
     blended": the game draws everything with a cut-out texture blended, alpha-tested
     and with depth written (659 of the city's draws in one dumped frame, and the palm
     leaves). A first version left blended draws out, and trees and some building
     fronts neither cast nor took shadows (reported by the owner watching, then
     reproduced from the dump's counts and the pictures). Now only layers that add
     light or write no depth are left out of casting, and only additive layers, the
     sky, glows, effects and the game's own shadows take no shade. Each pixel of the scene
     then asks the map whether the sun reaches it (nine smoothed look-ups). The map
     moves in whole texels, so edges do not crawl when the camera moves.
   - Where the sun is: the game lights objects with three directional lights (logged
     at noon: one of 0.95/0.90/1.00 travelling steeply down, two weaker ones from other
     sides; at night one of the three shines upward). The brightest one travelling
     downward is taken as the sun, at night that is the blue moonlight. Seen: the sun
     travels 84 percent downward at noon, 20 percent in the morning and the evening,
     38 percent at night.
   - How strong: by the game's weather, which module `scene` reads from the game's
     session state (pointer at 0x6276F8, weather at +0x58, found in `cityLevel::Load`
     where the rain is created when it is 3; logged as 0, 1, 2, 3 in clear, cloudy,
     foggy and raining). Clear 100 percent, cloudy 45, foggy 25, raining none: the
     numbers are our choice. The lights themselves do not tell the weathers apart
     (brightest against next: about 1.2 at noon, 1.05 in rain).
   - What is shaded: on objects the game lights (cars, people, props) only the sun's
     own share of the light is taken away, the other two lights and the ambient light
     stay. The city itself comes with its light baked into vertex colours, which know
     nothing of the sun: there the shade is a darker, cooler tint (factor 0.50, 0.55,
     0.68; our choice), and surfaces facing away from the sun get it as well, except
     cut-out cards such as leaves, which count as lit from either side. The same goes
     for objects lit without the sun among their lights.
   - The game's own flat shadows (kind "shadow" from module `scene`) fade out where
     the sun's are drawn and stay beyond their reach, under a weak sun in proportion,
     and fully in rain.
   - Seen (`scripts/vkr-shadows.sh`, pictures `work/report/shadows/`, each with the
     flat shadows on the left): noon, morning, evening, night, cloudy, foggy at the
     San Francisco start and after a short drive: cars, palms, lamp posts and
     buildings cast shadows of the right length; rain shows the flat shadows only.
     In the evening the whole start area is in shade. Reproduced as real: rays traced
     from the ground towards the sun through a dumped frame's triangles hit large wall
     pieces for most of the area in front of the camera, with a lit band 30 to 70 m
     ahead.
   - Cost: the scene's draws are issued a second time. CPU side 1.1 to 2.0 ms per
     frame against about 1 ms without; 60 fps held in a 1.5-minute drive (race test
     `SunShadows`: 13 of 17 readings at 60.0, lowest 55.2). GPU time was not measured.
   - Vulkan validation layer (1.4.341), one noon run with shadows: no message about
     our renderer after one fix. It reported that the semaphore handed to presenting
     was reused per frame slot while presenting may still hold it; it is now one per
     swapchain image. That fault predates the shadows (reported by the layer, no
     visible effect was ever seen). The remaining messages are gamescope's own (a
     compute pass and an image in layout GENERAL, neither of which our code uses).
   - Limits, known from the design and not looked at on screen (hypothesis): the game
     only hands over what it draws for the camera, so a building behind the camera
     casts no shadow, and shadows of things at the edge of the view may appear or go
     as the camera turns, most with a low sun. Beyond 120 m there are no sun shadows
     but walls facing away from the sun are still tinted. Not checked: London, the
     dashboard view, a tunnel or other covered place (the sun should not reach in:
     the roof must be among the draws for that), the map view (gets none by design),
     window sizes other than 1280 x 960, Windows, Proton.
48. **Ambient occlusion in the modern mode** (reproduced under Wine 11 in gamescope,
   2026-11-21; on with the modern mode, needs no other module; `[vkr]
   AmbientOcclusion=0`, F4 or `scripts/ctl.sh <run> ao` turns it off).
   - What it does: the modern scene pass now keeps its depth (an image of its own,
     readable afterwards). A pass after the scene (shader `ao.frag`) works out for
     every pixel where its surface is and which way it faces, both from the depth
     alone, and tests twelve points in the half-space above the surface within
     `AoRadius` (1.2 m): the more of them lie behind something nearby, the more
     enclosed the pixel is. The final pass averages the result over 4 x 4 pixels,
     counting only neighbours at about the same distance, and darkens the picture by
     it (`AoStrength`, 80 percent). The twelve points are turned differently in each
     pixel of a 4 x 4 pattern, which that average takes out again. It fades out
     towards 150 m and into the fog, and is left out on the part of the picture that
     belongs to another view (the map).
   - Seen (`VKR_TOGGLE=ao scripts/vkr-shadows.sh`, pictures `work/report/shadows/ao-*`;
     `[vkr] AoShow=1` shows the occlusion alone): the ground under and around cars,
     the foot of walls, kerbs, the palm crowns and the traffic lights' housings are
     darkened; open ground and walls stay clean, no grain, no light or dark fringes
     along edges in the pictures taken. A first version with a 0.8 m radius and the
     plain fraction was correct in the occlusion-only view but not noticeable in the
     picture (noon start: under 1 percent of pixels changed by more than 3 percent);
     the fraction is now doubled and the radius is 1.2 m (1.4 percent at the start,
     0.6 to 0.9 percent in front of a wall, where it is what one looks at). The
     strength, radius and doubling are our choice by eye.
   - Checked: noon, night, fog, the map shown (its rectangle stays untouched), the
     paused frame. Vulkan validation layer, one noon run toggling it: no message about
     our renderer.
   - Cost: 60 fps held in the 1.5-minute test drive with shadows and occlusion (race
     test `SunShadows`: 13 of 17 readings at 60, lowest 56.2); CPU side unchanged
     (1.0 to 2.3 ms per frame, as with shadows alone). GPU time was not measured.
   - Limits. It darkens the finished picture, direct sunlight included, where real
     ambient occlusion only dims the sky's light; glows, rain and other things drawn
     without depth get the occlusion of what lies behind them. It only knows what is
     on screen: something hidden or outside the picture closes nothing in. Draws the
     game puts into a narrower depth range are placed wrongly (not looked for). With
     anti-aliasing the depth of the first sample is used (edges were not examined
     closely). Not checked: rain, London, the dashboard view, in motion for
     flicker (the owner's eye), anti-aliasing off (`Msaa=1`, a second shader variant
     that has not run), other window sizes, Windows, Proton.
49. **Reflections in the modern mode** (reproduced under Wine 11 in gamescope,
   2026-11-21; on with the modern mode; `[vkr] Reflections=0`, F3 or
   `scripts/ctl.sh <run> reflections` turns them off; wet roads need module `scene`,
   which supplies the weather and the kinds).
   - What mirrors: the modern scene's alpha channel, unused until now, carries how
     mirror-like each pixel is. Vehicles (kind from module `scene`) always, at half
     strength; when the game's weather is rain, every surface that faces up: fully in
     puddles (a smooth noise over the ground, our invention: the game has no puddles),
     less between them, hardly on grass (told by its green colour, a rule of thumb),
     and that ground is drawn darker, as wet asphalt is. Blended layers lay their own
     value over what is behind by their amount (the second blend source's alpha), the
     game's shadows, glows and effects leave it alone. Without per-channel blending on
     the device blended layers leave it alone as well (path not run).
   - How: a pass after the scene (shader `refl.frag`) takes each marked pixel's
     position and facing from the depth, bounces the line of sight off it and follows
     it through the depth in up to 44 growing steps, then halves the last step five
     times; what the ray meets is read from the scene's picture. A ray that ends far
     away in front of the sky takes the sky there; one that leaves the picture or
     turns towards the camera has nothing to show and takes the haze colour at 25
     percent (a guess; at 60 percent whole cars turned flat grey in fog, seen in the
     reflections-only view). What the game's haze has swallowed mirrors nothing: the
     mirror value is scaled by the pixel's share of haze. The amount follows the angle: 4 percent head-on, rising steeply
     at flat angles, as for water or lacquer. The final pass adds the result, in rain
     averaged over a column of pixels at about the same distance: wet asphalt draws
     reflections out towards the viewer. The first version without that looked like a
     sheet of glass (`refl-rain-day-unsmeared.png`).
   - Seen (`VKR_TOGGLE=reflections scripts/vkr-shadows.sh`, pictures
     `work/report/shadows/refl-*`; `[vkr] ReflShow=1` shows the reflections alone):
     rain by day and at night at the San Francisco start and after a short drive: the
     road and the pavement show the palms, a building front, poles, the traffic lights
     and their red glow, street lamps and oncoming headlights, drawn out vertically;
     the far road gets no bright band. Dry noon: the cars' paint gets a light sheen
     (taken with the fallback at 60 percent, before it was cut); 1.4 percent of the
     picture's pixels change by more than 3 percent at the start. Whether anything but
     the cars changes there cannot be read from that pair: two unpaused shots a second
     apart differ in fine speckle all over. Clear night: a red reflection of the
     traffic light on the car's roof, otherwise as without (0.65 percent). Fog: the
     player's car as without, after the cut.
   - Checked: with shadows, occlusion and reflections all off the modern mode still
     matches the original look as before (0.16 percent of pixels differ by more than 6
     percent at noon). Vulkan validation layer, one rainy run toggling reflections: no
     message about our renderer. 60 fps held in both renderer race tests (clear noon
     with all three effects: 13 of 17 readings at 60, lowest 56.2; rainy night with
     wet-road reflections from the switch to the modern mode on: lowest 56.4). CPU
     side unchanged (1.0 to 1.9 ms per frame); GPU time was not measured.
   - Limits. Only what is on screen can be mirrored: a car's side facing the camera
     would show what is behind the camera and gets the guessed haze colour instead;
     reflections fade at the picture's edges; a thing hidden behind another is
     missing from the mirror image. Glows are drawn without depth, so their reflection
     takes the place of whatever lies behind them (seen: headlight glare mirrors as a
     blocky patch). Not checked: cloud, the map shown
     (the same rule as for ambient occlusion leaves its rectangle out; not looked at
     here), London, the dashboard view, in motion for swimming or flicker (the owner's
     eye), anti-aliasing off, other window sizes, Windows, Proton.
   - Wet ground, second version (the owner found the first too uniform: every wet
     surface mirrored nearly alike; reproduced in the first pictures). Now two things.
     Standing water: puddles with a clear outline, from three scales of smooth noise
     (patches of about 1 to 14 m), only where the ground is
     level; a sharp, strong mirror, and the ground under it darker. Damp ground between
     them: a weak sheen that follows the surface's own texture (dark parts such as tar
     and cracks shine, bright grains and paint do not), stronger only at flat angles,
     and drawn out a long way by the final pass, which now takes its reach per pixel
     from the reflection pass (standing water about 1 pixel per step, damp ground 3.4).
     Seen in rain by day and at night at the start and on a pavement after a short
     drive (`refl-puddles-*.png`): puddles show the palm, the traffic lights and lamps
     clearly, the asphalt between them only streaks of the bright things. Where the
     puddles lie is invented; real ones collect along kerbs and in dips, which the
     flat road geometry does not show. No ripples from the rain (that needs a clock in
     the frame description).
   - The game's own shine on cars. The game adds a fixed 256 x 256 picture over each
     car body: in a dumped frame 25 draws (14 on traffic cars, 11 on the player's car),
     inside the cars' draw functions 0x552160 and 0x4CE040, the only additive draws of
     kind "vehicle" that write depth (lights and glows come through the glow functions
     and write none). With our reflections on, these draws are left out (31 to 53 per
     frame in a rainy start; `[vkr] GameShine=1` keeps them). Seen at dry noon with
     the shine kept and left out, and at night left out
     (`car-shine-kept-removed-night.png`): only the painted highlight on the bonnet
     and wings goes; body, windows, number plate, lamps and the tail lights' glow stay.
   - Third version, after the owner's play test (2026-11-21, reported: parts of the
     car mirror or not depending on the direction driven; some wet roads mirror and
     others not; the sea has puddles and looks ugly). Causes, each read from the
     shaders and then seen gone in pictures (`work/report/shadows/refl3-*`):
     - Cars took their reflection from the screen, and a ray leaving the picture
       found nothing. Now a probe: the game's sky, ground and building draws of the
       road view are drawn into six square views around the camera (512 x 512 each,
       one image, own depth; two views renewed per frame). The game hands over what
       lies behind the camera as well (seen in the probe's test view,
       `[vkr] ReflShow=2`, `refl3-probe.png`). Cars read the probe by the direction
       mirrored; the screen-space pass uses it for rays that find nothing on screen.
     - Cars of the player's class (draw function 0x4CE040) get a clear coat: weak
       straight on, up to 0.45 at flat angles, a sun highlight. Traffic cars (simple
       models, paint and glass in one texture; with their own normals the reflection
       showed stripes, reported by the owner) get a weak soft sheen by each flat face.
       The owner found two earlier settings "over the top"; the values are what was
       left after two cuts.
     - Dampness depended on the texture's brightness and puddles needed level ground:
       now every wet road has the sheen and puddles form on gentle slopes too. Seen
       on two streets at the start and on a steep street 700 m away (road 173, slope
       0.22; `refl3-hill-*.png`): the slope mirrors the buildings beside it.
     - Direction: the same spot facing four ways (`refl3-directions.png`): the car
       carries its reflection each way; only the sun's highlight moves.
     - A surface's texture name is asked again whenever its content is loaded anew
       (the game does reuse surfaces: 10 changes in each of two test drives, the ones
       logged being the player's car taking its damage textures; none to or from
       water in those drives).
     - Water is told from wet ground by the game's name for the texture (`s_ocean`,
       `s_water`, `s_thames`; the names come from the game's texture list, head at
       0x684D38, 376 of 377 textures named in a run). It gets its own surface: eight
       wave trains, the probe mirrored over a spread of heights, the sun's glitter,
       and the mean colour of the game's texture underneath (its still wave picture
       showed through, reported by the owner). Seen from the owner's spot on the
       quay at noon, in rain and in the evening. London's river not looked at.
     - A fault of this work, reproduced and fixed: the first walk of the texture
       list followed a lower-detail pointer of -1 (a check for readable memory
       overflowed) and the game ended at race load with its "FindHeap" message
       (EXCEPTION record in mm2fix.dll, run `test-vkr`).
     - Checked after the last change: the whole test level (19 static, 8 smoke, 18
       race tests); render cost 1.1 to 2.7 ms per frame in the picture runs. The
       probe is drawn only in the modern mode with reflections on. Not checked: the
       validation layer (the probe is bound for reading while it is drawn into; our
       shaders do not read it then, but the layer may object), London.
   - Second play test by the owner (2026-11-22), four reports:
     - *The game ended with "FindHeap" on driving into a fountain* (reproduced from
       the session's log: EXCEPTION in `scene_texture_name`, a read in memory the
       game had freed). The check for readable memory remembered the last region
       across lookups; it now forgets it at the start of each. Cause established
       from the record; the fountain itself was not driven into again.
     - *The fountain's water was not replaced*: fountains and ponds use the family
       `s_pond`, which was not in the list. The texture archive holds four families
       of 30 numbered `s_` pictures (`s_ocean`, `s_water`, `s_pond`, `s_thames`);
       all four now count as water. Not looked at on screen (the place is not known
       here).
     - *The maps look broken in rain* (reproduced, `refl3-small-map-rain.png`
       after): the map's own view got wet ground and reflections, and the road view
       was chosen as the view with the most draws, which the large map can be. Now
       only the road view is wet and mirrors, and a camera looking straight down is
       never taken for it.
     - *With the large map the speed display is drawn over its old state*
       (reproduced: "20" over "0"; `refl3-large-map-rain.png` after). The surface
       that carries the game's 2D layer was cleared through Direct3D, which clears
       the current viewport only: with the large map the upper half. Now the whole
       surface. Seen besides: the reflection and occlusion passes took the road
       view to fill the picture; they now use its rectangle.
     - Checked after these changes: static (19), smoke (8), `OwnRenderer` (6) and
       `SunShadows` (5), no exception record in either drive.
   - Shadows that vanished while driving (reported by the owner, 2026-11-22; cause
     reproduced as a count, the vanishing itself not captured in a picture). The
     game draws only the pieces of the city it takes to be in sight: at one downtown
     spot the number of draws that cast went from 1950 to 2339 with the car's
     heading alone. A building that drops out of the list lost its shadow although
     the shadow's place was still on screen. Now every piece of ground and building
     the game has drawn once is kept (vertices copied, known again by first and last
     vertex, size, texture and place) and still drawn into the shadow map when the
     game leaves it out and it is within the shadows' reach plus 150 m
     (`[vkr] KeepCasters=0` turns that off). In a drive round a block: 7161 pieces
     (43,612 vertices) kept, about 1,420 of them drawn per frame in place of what
     the game left out; render cost 3.6 ms per frame there (each piece is its own
     draw: could be merged). Limit (from the design): a piece the game draws at
     another level of detail is kept in both forms and both cast. (That limit
     shaded whole streets: research 94; since then one version of each block casts.)
   - A building's shadow appeared only when its front came into sight (reported by
     the owner at the first left turn by the mall; the cause measured, the place not
     looked at). The game draws 25 to 32 of the city's blocks ("rooms") per frame:
     its list is made by walking from room to room and keeping those whose bounding
     sphere passes the view test (routine around 0x445620, disassembled). A block
     out of sight was never handed over, so there was nothing to keep. Module scene
     now has blocks within 300 m of the camera that the game leaves out drawn once,
     at full detail, two per frame, right after the game's own (`[scene] Survey=0`
     turns that off; the room table, its spheres and the count are in `game.h`).
     In the test drives 160 blocks were drawn that way; with them the store held
     13,746 pieces (88,599 vertices) and drew about 1,700 per frame; render cost up
     to 4.7 ms per frame in `SunShadows` (2.6 ms in `OwnRenderer`, rain, no
     shadows), 60 fps held, no exception record. The store is emptied when another
     city is loaded. Not looked at: the mall corner itself, London, and whether the
     blocks drawn out of sight ever show on screen (by design they cannot: they are
     outside the view).
   - **Faults in our own reads of the game's memory: the class, not the cases**
     (2026-11-22). Three times in two days the game ended with its "FindHeap"
     message, each time with an EXCEPTION record inside `scene_texture_name`, the
     walk of the game's texture list, and each time through a different hole: a
     lower-detail pointer of -1 (a size check overflowed), memory freed since the
     region had last been asked about, and at last a "pointer" of 0x0900020A for
     which the system said "readable" and the read faulted (third play test, on
     opening the map in the park by the Golden Gate Bridge; reproduced from the
     record, not at the place). What they share: the field at +0x2C of the game's
     texture object is not always a pointer, and asking the system whether an
     address is readable does not make the read safe.
     Now every read our code reaches through the game's own pointers goes through
     `mem_read` (core): a copy loop under a handler that turns a fault inside the
     loop into "failed". Used by the texture list walk, the room tables (copied
     once per city, checked against five of the game's values each frame) and the
     weather. A pointer is followed only when it lies where the list's own objects
     were found.
     Test `GameMemoryReads` (race level): the owner's scene (evening, rain), every
     texture's name asked in every frame instead of once, the maps stepped through,
     and the guarded read tried on five addresses that are unreadable by
     construction. First run of the test, before the filter: 10,371 walks, 43
     million objects read, 747,389 reads refused (about 72 per walk: each one a
     fault that would have ended the game had it come up in play), no exception
     record, game alive. With the filter: 10,409 walks, 0 refused, 558 textures
     named, none unnamed. The test's own first version ended the game (it copied
     48 bytes into a 4-byte variable): fixed before these numbers.
     The same rule applied to the rest of our code (audit, 2026-11-22): the traffic
     fix (the road a car points to), the telemetry thread (the game's heap
     figures), the scene module's walk through each room's object list and the
     weather object, and the test aid `warp` read through `mem_read` as well; no
     `IsBadReadPtr`-style check is left in the source.
     Checked: the whole test level (19 static, 8 smoke, 23 race tests) passed on
     the build with the guarded texture walk and room tables. On the build with
     the audit's changes, with the GPU free: the whole level again (19 static, 8
     smoke, 23 race tests), no exception record and no "biffed" in any of the five
     drives; `GameMemoryReads`: 10,425 walks, 46 million objects read, 0 refused.
     (A run before that failed `FreeRoam`'s frame-rate check with 45.5 fps median
     while another program of the owner's kept the GPU 72 to 98 % busy: not ours.)
     Limits: the handler covers the copy loop only. Calling the game's room draw
     for a room out of sight (the survey) runs the game's code on the game's data;
     the room's object is checked to be the one in the game's table and readable
     before the call, not more.
   - Module `warp` (test aid): puts the player's car at given coordinates. The car's
     object (model + 0x1C) holds its position four times (+0x90, +0x1F8, +0xED8,
     +0xF74, found by search at run time, logged); all are replaced. Used for the
     pictures above.

50. **Night lights in the modern mode, first part: street lamps** (reproduced under
    Wine 11 in gamescope, 2026-11-22; pictures in `work/report/lights/`).
    - What the game does (reproduced, `[vkr] ReportGlows=n` lists a frame's glows): at
      night it draws a glow at every light, between 87 and 194 per frame at the San
      Francisco start, and lights nothing with them. By the game's texture names:
      `s_yel_glow` street lamps (one square each, 7.5 m up, about 29 m apart on the
      boulevard) and the amber of signals; `s_red_glow...`, `s_grn_glow...` signals and
      walk signs; `lt_glow` headlights (two per car, the square shrinks to nothing seen
      from behind but is still drawn); `fxltglowred` tail lights; `fxltglowamber`.
      London uses the same names. By day: no lamp or headlight glows, the signals and
      tail lights only.
    - None of the glows lies behind the camera (0 of 43 to 45 lamp glows in three
      frames): the game leaves out what is not in view, as with the buildings and their
      shadows. A lamp behind the car still lights the road ahead, so each lamp is kept
      once seen (by place), until another city is loaded or the picture has stopped for
      1.5 s (a race being loaded). Limit: a lamp never seen is not lit; at a start the
      lamps behind the car are dark until the view has turned that way once.
    - A signal's amber uses the lamps' texture: an object that also shows red or green
      is a signal and is left out (by day 17 such entries known, 0 lit).
    - The light: the nearest 64 lamps go to the renderer as lights at places (seam:
      `vkr_local_light`, no game types), those about to drop out of the list fade
      first. The shader adds their light to the surface's own colour (the texture
      without the game's night-darkened vertex colours) in linear light; the city has
      no normals, so each flat face's direction comes from its position. They shine
      down and sideways, not up, reach 45 m and cast no shadows of their own (a lamp
      lights through a wall within its reach: not seen to matter so far).
    - Brightness of the lamps is set by eye from pictures: the first values (taken from "a white
      surface under the lamp shows as white") lit nothing visible; eight times that
      shows lit pavements and a warm road with the night kept. `[vkr] LightStrength`
      in percent, `[vkr] Lights=0`, F2 or `scripts/ctl.sh <run> lights` turns them off.
    - Cost: small in the open (2.7 to 3.0 ms per frame with and without at 1280x960 at
      the boulevard; 3.3 ms on the rainy night test drive, 1.0 to 1.6 ms there in the
      original look).
    - **Headlights** (same day). One beam per car, from between its two lamp glows,
      across the line that joins them, away from the car's middle (the mean of where
      its parts are drawn; taking the first part drawn gave a beam off to the side: it
      was a wheel). The 16 nearest cars within 160 m. Cars drawn far away come without
      a body of the same object number (14 to 19 of 24 to 35 cars with headlight
      glows): no beam, too far to matter.
    - Seen from the bumper the game does not draw the player's car, so there are no
      glows: the picture showed a dark road in front of the car. The cars of the
      player's class are therefore remembered (their models, by module scene) and
      where each is now is read from the game through `mem_read` (model + 0x1C, the
      placement at + 0x1D4; checked to be three axes of length one, else forgotten);
      one that is not drawn gets its beam from there, while it is night (headlight
      glows seen since the race was loaded). Picture: the beam on the road from the
      bumper camera. Forgotten with the lamps when a race is loaded.
    - A beam meets the road at a very flat angle, where plain diffuse lighting gives
      next to nothing; rough ground throws light back, so for beams the square root of
      the angle's cosine is used (`soft` in `vkr_local_light`). By eye.
    - Brightness of the beams, by the owner's eye while watching the test runs
      (2026-11-22): the first value was blinding where several cars' beams met and
      turned a palm's trunk in front of the car white; about half of it was too
      little; the value in between was called right for a dipped beam. Besides, the
      light of all lamps on one spot now levels off instead of adding up without
      limit (shader: sum / (1 + brightness / 12)).
    - One strength did not fit every scene (the owner, watching runs at night and in
      evening rain: too bright, too dim, too bright again). Measured over nine
      combinations of time and weather: the game lights its street lamps at night
      only; in the evening cars drive with headlights (6 to 12 beams) under lamps
      that are not lit, in a much brighter scene, where beams of night strength
      washed walls out to white. So the beams have their full strength while lamps
      are lit and 35 % of it otherwise (`[vkr] DuskHeadlights`); `HeadlightStrength`
      scales them alone. Two measures of "how dark is it" were tried first and
      dropped: the haze colour (dark in rain at any hour) and the city's vertex
      colours (0.63 to 0.71 of full at every hour: the game does not darken the city
      through them). Also: the lift for flat angles now applies to the ground only,
      so a wall grazed by a beam stays dim.
    - A pause does not stop the picture (frames keep coming): lamps and beams stay.
      When it does stop for 1.5 s (a race being loaded) the lamps stay known but dark
      until the game draws lamp glows again; night is told by glows drawn only then
      (headlights, or four lamps in one frame). The list of lamps holds 8192 and says
      so in the log when full. Checked at night: bumper camera, pause and back, the
      large map (the road view is picked as the renderer picks it).
    - Limits: a traffic car behind the camera has no beam (the game does not draw it
      and we do not look it up; since research 78 we do); beams and lamps go through walls within their reach;
      near a wall that fills the picture the cost rose to 5.0 to 5.2 ms per frame in
      one run (every pixel within reach of many lights).
    - **Signals and tail lights** (same day): each lit signal head (red, green, and
      the amber, which uses the lamps' texture on an object known as a signal) and
      each car's pair of tail lights is a small coloured light, all round, reach 14 m;
      the nearest twelve within 90 m (`[vkr] SmallLights=0` leaves them out). Picture:
      the road red behind the cars.
    - **Lanterns** (the owner's spot in Chinatown, camera -770 42.4 -67): they use the
      street lamps' glow texture and size and were lit already, but as heads shining
      down. Told apart by where the glow sits over the lamp's post (drawn under the
      same object number): straight above it and 1 to 6 m up is a lantern (there:
      4.3 m), out to the side is a head on an arm. Lanterns shine all round from
      their middle (12 of 79 lamps known at that spot). Picture: shop fronts and the
      banners over the street lit.
    - **A lamp's body cut through its own glow** (reported by the owner at the
      lanterns; seen in the picture of their session): the game's glow is a square
      turned to the camera standing in the lamp's middle. In the modern mode its
      depth is taken from a point up to 1.5 m nearer the camera. Picture: the
      lanterns' glows whole. Side effect: the glow now covers the lantern's body.
    - Four more glow textures count as lamps with white light (`fxltglow`,
      `s_fxltglow`, `s_ltglow`, `glowcircle`) when what carries them is no vehicle:
      not met in a run so far. A glow whose texture is none we know is named in the
      log once ("no light of ours yet"; so far only `fxltglowamber`, cars' indicators).
    - Not done yet: lamps of blocks never seen.

51. **Bright pink start-up screen with our renderer on** (reproduced and fixed,
    2026-11-22; reported by the owner). Module vkr filled the game's picture with its
    see-through key colour at every scene and took out the game's own clears, so that
    only the 2D layer remained on it to lay over our frame. Before the first race
    there is no frame of ours: the game's picture itself is shown, key colour and
    all. Reproduced with the old behaviour switched back on (`[vkr] TestKeyAlways=1`):
    the first screenshot after launch is 99.9 % key colour. Fix: the fill and the
    swallowed clears only while we hold a frame to show (the last one, as in a
    pause), and that frame is dropped when the game sets up a race or the menus
    (module display sees that). With the fix: 0 % key colour in every screenshot
    from launch through the loading of a race into the race.

52. **Surface detail in the modern mode (step 8), first part: rain rings**
    (reproduced under Wine 11 in gamescope, 2026-11-22; pictures in
    `work/report/detail/`).
    - In rain every drop sends out a ring on standing water. Made by the shaders, no
      texture: drops fall in cells of three sizes, one at a time per cell, at a new
      place in the cell's middle each time; a ring widens, flattens and is gone before
      it would leave its cell. The function gives the slope of the surface.
    - On puddles (reflection pass, where the scene's alpha says standing water and
      the surface faces up) the slope tilts the surface the reflection is taken from:
      the rings show in what the puddle mirrors, to 60 m. On the sea and other water
      (the water shader) it is added to the waves' slope, weaker with distance: seen
      as fine pitting near the quay rather than single rings.
    - `[vkr] RainRings` in percent, 0 = none. Only while it rains.
    - Not judged in motion yet: stills only.

53. **Surface detail, second part: a map per texture; windows found from the night
    pictures** (reproduced under Wine 11 in gamescope, 2026-11-22; pictures in
    `work/report/detail/`).
    - The texture files (`tools/tex.py`, layout worked out from file sizes: a 14-byte
      header, a palette for the paletted kinds, the levels from large to small; it
      explains the size of all 3665 `.tex` files): 1976 are 64x64, 636 128x128, 434
      256x256. What the game draws with is that small: a derived map can carry little
      relief.
    - 401 textures have a night twin `<name>_ni`. The game reports the same name for
      both (of 335 names in use at noon and at night at one place, 331 had other
      pixels): the night picture is the day picture with the wall darkened and the
      lit windows painted in. So the pair marks window glass without labelling:
      pixels the night picture leaves brighter than the wall's darkening explains.
      Windows that are dark at night are missed by that (the owner pointed it out);
      a second step counts pixels as glass whose day colour is nearer to the glass
      found than to the rest of the same texture. That recovers many, not windows
      that are black by day and by night. `tools/detailmaps.py` writes 355 maps
      (38 pairs showed no glass) to `work/maps`: red and green which way the surface
      faces, blue height (windows set back), alpha glass.
    - Renderer: each texture has a second picture bound next to it (a neutral one by
      default); module vkr looks for `mm2fix-maps/<name>.pam` in the game folder when
      a texture gets its name (`scripts/run-wine.sh` copies `work/maps` there;
      `MM2_MAPS=off`). At the boulevard 85 of 313 textures were drawn with a map.
    - What a map changes (walls and standing objects only): glass mirrors the
      surroundings from the probe, weakly head-on and strongly at flat angles; a slope
      in the relief takes more or less sun; lamps at night use the relief's direction.
      First version reflected along the map's per-pixel direction: speckle in the
      panes (the tilt of a 64-pixel map is noise). Now the pane's reflection uses the
      wall's own direction over a small cone. Picture: the tower's windows mirror sky
      above and the buildings opposite below.
    - `[vkr] Detail=0` or `scripts/ctl.sh <run> detail`, `DetailStrength`; off in
      `vkr-compare.sh`. Cost not measurable at that place (2.8 to 3.0 ms).
    - Open: the maps are game-derived and not in the kit; a player has no way to make
      them yet (the generator is a Python tool). Height is not used for parallax.
      Textures without a night twin (roads, most walls: 3264) have no map. A page to
      learned generator is not built.
    - Correcting by hand: `tools/mapreview.py` serves a page on this machine only
      (127.0.0.1; it shows the game's textures) with each texture by day, by night
      and with its glass tinted. A click on the day picture makes that colour glass
      everywhere in the texture, shift-click not glass; kept in
      `work/maps/corrections.json` and applied by the generator, also to textures
      without a night twin. The owner corrected 148 textures with it (37 marked as
      having no glass) and reported its limit: picking by colour fails on shop fronts,
      where glass and wall share colours. The page now also takes boxes (drag: all
      inside is glass; shift-drag: none of it is), which win over colours; a box was
      tried once, nobody has used them on a set yet.
    - A classifier trained on those 148 (`tools/maptrain.py`, our own small network,
      deciding per colour of a texture; measured, 2026-11-22). Five-fold
      cross-validation with folds by name family, against the owner's masks, on the
      110 textures with glass: overlap of marked and true glass 37.6 % for the rules,
      46.8 % for the classifier; of the glass found 41.4 % against 54.0 %; of what is
      marked 80.4 % against 77.9 % is glass. Of the 38 without glass the rules would
      still give 31 a map, the classifier 24. A first version deciding per pixel only
      memorised (61 % on what it had seen, 31 % held back, the same as the rules).
      But the measure favours it: the labels were made by colour and it decides by
      colour. On the 253 textures not corrected, looked at side by side, it drops
      false stripes on plain walls and is worse than the rules on shop fronts (thin,
      speckled). So it is not the default (`detailmaps.py --model`); the review page
      uses it only to list first the textures where it and the rules differ most
      ("to check"). Next step if wanted: labels made with boxes, then a model that
      looks at shape and not only colour. `model.npz` is game-derived: `work/` only.
    - A second classifier that looks at what is around a pixel (`tools/maptrain2.py`:
      gradient-boosted trees from scikit-learn, a tool-time library; brightness and
      contrast at five sizes, whole rows and columns, the night twin, the rules'
      mask), trained once the owner had corrected 237 textures with a night twin, 69
      of them with boxes (measured 2026-11-22, five folds by name family). On the 190
      with glass: overlap 53.4 % for the rules, 60.0 % for the trees; of the glass
      found 59.0 % against 66.8 %; of what is marked 84.8 % against 85.5 % is glass.
      On the 69 boxed ones alone the rules are ahead (overlap 80.3 % against 74.4 %):
      the owner mostly boxed small repairs on masks that were already close. Of the
      47 marked as without glass 41 (rules) and 38 (trees) would still get a map:
      neither can tell a lit sign from a lit window. Side by side the trees' masks
      are less speckled and fill shop fronts better. They now stand in for the
      rules' masks on the 156 textures nobody corrected (`--apply` keeps them in
      `work/maps/auto`; the generator and the review page use them, hand corrections
      go on top; the corrected textures' files are byte for byte unchanged). Players
      still get the rules alone.
    - Textures without a night twin (reported by the owner: shop fronts and walls
      with windows among them). The same trees trained without the night twin's part
      are weak: overlap 36.2 %, 42.3 % of the glass found, 71.7 % of what is marked
      is glass, and 42 of the 48 without glass would get a map. So nothing is applied
      from them: `maptrain2.py --apply` writes a list (`candidates.json`: 822
      textures with 3 % or more predicted glass, 313 of them in the name families of
      building fronts) and a first mask each. The review page lists the 313 ("no
      night twin, may have windows"); a texture gets a map only once somebody has
      corrected it or pressed "ok as shown".

54. **See-through panes of buildings get a glass material** (reproduced under Wine 11
    in gamescope, 2026-11-22; `work/report/detail/garage-glass-without-with.png`).
    Reported by the owner: the parking garage near 7 14 323 (San Francisco) and "the
    huge white tower" have transparent glass that does not look like glass. The game
    draws such panes with the half-transparent texture `s_glass` (the archive also has
    `s_glass_light` and `glass_light`), which only tints what is behind. Module vkr
    marks draws with those names `VKR_MAT_GLASS`; the modern shader adds the mirrored
    surroundings (10 % head-on, more at flat angles) and lets less through there.
    Follows `[vkr] Reflections`. Seen at the garage: the panes mirror the sky. The
    tower was not visited: that it uses the same texture is a hypothesis.

55. **The surface-detail maps are made on the player's machine** (reproduced under
    Wine 11 in gamescope, 2026-11-22; `work/report/detail/windows-maps-made-by-the-dll.png`).
    The maps (relief, height, colour-dependent) are game-derived and are not shipped, so
    the DLL makes them (the hand-corrected glass masks alone ship, see below):
    `src/mapgen/mapgen.c` (plain C, no Windows or game types) reads `mm2tex.ar` with
    our own archive reader and our own decompression, decodes each texture and its
    night twin and applies the rules of finding 53 (no hand corrections, no
    classifier). Module vkr runs it once before the renderer starts, when
    `mm2fix-cache\maps` holds no complete set for this generator version and this
    archive size; a map in `mm2fix-maps` (somebody's own) is used first and never
    touched. `[vkr] MakeMaps=0` turns it off.
    - A hand correction that says "no glass" is a file `<name>.none` in
      `mm2fix-maps` (written by the tools): without it the DLL's own map would fill
      the gap, which the first version of this did to the owner's 37 "none" marks
      (found in review, not in a run). Run with both folders present: 90 textures
      drawn with a map at the boulevard, 11 refused by a note.
    - Measured: first start 863 ms for 401 pairs (355 maps, 38 without glass, 8
      skipped because day and night sizes differ); second start "kept". At the
      boulevard 85 of 313 textures drawn with a map, the same as with the Python
      maps.
    - Checked against the Python tools (`tools/mapcheck.py`): our decompression gives
      byte for byte what zlib gives for all 4364 entries; the same 355 textures get a
      map; mean difference 0.001 of 255 for the host build and 0.000 for the maps the
      32-bit DLL wrote in the game.
    - The reader trusts nothing in the file. Static test `MapGenerator`: the host
      build with the address and undefined-behaviour checkers runs through the real
      archive and through six damaged copies (cut short, header only, empty, bytes
      changed in the directory, in the names, in the data) without a fault.
    - Limits: only textures in `mm2tex.ar` with the 8-bit and the true-colour kinds
      (all that occur among the pairs). A player gets the rules alone: measured
      against the owner's corrected masks (finding 53) they find 41 % of the glass,
      and 31 of the 38 textures the owner marked as without glass still get a map.
      The owner's corrections are not shipped: whether they may be (boxes are
      coordinates; colour clicks are colour values taken from game pixels) is the
      owner's decision. Not run on Windows.
    - **The owner's corrections ship** (decided by the owner, 2026-11-23). Not as
      clicks: many were made on top of a learned mask, which a player's machine
      cannot make. `tools/maskpack.py` writes the finished glass mask of every
      corrected texture (one value per pixel, run-length packed, or "no glass") to
      `mm2fix-masks.bin`: 430 textures, 92 of them without glass, 717 kB. The file
      holds no colour of the game's; relief and height are still computed on the
      player's machine from the player's textures. The generator (version 2) gives a
      texture named in the file its map from that mask, also one without a night
      twin, and reads the file with the same distrust as the archive (static test on
      damaged files). Run as a player has it (`MM2_MASKS=1 MM2_MAPS=off`): 480 ms,
      105 textures drawn with a map at the boulevard (rules alone: 85), and all 430
      corrected textures come out as on the owner's machine (largest mean difference
      0.07 of 255). The 133 textures nobody corrected go by the rules on a player's
      machine and by the learned masks on the owner's. The file is committed as `packaging/mm2fix-masks.bin` (the owner,
      2026-11-23: it stays in the kit and may be committed) and `scripts/package.sh`
      takes it from there, so a fresh clone builds the same kit. It is the one
      game-derived file in the repository and the kit; the kit's readme and the
      README say so.

56. **A lane whose chain of cars is shorter than its count ends the game** (the fault
    was seen once in an ordinary drive, 2026-11-22; the code path is reproduced with a
    test switch and guarded, module `traffic`; what shortens a chain in ordinary play is
    a hypothesis). **A candidate for the crash while driving**: unlike finding 43 this
    fault is not caught by the game.
    - **What was seen** (`scripts/test.sh race -k OwnRenderer`, rainy night, free roam
      at maximum densities, about 60 s into the drive; log kept as
      `work/report/crash-aipath/mm2fix-2026-11-22-ownrenderer.log`): a read of address
      0xA4 at `0x5440C5`, then a second fault at `0x4C7536`, and no further frames. A
      second run of the same test passed.
    - **The code** (decompiled). A road has two sides; per side and lane it keeps a
      count of cars, the first car and the last car, and the cars are chained through
      themselves (next at car +0xA0 + 4 * lane, previous at +0x90 + 4 * lane).
      `aiPath::UpdateVehicles` (`0x543FC0`) walks each lane: as many cars as the count
      says, following the next pointers without looking at them. The read of the next
      pointer (`0x544021` for one side, `0x5440C5` for the other) is outside the
      block whose handler prints "Vehicle N biffed."; a null pointer there goes to
      the top-level handler. 0xA4 is a null car with lane 1.
    - **The cause is not known.** What the record says: at the fault the lane's
      count (register eax) was 2, the lane was number 1 on the second side, and the
      car pointer was null; so the chain held no car or one. Two readings of the
      code, neither shown in a run:
      (a) `0x549540` takes a car out of the middle of a lane and gives the car
      before it the new next pointer only if both cars report the same road number;
      otherwise the cars behind drop out of the chain. One such removal from three
      cars leaves two reachable and a count of two, which does not fault at once.
      **Corrected (2026-11-26):** the car before still points at the removed car,
      whose next pointer is cleared, and the lane's last car is still the old one.
      The next car appended raises the count to three while the chain from the first
      holds two, so the walk then faults. So (a) can explain what was seen after
      all; still read from the code, not seen in a run.
      (b) The chain pointers sit in the car and are indexed by lane number only, so
      a car can be in one lane of a given number at a time. A car put into a lane
      of the same number on another road while still chained on the first has its
      next pointer cleared by the append (`0x549060`): the first road's chain ends
      at it while its count stays. That fits a count of 2 with one car reachable.
      The fault came 3 s after a burst of cars taken off the map and handed back
      to the pool (roads 29 and 64).
    - **Reproduced with a test switch.** `[traffic] TestBreakLane=1` clears the first
      car's next pointer in a lane with three or more cars, 20 s into the race. With
      `LaneGuard=0` (run `lane-before`): read of address 0xA0 through the null car in
      our replacement of the instruction, then the same second fault at `0x4C7536`.
    - **Fix** (module `traffic`, on by default, `[traffic] LaneGuard`). The two reads
      are replaced by a call: a pointer that is there is followed as before; at a
      null pointer the lane's count and last car are set to what the chain really
      holds, the event is logged ("LANE CHAIN SHORT", with how many cars hang behind
      the lane's old last car and whether they lead back to the chain) and the loop
      goes on with the next lane. Run `lane-after`, same switch: one lane put right
      (count 4, chain 1, the 3 others still linked backwards from the old last car),
      no exception, 1,219 m driven, survived. Test: `race -k LaneChain`.
      The chain's last car becomes the lane's last car only if the car itself still
      names this lane and this road; under reading (b) it would be a car that now
      sits in another road's lane, and the next car joining here would be written
      into that other chain. Then only the count is set. That branch has not run:
      the test switch leaves a car that does belong. The log line lists every car
      of the chain with the lane and road it names, and where the cars behind the
      old last car lead back to: the evidence for (a) or (b) at the next occurrence.
    - **Limits.** The cars that dropped out of the chain are no longer updated (they
      stand where they were); joining them on again is possible (the log line shows
      they can be found) but is left until an occurrence in ordinary play shows what
      the game's state really is. Only a null pointer is caught, not a pointer to a
      car that was reused. Other code that walks a lane by its count is not guarded.
      Not run on Windows.
    - **Looking for the cause, 2026-11-26** (diagnostic `[traffic] CheckLanes=1`,
      `src/modules/traffic_check.c`, with the chain checker in `lanecheck.h` and its
      host test `test_lanecheck.c`).
      - What it does: it follows every call of the functions that change a lane's
        chain and of the push onto the pool of free cars, in a ring of the last 512.
        After each call it checks the lane touched. Before an append or insert it asks
        whether the car still links on in that lane number. Once a second it checks
        every lane of every road. The first damage per lane is logged ("LANE CHECK")
        with the ring's entries for that road and car.
      - Found in the code on the way (decompiled, not seen in a run):
        - A fifth writer of the chains: 0x5491C0 puts a car in at its place by
          distance. It is called by the car placement 0x539DD0 and the lane change in
          0x56B750. Like the append, it does not look at whether the car still links on
          in that lane number.
        - 0x548E70 ("take the first car") silently does nothing when the car is first
          but has no next while the count is above 1.
        - The pool's link at car +0x90 is the same field as lane 0's previous pointer.
          A car changing lanes is in two lanes' chains at once: its listed lane (rail
          +0x2C) and its current one (rail +0x30, car +0x40).
      - Seen, and a false alarm of my first version: 0x547C00 (a road dropped from the
        live set) empties a road lane by lane. It frees a car that is in two lanes at
        the first of them and takes it off the second a moment later in the same loop.
        16 + 2 of the first findings were that (runs `lanecheck-1`, `lanecheck-2`). The
        check after a push onto the pool now waits for the next second's sweep.
      - Positive control (`lanecheck-control`, `TestBreakLane=1`): the cut was reported
        with the lane's history before the guard put it right.
      - Ordinary drives at the sighting's conditions (rainy night, maximum densities,
        the kit's settings): 5 minutes in `lanecheck-3`, with 9,921 changes followed and
        301 sweeps of every lane, found nothing. (`lanecheck-1` and `-2`, 6 minutes more,
        found nothing besides the false alarm.) The damage is rare, as the single
        sighting said. Logs in `work/report/crash-aipath/`.
      - Test: `race -k LaneChain` runs with the diagnostic on. It must report the cut,
        with its history, and nothing else.
      - Three 20-minute drives with the diagnostic on (the owner's word, 2026-11-26;
        runs `lanesoak-1` to `-3`, same conditions, 11.8, 13.4 and 14.3 km driven):
        30,181, 26,752 and 28,637 changes followed, a sweep of every lane each second,
        **no finding, no LANE CHAIN SHORT, no exception, no "biffed"**. With the 11
        minutes before, that is 71 minutes without the damage. The sighting stays the
        only one. Its cause is still not established: readings (a) and (b) both remain
        hypotheses. The guard stays on; the diagnostic stays off by default, for drives
        meant to catch it.

57. **Glass, second pass** (modern mode; pictures taken under Wine 11 in gamescope,
    2026-11-22: `work/report/detail/tower-glass-without-with.png`,
    `windows-leaning-panes.png`; the owner's judgement is still out).
    - Reported by the owner at the white tower's lobby (camera -627 22.6 -21.7): the
      see-through glass "looks weird because of how the reflection is calculated".
      Seen in the owner's screenshot: a sharp, streaked picture of sky and skyline in a
      ground-floor pane, and a white patch where the headlights met the glass. Cause
      of the first (read from the code, not isolated in a run): the probe of the
      surroundings is taken at the camera, so for a pane some metres away it is the
      wrong picture, and sharp it shows. Changes: a wide cone of the probe instead of
      one direction; less mirror at flat angles (8 % head-on to 53 %); lamp light on
      such a pane cut to 15 %; and, at the owner's request, the game's blue streaked
      sheet replaced by plain glass (faint grey-green, 10 % opaque, lit as the game
      lit the sheet).
    - Windows from the maps (the owner asked for better reflections): every repeat of
      a facade texture leans its panes by a small amount of its own and a slow wave
      runs over the wall, so neighbouring windows mirror different parts of the sky;
      the sun shows in panes that face it (a small flash and a wider sheen, not in
      shadow); 10 % mirror head-on instead of 7 %.
    - Not looked at: night, rain, a view with the sun in the panes. A warp into the
      lobby itself ends on the plaza 45 m away (the game moves the car; not looked
      into): the tower pictures are from -592 23 -12 facing 77 degrees.

58. **Relief on walls from the maps: tried, not good enough, off by default**
    (pictures under Wine 11 in gamescope, 2026-11-23:
    `work/report/detail/relief-without-with.png`, Chinatown, from the pavement at
    -776 42.8 -73.5 facing 80 degrees).
    - What was built (`[vkr] Relief=<centimetres>`, `scripts/ctl.sh <run> relief`):
      in the modern shader the ray of sight is followed below the wall's face, ten
      steps, until it meets the surface the map's glass mask describes (glass sits
      back by the given depth), and texture and map are read from there.
    - Result at 20 cm: the recess reads as depth from across the street only faintly,
      and from close by the window edges melt into wavy smears. Cause (read from the
      picture and the data, not isolated further): the masks are 64 pixels across and
      their outlines are neither straight nor sharp, so the step from wall to glass
      is a soft, irregular slope a few centimetres wide, and the texels along it are
      stretched over the recess's side.
    - Decision: default 0. Worth another try once windows have straight outlines
      (rectangles fitted to the masks) or the textures are replaced by larger ones
      (step 9). Frame cost at that place: 4.06 ms with it, 4.10 ms in a second run
      without: nothing measurable.

59. **Grain on roads, pavements and grass** (asked for by the owner after trying the
    relief of finding 58, which they found too pronounced and left off; pictures under
    Wine 11 in gamescope, 2026-11-23: `work/report/detail/ground-road-without-with.png`,
    `ground-grass-without-with.png`; the owner's judgement is still out).
    - The game's ground pictures cover metres with a few dozen pixels and are a blur
      near the camera. Module vkr marks the ground textures by name (`r<digit>...`,
      `r_...`, `rinter`, `rfwy`, `rxwalk`, `swalk`, `s_asphalt`, `s_concrt`,
      `s_grass`: `VKR_MAT_GROUND`); one picture often holds road, kerb, pavement and
      a grass strip, so the modern shader reads what the surface is from the picture's
      colour at the place (green: grass; light: slabs; dark: asphalt; very light or
      yellow: paint, which gets little).
    - The grain is made up in the shader from the place in the world (no texture, no
      game data): asphalt in four sizes plus scattered stones, slabs finer and
      weaker, grass as long thin blades lying two ways with tufts and lighter and
      darker patches. Each size fades out where it would be finer than a screen
      pixel, so it neither shimmers in the distance nor repeats.
    - Seen: asphalt reads as a fine-grained surface near the car, grass shows blades
      over the game's blur. Pavement was not looked at separately. Night, rain and
      motion were not looked at. Frame cost not separated (3.0 and 3.5 ms at the two
      places, in line with before).
    - Second version, same day. The owner on the first: "still way not detailed
      enough". Now the game's picture only gives the colour and the surface is made
      up: asphalt as stones of two sizes in tar with cracks, concrete with sand
      grain, pores and hairline cracks, grass as blades standing at four heights
      (seen at an angle the higher slide over the lower, earth shows between). The
      made-up surface has a height; the sun and lamps light its slopes. A first
      tuning with patches of half a metre and more was "too spotty" (the owner,
      watching the run): those sizes are now faint and the stones even.
    - Third version, same day. The owner on the second: the stone pattern "is there
      close up and then vanishes in the distance", and the cracks "look like magic".
      Cause of the first: every size of detail was tied to a size in the world and
      faded out where it became finer than a pixel, so beyond a few metres nothing
      was left. Now asphalt and concrete get a grain that is the same few pixels
      across at every distance (noise in sizes a factor 2.5 apart, only those 2 to
      4 pixels across counting, each turned another way so the noise's grid does not
      show; sized by the pixel's short side, since at a flat angle the long side
      made it coarse and blotchy). Cracks, pores and the stones' relief are gone.
      Grass keeps its blades near the camera and has the same kind of grain beyond.
      Seen by day on the boulevard: an even fine roughness from the car to the far
      end of the road. Not looked at: motion (sizes fade into one another as the
      camera moves), night, rain, pavement and grass in this version.
    - Road paint, asked for by the owner ("pop more, like they would in real life"):
      the soft ramp at a line's edge in the game's picture is made steep, the paint
      brightened to a fresh white or yellow, chipped, raised a little, and it throws
      back 2.3 times the lamp light (glass beads) at night. Seen by day: lines
      whiter with a cleaner edge. Night not looked at.
    - `[vkr] GroundDetail` (percent, 0 = none), `scripts/ctl.sh <run> ground`.

60. **Menu, pavement joints, wheel tracks, wind** (asked for by the owner 2026-11-23;
    pictures under Wine 11 in gamescope: `work/report/detail/ground-joints-palms.png`;
    the owner's judgement of the last state is still out).
    - Fault, reproduced and fixed: the road-line sharpening of finding 59 pulled every
      mid-grey pixel towards asphalt grey or white. Concrete is mid-grey: the plaza
      came out dark and the pavement harsh (the owner's report, seen in their
      session). The pull is now measured against the picture around the place, so a
      plain grey surface is no line. Seen at the owner's spot: light concrete again.
    - Keys: F10 our renderer or the game's, F9 a settings menu drawn into the 2D
      layer (`src/modules/vkr_menu.c`; Page Up/Down, Home/End, since the arrows
      steer), F8 all effects off for the moment (the original look; settings stay).
      The menu's last line saves everything to `mm2fix-graphics.ini` beside the game,
      which is read after `mm2fix.ini` and wins. Seen: menu drawn, a value changed by
      key, settings saved and read back at the next start (22 of them), F8 switching to
      the original look (render time 1.1 instead of 3.0 ms).
    - Ground maps (`src/modules/vkr_ground.c`): made from the game's own road and
      pavement pictures when the renderer gets them. Pavement joints: three ways were
      tried. Every faintly darker row put joints where the picture has half of one;
      texel by texel gave broken pieces of line; the owner disliked both ("only where
      they originally were", "weird lines"). In use: only clear joints running right
      across the picture, cut as straight narrow grooves (`[vkr] Joints`, cm) with the
      ray of sight followed into them and the sun on their sides; the fainter joints
      stay as painted. Roads: painted lines found as bright rows, lanes between them,
      wheel tracks a quarter lane either side of a lane's middle (`TyreWear`): seen
      as two faintly darker bands per lane. The small far-away road pictures are left
      out (their lines are blurred away and lanes were miscounted).
    - After the owner's play session the same day ("only pronounce the clear joints,
      the others maybe faint"; "remove the horizontal lines from the non-palm trees"):
      a groove's depth now follows how dark its joint is in the picture (the clearest
      full, a faint one a sixth), and the fainter full-width joints are grooves again
      at that small depth; rings are drawn on palm trunks only (`VKR_MAT_PALM`).
      Checked on the two pavement pictures outside the game; not yet seen in it.
    - Defaults set by the owner from the menu after playing, 2026-11-23: occlusion
      strength 100, reflection strength 30, rain rings 25, window relief 5 cm (finding
      58's experiment is on at that small depth), ground grain 50, joints 2 cm; the
      rest as before.
    - Rain water is drawn towards tracks and joints (`Puddles`). Ran in rain without
      fault; that the puddles follow them was not made out in the picture.
    - Palms and trees (textures `palm...`, `tree...`, `p_tree...`): measured, a palm
      is drawn in four pieces about its own middle (y -6.83 to 6.83). The module finds
      each tree's foot and height and passes them in two unused places of the world
      matrix; the vertex stages of the picture and of the shadow map bend the trunk
      and move the leaves (`Wind`; made stronger at the owner's request). Trunk
      corners get the mean direction of their sides (the owner: "shade the trunks
      smooth"); the shader adds rings and fibres (`PlantDetail`). Seen: fronds bent
      differently in two pictures a moment apart, rings on trunks. Motion itself not
      seen by us.
    - `GrassDepth` scales the grass blades' layering of finding 59. Grass standing up
      as real geometry at lawn edges (the owner's item 8) is not done.
    - Grass, second go, same day (the owner: "the grass blades are really not visible
      as such"; their session showed the game's blurred lawn with a little grain).
      Hypothesis for why the first blades did not show: the sine-based hash runs out
      of digits at centimetre sizes far from the world's origin; ground grain at 50
      also halved them. Now: single blades in small squares of lawn, placed with a
      whole-number hash, looked through in eight slices that shift with the angle of
      view, the squares a few pixels wide at every distance, independent of the grain
      setting. Seen: a lawn of fine blades and tufts
      (`work/report/detail/grass-blades.png`). Still inside the lawn's surface:
      nothing stands over the pavement's edge.
    - Cost, measured on this machine (AMD card, 1280x960, 60 frames per second, the
      lawn filling the lower half of the picture, 20 s of load readings per run):
      graphics card busy 25 and 97 percent at 0 (the 97 with 44.6 frames per second
      was the first run, with something else loading the card: not the grass, which
      was off), 27 and 26 at 50, 27 at 100. Within the spread of the readings. The
      owner chose 50 as the default.

61. **Thin black lines on an Nvidia card where reflections and relief begin** (reported
    by the owner 2026-11-23 from their other machine, kit a77b1fa; not reproduced: this
    machine has an AMD card and does not show them).
    - Hypothesis: `modern.frag` took screen differences (`dFdx`, `dFdy`, `fwidth`)
      inside branches that only some pixels enter (the glass of a mapped window, wet
      ground) and after the cut-out test dropped pixels. There such differences are
      undefined, and the direction built from them can come out as no number at all:
      a black pixel along the branch's edge. AMD's driver happens to return usable
      values. Changed: all differences are taken once at the top of the shader, the
      triangle's direction is guarded against zero length (also in `refl.frag`), one
      texture read with implicit differences inside a branch got explicit ones, and
      the lighting of the ground by the difference of a made-up height is gone.
      Here: pictures unchanged, no fault. Whether the lines are gone on the Nvidia
      card only the owner can say.
    - Found while checking, reproduced and fixed: with the occlusion strength at 100
      (the owner's new default) palm leaves lying under other leaves came out as
      black specks, in rain and by day, with and without reflections. The occlusion
      now darkens to 35 percent at most. Same view after: no specks.

62. **Our renderer did not come on with a race resolution set** (reported by the owner
    2026-11-23: `[display] Width=1920 Height=1080` on a larger screen, the game's own
    picture and no F9 menu; reproduced here with 800x600 in a 1280x960 window, run
    `restest`; fixed, same run after: our picture with the menu).
    - Cause, reproduced: module vkr took "the picture is as large as the window" as
      the sign of a race. With a smaller resolution set that never holds, so the
      renderer never started (and the menu is drawn by it).
    - Now a race is a picture wider than 640 that fits the window, and the renderer
      works at the set size: everything is drawn into a target of that size and
      stretched over the window's image at the end of the frame (`vkr_frame.render_w`,
      `render_h`; log line "the picture is worked out at"). Seen in both looks.
      Frame time at the lower size not compared. The owner confirmed it working on
      their Nvidia machine at 1920x1080 with kit 13ed227.
    - The owner confirmed on that machine that the black lines of finding 61 are gone
      with kit 5a60d45.

63. **Review of the whole, and what it changed** (2026-11-23). Every step so far was gone
    through again, the code read in full (the renderer by hand, the rest by three
    independent readings). The verdicts are in the session's report; what follows is
    what was found and done. Unless it says "reproduced", a defect here was read in the
    code and not seen in play.
    - **Method.** `CLAUDE.md` has a section "How we work" with the rules that would have
      prevented what the review found: test first, a safety net per feature, guarded
      reads from the first line, target pictures agreed before building, more than one
      graphics card, cost measured on the graphics card, one cheap experiment before a
      workaround, evidence kept, documents in the same commit.
    - **Tests.** The static level went from 23 to 38 tests: host unit tests of plain
      logic (`tests/host`: ground maps, vtable hooks, crash-record policy, map
      assignment, texture memory, menu keys, pad decisions), the kit built and its
      Linux installer run, the shipped settings, the shader rules, kill commands in
      scripts, names in the map. Every expected-bytes array is compared with the exe
      (three were missed by the pattern). Game tests that cannot run or do not reach
      their state fail instead of skipping. The smoke level runs the shipped settings and
      asserts the crash record with an exception raised on purpose. New race classes:
      `ShippedDefaults`, `PadDrive`, `RendererFailures`, `Validation`.
    - **Reproduced: a failed frame stopped the game for good.** With `[vkr] TestFail`
      refusing a submit, the game stood still in the Vulkan wait at the first refusal
      (`work/report/review/vkfail-before-fix.log`). Fixed (room for the vertices before
      anything is taken; fence, semaphore and swapchain made anew after a refusal; the
      wait ends after 2 s); the same test passes.
    - **Reproduced: two faults under the Vulkan validation layer**, which had not run
      since finding 49 (`work/report/review/validation-first-run.log`): the probe of the
      surroundings was drawn while bound for reading (ten messages), and the shadow map
      was read once before it had been written. Fixed (a descriptor set of its own for
      the probe's pass, the shadow map drawn first). Clean at night in rain on the AMD
      card, with one invalid call made on purpose to show the layer listens. Not run on
      the Nvidia card.
    - **Read in code, fixed, tested on the host:** a surface the game reuses kept the
      first picture's map; texture memory was never given back; pavement joints a
      quarter as deep in 256-pixel pictures, counted twice on a picture's edge; the
      crash record stopped after 40 exceptions including the game's own caught ones;
      the stuck-thread record logged while the game's thread was suspended; hooks
      installed from two threads without a lock and live before the original was
      stored; the menu, F8 and F10 reacting to keys typed into other programs; a pad
      taking a steering wheel's place (no wheel here: the decision is tested, the
      device query is not); rain rings and wind jumping at every full hour (no test).
    - **Shaders:** the grain's sine hash replaced by a whole-number one (static test).
      The same view with the old and the new hash looks alike
      (`work/report/review/hash-old-above-new-below.png`); the patterns lie elsewhere.
    - **Cost on the graphics card, first measurement** (`scripts/gpu-cost.sh`, AMD
      card, 1280x960, capped at 60 fps, standing on the quay at 66.5 0.5 85 by day;
      the driver's load figure over ten seconds each): the game's own renderer 11 %,
      ours in the original look 13 %, modern look with every part off 15 %, plus sun
      shadows 21 %, plus ambient occlusion 24 %, plus reflections 23 %, plus night
      lights 24 %, plus window glass 24 %, plus ground detail 25 %. One run; another
      program used the same card on and off that day, so the figures are a first
      reading, not a benchmark. Not measured: night, rain, larger pictures, the Deck.
      **Corrected in finding 64:** the last two rows were taken while window glass and
      ground detail did not come on (the defect below); measured again there.
    - **The kit** (the owner's decisions): window, HUD and our renderer on as
      installed, the modern look and each part off and switched on in the F9 menu,
      which shows the frame rate; `mm2fix-masks.bin` committed and named in every
      description of the kit; installers that stop when a copy fails (the Windows one
      read, not run); the licence in the kit.
    - **Reproduced: parts switched on while playing did not come on.** With the new
      "everything off as installed" settings, window glass switched on in the menu drew
      "0 textures drawn with a map", and pavement joints depended on the same switch
      (`work/run/gpucost` log). A texture's map was decided once, at its first naming,
      and only with `Detail` on then. Now the maps are in use from the moment the
      modern look with window glass or ground detail is on; textures met before are
      asked again. `race -k ShippedDefaults` switches every part on from off and
      asserts each (it first checked shadows alone and missed this).
    - **Without Vulkan** the game's own picture stays: smoke class `NoVulkan` (a start
      with no Vulkan driver to be found; reproduced as working). (Since finding 64 a
      race class: at the menu the renderer did not always try to start.)
    - The plants' foot and height have fields of their own at the seam; the backend
      lays them out for the modern shaders only.
    - The validation layer also reports two functions our renderer never calls
      (`vkMapMemory2KHR`, `vkFlushMappedMemoryRanges`); they are left out of the test.
      Who makes them is not established (hypothesis: Wine's own Vulkan use).
    - **Names:** thirteen entries of our map that carried mm2hook's names have names
      of our own (the owner's decision); the pushed history keeps the old ones.
    - **Left open, on purpose:** the cause of the broken lane chain (56: guarded, not
      understood); the depth-format experiment for the wall layering (done in finding
      64); the HUD's placement by thirds (reported by one
      reading: an element crossing a third of the screen would change its anchor; not
      seen, the owner plays with it daily; tested by numbers in finding 64); `vkr.c`
      was one file of 2,300 lines (split in finding 64);
      the ini save and restore repeated in eight scripts; everything specific to
      Windows (not tested, by the owner's decision); `refl.frag`, `ao.frag` and the
      shadow shaders were not read line by line.
    - **Owed:** the whole of this on the Nvidia machine and the modern look on the
      Deck; the render-cost limit of `race -k OwnRenderer` failed twice at the end of
      a drive while another program used the graphics card and the processor (capture,
      2D layer and render slowed together) and has to be repeated on a quiet machine.

64. **Second round after the review: cost measured again, the depth experiment, the
    menu's keys, tests for what had none** (2026-11-23).
    - **Cost on the graphics card, measured again** (`scripts/gpu-cost.sh`, AMD card,
      1280x960, 60 fps cap, by day, standing; the driver's load figure, three readings
      of ten seconds per row, mean with lowest and highest; the script now refuses a
      busy card and voids a row whose part does not show itself at work in the log).
      Tables kept in `work/report/review/` (`quay-day2.txt`, `chinatown-day.txt`,
      `gpu-cost-quay-day-run1.txt`).

      | | Quay, over the bay (66.5 0.5 85) | Chinatown street (-776 42.4 -67) |
      |---|---|---|
      | the game's own renderer | 10 % (10 to 11) | 9 % (9 to 10) |
      | ours, original look | 10 % (10 to 11) | 12 % (12 to 13) |
      | modern look, every part off | 12 % (12 to 13) | 12 % (12 to 13) |
      | + sun shadows | 20 % (20 to 21) | 16 % (16 to 17) |
      | + ambient occlusion | 22 % (22 to 22) | 18 % (18 to 19) |
      | + reflections | 22 % (22 to 22) | 19 % (19 to 19) |
      | + night lights (day: nothing lit) | 21 % (21 to 22) | 19 % (19 to 19) |
      | + window glass | 23 % (23 to 23) | 19 % (19 to 20) |
      | + ground detail | 24 % (24 to 25) | 19 % (19 to 19) |

      Readings repeat within one point inside a run. Between two runs at the quay the
      rows differed by up to three points (first run: modern look 15 %, shadows 22 %,
      ambient occlusion 25 %, reflections 23 %), so a single point between rows means
      nothing. What holds in all three runs: sun shadows are the dearest part (4 to 8
      points), ambient occlusion about 2, everything else about 1 or less at these
      places; everything on costs about twice the game's own picture. Not measured:
      night (lights), rain (wet roads), larger pictures, the Nvidia card, the Deck.
    - **The depth experiment** (the hypothesis of finding 42: with the game's 16-bit
      depth buffer the later of two draws in one plane wins, with 32 bits rounding
      decides). On the screen: inconclusive. `scripts/depth-experiment.sh` photographs
      one paused frame at the two marked places with the layering off, off again and
      on, with 32 and with 16 bits (`[vkr] TestDepth16=1`); two pictures of the same
      setting already differ along every edge (the paused camera drifts a hair), by
      about half as many pixels as off against on. By calculation: reproduced.
      `tools/depthfight.py` puts every opaque draw of the two frames the owner marked
      through a software depth buffer three ways. Mark 1: 7,861 pixels have another
      winning draw with 32 bits than with 16, in every one of them the later draw wins
      with 16 bits and never the other way round; 7,589 of them are draws 556 and 557,
      the wall named in finding 42. Mark 2: 227 pixels, again all one way. Against the
      rule "the later draw wins a tie", 32 bits differ in 8,445 and 576 pixels, 16 bits
      in 584 and 349: those are the fine stripes the game's own picture shows.
      (`work/report/review/depthfight-marks.txt`.) So the layering does what the
      game's buffer did, without its stripes. Nothing changed: `LayerWalls` stays on,
      the depth buffer stays at 32 bits. A real card with 16 bits was not compared by
      numbers.
    - **The menu's keys drove the car** (reproduced: with the menu open, three seconds
      of "Up" moved the car 39.8 m; `race -k MenuKeys` with `MM2_TEST_MENU_KEYS_OFF=1`).
      The game reads the keyboard as DirectInput's table of 256 keys; `vkr_keys.c`
      takes the menu's keys out of that table while the menu is open and the game is in
      front (`[vkr] MenuTakesKeys`). Same run after: the car stays, the control (menu
      shut) drives, Enter on the last line saves `mm2fix-graphics.ini`.
    - **Tests for what had none.** Host test of the placement arithmetic of display and
      HUD (`src/modules/placement.h`): it found that the HUD's rule of thirds can put a
      piece outside the picture (256 wide at 1152 of 3840, scale 2.7: to -154); now it
      stays inside. Order across a third's border is still not kept (a piece just left
      of the border and one just right of it can swap); no piece of the game's HUD is
      known to sit there, not seen. Race classes `DisplayAndHud` (full window, the
      HUD's copies seen, the picture ours and not the key colour), `SetResolution`
      (finding 62's route), `NoVulkan` (moved from the smoke level: at the menu the
      renderer only sometimes tried to start, so the test passed or failed by timing),
      `ValidationOriginalLook` (the shipped settings under the validation layer:
      clean). Smoke class `SavedSettings` (a saved `mm2fix-graphics.ini` wins).
    - **`vkr.c` split by job**: 2,262 lines became `vkr.c` (702) and seven parts it
      includes (`vkr_cache.inc` 190, `vkr_maps.inc` 349, `vkr_state.inc` 76,
      `vkr_walls.inc` 116, `vkr_capture.inc` 382, `vkr_window.inc` 138,
      `vkr_lights.inc` 328). Parts of one translation unit, not files built on their
      own: they share some hundred variables, and the capture of a draw call stays in
      one piece for the compiler. The DLL without its debug information is the same
      byte for byte before and after. Still over the 800 lines: `src/vkr/vkr_vk.c`
      (1,861), not split then (split in research 75).
    - **The whole level on the kit's build (895f196):** static 41, smoke 10, race 52 of
      its tests with one failure, after which the level stops: `TrafficRemoval` found
      no car removed in the faulting state in its drive ("nothing shown"). Run again
      together with the two validation classes that had not had their turn: 9 tests
      pass. So that class depends on what the drive meets; it failed once in the three
      whole-level runs of this day. Its failing log was overwritten by the second run
      (my mistake against rule 8), so why the state did not come up is not known.
    - **Reported by the owner, open: nothing but the key colour on the Nvidia machine**
      (kit 56cb399 at 2560x1440, RTX 4090 laptop card, present mode immediate; F10
      brings the game's own picture; with a race resolution of 1920x1080 set it "works
      well"). That machine ran the modern look: its log has the line "surface-detail
      maps: those made earlier are kept" before "Vulkan on", which is only written
      with the modern look and window glass or ground detail on at the start, and no
      "saved settings read": an `mm2fix.ini` from an earlier kit, which the installer
      keeps. (I first read the report as the shipped settings and the original look,
      and tested that route; wrong.) Not reproduced here: the AMD card draws the
      original look and the all-on preset at 2560x1440 (run `big`, key colour share 0),
      and the validation layer is clean for our calls on both, the all-on preset also
      at 2560x1440. What a set resolution changes is the last step: the finished
      picture is copied into the window's image instead of being drawn into it.
      `[vkr] CopyToWindow=1` now takes that step at the window's own size
      (`race -k CopyToWindow`), as a way round and as the experiment that tells
      whether that step is the fault. Calls for the window's images that do not
      plainly succeed are now logged ("vkr: window image:"; showing an image used to
      fail silently except for "out of date"), and the surface's own figures are
      logged with every swapchain. Cause not established; the race part of that
      machine's log is needed.

65. **The owner's first session with kit 895f196 on the Nvidia machine** (2026-11-24).
    - **A picture at 2560x1440** (reported: "works now with that resolution in default
      settings"). Whether through `CopyToWindow=1` or by the new settings file alone was
      not said; the cause of the key-colour picture of finding 64 stays open until then.
    - **Under 40 frames per second there at 2560x1440** (reported; fine at 1920x1080).
      Not examined: that machine's statistics lines ("vkr: N frames, ... capture, 2D
      layer, render ms") are needed. Here at 2560x1440 on the AMD card, original look:
      capture 0.8 ms, 2D layer 1.3 ms, render 1.3 ms per frame (run `big`).
    - **The rear mirror changed the fog** (reported; reproduced, `race -k Mirror`). The
      mirror (Backspace held) is a second view drawn before the road view. A view's fog
      was taken when the view opened, at its first draw of any kind; the game sets a
      view's fog after that draw. New statistics line "vkr: views of the last frame":
      with the mirror the road view had fog 70 to 100 while its fogged draws were drawn
      with 600 to 1000, and the mirror the reverse. Now a view's fog is that of its
      first fogged draw; same run after: 600 to 1000 and 70 to 100. In every line seen
      a view's fogged draws share one range.
    - **"Fog feels too close with the new engine"** (reported, not reproduced). Without
      the mirror the road view's fog is the game's own figures (600 to 1000 by day in
      free roam, cruise profile), applied by depth along the view as the game's
      renderer does. Not compared by picture; the modern look adds no haze of its own
      that I know of, but its tone curve and reflections of the sky may read as haze.
      Open: a still of both renderers at a place the owner names.
    - **The pause menu "all over the place" at high resolution** (reported; reproduced
      at 2560x1440 in both renderers, `work/run/big/r-menu-*.png`). Module hud leaves
      alone what lies wholly in the middle of the screen (a fifth in from the sides, a
      tenth from top and bottom). Logged at 2560x1440: the menu's rows are 1536x115 at
      512, and the "Resume Driving" box is 768x116 at 1280,1181: it ends at 1297, one
      pixel below nine tenths of 1440, was taken for a piece of the HUD, enlarged 1.8
      times and moved. The area now has a fiftieth of the height to spare (host test
      with the logged figures at five screen sizes).
    - **Defaults** (the owner's decision): the modern look and every part on as
      installed, reflections at 50 %. The kit's second settings file is now
      `mm2fix-original.ini` (all of it off).

66. **The owner's second session on the Nvidia machine** (2026-11-24, kit 25355c9).
    - **The key-colour picture of finding 64 is gone there without `CopyToWindow`**,
      after the old `mm2fix.ini` was deleted (reported). Kit and settings file changed
      together, so the file is not proven the cause. One run here with the previous
      kit's file (13ed227, everything switched on) on the current build at 2560x1440:
      a picture, key colour share 0 (run `big`, `oldini.png`). Cause not established;
      the old file is gone. `CopyToWindow` stays as a switch, off.
    - **Closed by the owner's report (2026-11-26)**: the key-colour picture at 2560x1440
      is fixed on the Nvidia machine; it has not come back in the kits since. The cause
      stays unknown (most likely the old settings file, not proven), so `CopyToWindow`
      and the kit readme's hint stay.
    - **The pad's drawn pointer** is off (the report behind it was withdrawn, see
      finding 28's pad entry). Not confirmed by the owner yet that the second pointer
      was this one: it only shows while the pad was the last to move the pointer.
    - Reflections 70 % as installed (the owner: 50 % was too subtle).
    - **The pause menu's control and graphics screens were still garbled** (reported;
      reproduced at 2560x1440, `work/run/big/o-controls.png`). Their pieces reach from
      a twentieth to nineteen twentieths of the width (logged: rows 920x48 at 243 and
      1395, a title 2304x116 at 128, slider parts a few pixels high), so no "middle of
      the screen" holds them, and the fiftieth of finding 65 only covered the pause
      menu itself. Logged as well: while a menu is up the game draws no HUD at all, and
      the game's message-pump flags (0x683114) are 0 driving, paused and on those
      screens, so they are no sign of a menu. Now module hud decides by frame: when the
      last frame had two or more copies a quarter of the picture wide, a menu is up and
      nothing is enlarged (`placement.h`, host test with the logged pieces; frames are
      told apart by module telemetry's scene count). The first frame of a menu is still
      judged piece by piece. The hud log says for each copy whether it was enlarged;
      `race -k DisplayAndHud` asserts "some while driving, none on the controls
      screen" (and so do its two subclasses).

67. **Detail by distance, and a car that "looks very wrong" in the evening** (2026-11-24).
    - **The game's object detail distances** (reported by the owner: pop-in from low
      to high detail is very noticeable; cause found by disassembly, effect measured,
      the owner's eye still owed). The function at 0x443E50 writes four distances from
      the "object detail" option (addresses in `game.h`): at the highest option full
      detail to 70 m, medium to 130 m, low to 200 m, nothing beyond 300 m. Module `lod`
      multiplies them after the game set them (`[lod] Scale`, 300 as shipped: 210, 390,
      600, 900 m; `race -k DetailDistance`). Standing on the boulevard by day, modern
      look, 1280x960 (run `lodab`, one run each): 2,010 draws per frame with the
      game's distances, 2,630 with three times as far; capture 0.55 to 0.70 ms, render
      3.0 to 3.35 ms, GPU load 30 to 31 %. Not touched: the detail of the city's own
      blocks (ground and buildings of a room), which `cityLevel::draw_frame` chooses by
      distance in another way, and the game's lower-detail textures. If pop-in remains
      it is one of those.
    - **"The new VW Beetle looks very wrong on evening"** (reported; what was meant is
      not confirmed). An evening frame with the VW New Beetle (`MM2_VEHICLE=-7`,
      standing on the boulevard) against the game's own picture and with single parts
      off: the body matches; what differs is a red wash on the road around the car,
      gone with night lights off. It is the tail lights (one light of strength 5 and
      14 m reach per glow), and the Panoz has it as well. `[vkr] TailLights` (percent)
      now sets their strength, 30 as shipped; stills at 100, 30 and 10 in
      `work/report/review/tail-lights-100-30-10-panoz100.png` for the owner to choose.
      Also seen and not changed: the headlight beams start beside the roof with a hard
      edge, and the rear window shows a vertical split in the modern look.
    - `scripts/enter-race.sh` takes `MM2_VEHICLE` and `MM2_COLOR` (clicks on the
      vehicle page). A warp to the quay with the Beetle ended at the start again
      (the game put the car back; cause not looked at).

68. **Police lights as lights** (2026-11-24; asked for by the owner). How the game
    draws them (found with `[vkr] ReportGlows` driving the police Mustang,
    `MM2_VEHICLE=-2`, siren on with Enter): each lamp of the light bar is a glow with
    the headlights' texture `lt_glow`, tinted by vertex colour (red 121 12 12, blue
    8 0 121), four per car, growing from nothing to about 1.36 m as it flashes. Our
    night lights took them for headlights (same texture). With the siren the game also
    flashes the car's own headlights (warm white glows at 0.6 m, by day too: glow
    report of run `siren`), and any headlight glow meant night to our renderer:
    signals and tail lights threw light by day while a siren ran (reproduced: the
    first run of `race -k SirenLights`, 12 small lights by day, log kept as
    `work/report/review/siren-day-headlights.log`). Headlights of a car with a light
    bar no longer decide the hour. Now: `src/modules/sirenglow.h` tells them
    by colour (host test), each lit lamp is a small all-round light of 30 m reach whose
    strength follows the glow's size, at half strength under lit street lamps, 0.12 at
    dusk and 0.025 by day (the day stills of that round showed 0.12, not 0.025:
    see 70, which has stills at 0.025; set by eye on stills: the first try at one strength for all
    flooded the day picture red). `[vkr] SirenLights` (percent). They share the dozen
    small lights with signals and tail lights, nearest first; no shader was changed.
    Stills night without/with, dusk, day: `work/report/review/siren-lights.png`.
    Cost: not measured apart (at most four more of the 64 local lights). Owed: the
    owner's eye, the Nvidia machine, and a look with several police cars at once.

69. **A car lit on one half** (2026-11-24; reported by the owner: the VW New Beetle
    looks cut in half at the evening start in San Francisco, the right half too
    bright and growing brighter; reproduced, cause found, fixed).
    - Reproduced in run `spawn` (`MM2_TIME=1 MM2_VEHICLE=-7`, a still 1.5 s after the
      start): the right half of the car's back 1.43 times as bright as the left
      (grey means 0.675 and 0.965); the game's own picture 1.05; with night lights
      off 1.09. Stills `work/report/review/beetle-halves-fault.png` and `-fixed.png`.
    - Four guesses were tested and were wrong, in this order: the tail lights'
      light sitting in the car's middle plane (the split stays with `TailLights=0`);
      a crease in the normals where the halves meet (a frame dump shows the seam's
      normals alike on both sides, and averaging them changed nothing); a
      surface-detail map on one half's texture (none is bound; `Detail=0` changes
      nothing); the right rear piece being alpha-blended at 0.988 (drawing it solid
      changed nothing). "Headlights=0 removes it" had misled: at dusk that leaves
      all local lights off.
    - What settled it: `[vkr] ReportCar=n` (new diagnostic: every piece of the car
      nearest the camera as we draw it, and the lights near) together with the dumped
      frame (`work/report/review/beetle-evening-spawn.frame`). By the shader's own
      formula the lights listed give the right half no light at all (two cars 12 m
      ahead to the left shine towards the Beetle; its back faces away from them).
      The only difference between the halves on our side: the game draws the right
      half's pieces with the alpha test on. The lamp code took every textured,
      alpha-tested piece for a cut-out ("a leaf: lit from either side"), so beams
      from ahead lit that half's back. "Brighter and brighter": the dusk beams
      fading in and cars coming nearer.
    - Fix: in `modern.frag` a vehicle's piece is never such a cut-out. After it: 0.675
      and 0.733 (1.09); the split in the rear window is gone with it.
      `race -k CarHalves` measures the two halves. Any car with alpha-tested pieces
      was affected, wherever beams came from the far side.
    - Owed: the Vulkan validation run for the shader change is in this commit's
      test list; the Nvidia machine has not seen it.

70. **Police lights, second look** (2026-11-24; the owner: not sure the red and blue
    light is in step with the lamps; "the white flashes are not done by the real
    lights").
    - Measured per frame with `[vkr] ReportSiren=n` (every headlight-texture glow
      within 12 m of the camera and the lights we make there, from the first lamp of
      a light bar on; logs `work/report/review/siren-frames-before.log` and
      `-after.log`). Red and blue: each lamp's light is made in the same frame from
      that lamp's glow and follows its size (a lamp swells and fades over about 20
      frames, one after another along the bar). In step: reproduced by the numbers.
    - The white flashes: with the siren the game strobes both headlights together
      (glow from nothing to 1.35 m and back in about five frames, every nine frames
      at 60 a second). Our beam was steady at full strength (reproduced: 16.0 in
      every frame of the "before" log). Now a beam of a car with a light bar follows
      the larger of its two headlight glows (`siren_beam` in `sirenglow.h`, host
      test): at night 0.45 of an ordinary beam between flashes and 1.3 at the peak
      (7.2 to 20.8 in the "after" log), by day 0.15 at the peak and nothing between.
    - The day stills of research 68 were taken while the siren's headlights still
      made it "night" for the renderer (factor 0.12); after that fix day uses 0.025.
      New stills by day and at night: `work/report/review/strobe-day.png`,
      `strobe-night.png`.
    - Not done: the player's own police car seen from the bumper camera keeps a
      steady beam (its glows are not drawn there; it strobes since research 79).
      Several police cars at once and the Nvidia machine are still owed. No shader
      changed.

71. **Lights with the rear mirror up; lights behind without it** (2026-11-24; the
    owner: with the mirror on the lights "blink twice", mostly seen on another
    police car; without the mirror the lights of police and cars behind are missing).
    - Measured (`ReportSiren`, now with each glow's view and object; a night chase
      with police on and the mirror up, `work/report/review/siren-chase-mirror.log`):
      with the player's own police car the mirror changes nothing (one view, same
      sizes, same period). Another police car's lamps were drawn in the road view and
      in the mirror's view in 1,406 of 1,500 frames, at the same places, sizes a
      little apart (1.31 and 1.24). We made a light of every glow: two lights per
      lamp (reproduced). The flash is not stepped per draw: its rate per frame is the
      same with one view and with two.
    - A police car of the game's flashes its two headlights in turn (one peaks every
      nine frames, the other between), the player's both together. Our beam took the
      larger of the two: a full flash twice as often (reproduced in the same log).
    - Fix: `src/modules/smalllights.h` (host test): a glow at the place of a lamp
      already taken from another view is left out, the road view's stands; the same
      for a car's two headlight lamps. The beam takes half its light from each lamp.
      After it (`siren-chase-mirror-after.log`): about 1,900 small glows and 1,200
      headlight glows left out per statistics line; in none of 594 frames with lamps
      lit in both views were there more strong coloured lights than lamps lit in the
      road view. No race class for it (a chase is a matter of chance); the host test
      and the log line "left out" are what holds it.
    - Still open, next: without the mirror the game draws nothing behind the camera,
      so cars there give no light (confirmed in the code: our lights come from drawn
      glows; only cars of the player's class that are not drawn get a steady beam).

72. **Light bars of cars that are not drawn** (2026-11-24; the owner: without the rear
    mirror the lights of police and cars behind are missing).
    - Cause (confirmed in the code and by the test below): every light of ours was
      made from a glow the game drew, and the game draws nothing behind the camera
      unless the mirror is up.
    - What a light bar is in the game (our decompiles of 0x4CEB90, 0x4D6880,
      0x59BA50; layout in `game.h`, functions in the map): up to eight lamps, each a
      turning spot with a place in the car, a direction, a colour and an exponent,
      and two bytes on the bar: has lamps, switched on. The glow the game draws is
      how much of the lamp points at the camera. This also explains research 71's
      "sizes a little apart" between the views: each view has its own camera.
    - Police cars are cars of the player's class, which module scene remembers and
      whose placement it can read while they are not drawn (seen in the chase logs:
      seven models remembered). `scene_bar_lamps` reads, through `mem_read` at every
      step and with checks on what a lamp looks like, the lamps of every remembered
      car whose bar is switched on; for cars not drawn in the frame the renderer
      makes the same small lights as from glows, their strength by the game's own
      rule (`siren_facing`, host test). `[vkr] SirenBehind=0` switches it off.
    - `race -k SirenBehind`: the player's police car from its bumper (not drawn),
      siren on: lamps become lights; with the switch off none. A night chase with
      police on and no mirror (`work/report/review/siren-behind-chase.log`): lamps of
      cars not drawn were lights in 5 of 18 statistics periods, no exception, 60 fps.
    - Not done: a police car never drawn since the race began is not remembered and
      gives nothing (at most eight cars are remembered). A police car not drawn has a
      steady beam, not a strobing one (strobing since research 79). Ordinary traffic behind the camera gave no
      light at all: it is another class and needed its own placement read (done in
      research 78). The owner's
      eye and the Nvidia machine are owed.

73. **Frame rate in races** (2026-11-25; reported by the owner on the Nvidia machine
    at 2560x1440: free roam 50 to 60 fps, races with opponents down to 9).
    - Here (AMD, same build) at 1280x960 a checkpoint race with six opponents showed
      no collapse: 60 fps capped, 12.5 ms of work per frame. At 2560x1440 with the cap
      off (`[display] MaxFps=0`, runs `big-*`, logs `work/report/review/perf-big-*.log`),
      standing at the start among the opponents: 40 fps, GPU load 51 %, and 18 ms per
      frame between the game's BeginScene and EndScene; once the opponents had driven
      off, 95 fps and 3.5 ms. Reproduced in kind (not the 9 fps: another card and
      driver). The limit was the processor, in something per opponent that grows with
      the picture's size.
    - Cause (reproduced: one switch): with `[hud] Enabled=0` the same start ran at
      97 fps, 2.7 ms in the scene. Module hud enlarged every piece of the HUD with
      `IDirectDrawSurface7::Blt` stretching onto the game's render surface; a race
      has 21 such copies per frame (place, checkpoints, the numbers over the
      opponents), free roam 5. Why Wine's stretching copy on that surface is so slow
      was not looked into (hypothesis: the surface goes to the graphics card and back
      for each).
    - Fix: the game's copy is left as the game makes it; module hud hands the piece
      to module vkr (`vkr_hud_piece`), which moves and enlarges it in its own copy of
      the 2D layer after reading it (`hudpieces.h`, host test; nearest pixel as
      before). Without our renderer (F10, or `[vkr] HudPieces=0`) the old way is used.
      After: race start 97 fps (2.6 ms in the scene, 21 pieces per frame, 2D layer
      1.5 to 1.8 ms); free roam 72 before, 87 after (scene 8.0 to 3.0 ms).
      `race -k RaceWithOpponents` holds it (old way 7.0 ms in the scene at 1280x960).
    - What a frame costs now at 2560x1440 in free roam, on the processor (11.5 ms):
      the game's drawing 3.0, our capture 1.1, reading the 2D layer 2.2, our renderer
      5.6; GPU load 72 % at 87 fps. Next candidates, in this order: the renderer's own
      5.6 ms for about 2,700 draws (every draw is sent again for shadow maps and the
      reflection probe), and reading the whole surface for the 2D layer each frame.
    - The owner's "50 to 60 in free roam" is probably the frame limit: `[display]
      MaxFps=-1` is the display's refresh rate (hypothesis; their `perf:` lines would
      say: "limiter wait" above 0 means the cap).
    - `scripts/enter-race.sh` takes `MM2_RACE` (cruise, blitz, checkpoint, circuit).
    - Owed: the same race on the Nvidia machine; the whole race level on this build.

74. **White streets and a very low frame rate in Blitz "Amazing Grace"** (2026-11-25;
    reported by the owner on the Nvidia machine; the white not reproduced on AMD;
    with kit c5cd4b7 the owner reports it gone on the Nvidia machine, "full framerate",
    2026-11-25).
    - `scripts/enter-race.sh` takes `MM2_RACENAME` (clicks on the race name; Amazing
      Grace is 2 down from Blitz's first, `MM2_NAMESHOTS=1` pictures each step).
    - Here the race looks right (modern, original look, the game's own), but sees
      most of the city from the hill: 7,700 to 8,100 draws per frame against about
      2,700 in free roam. At 2560x1440 without a cap: 55 fps, GPU load 45 %.
    - Where our renderer's processor time goes (new timing line "renderer time per
      frame", every 600 frames): waiting for the card 0.01 ms, shadow pass 3.4 ms
      (10,700 draws), reflection probe 3.1 ms (14,000 draws in its two views of the
      frame), main pass 2.7 ms (8,000 draws). Recording a draw costs about a third of
      a microsecond (hypothesis: mostly the crossing from the 32-bit game into
      64-bit code for each of the four Vulkan calls a draw takes, under Wine's wow64).
    - The shadow map and the probe recorded every draw of the frame. Each draw now
      has a bounding sphere from its vertices (`vkr_draw.bound`, `src/vkr/cull.h`,
      host test); the shadow pass leaves out what lies outside the shadow map's square
      (the sun's orthographic view, kept casters too), the probe what lies outside each
      of its 90-degree views, and binds a texture only when it changes. `[vkr] Cull=0`
      is the old way. After: shadow pass 1.8 ms (2,500 draws), probe 0.7 ms (2,500),
      55 to 70 fps; the ground of the picture differs from the uncut run in 0.1 % of
      its pixels (moving people and smoke). Remaining: main pass 2.8 ms, the
      bookkeeping of kept casters 0.75 ms, the game's own drawing about 6 ms.
    - The white (hypothesis with strong support): the renderer draws a texture it
      could not make with slot 0, plain white. `[vkr] TestRefuse=1` refuses every
      new 64x64 texture on purpose: trees, buildings and parts of the road turn white
      as in the owner's report, and with the module's old handling ("try again at the
      next use", every use of every frame, each try converting the pixels and asking
      the driver again) the frame rate fell from 186 to 31 fps (free roam, 1280x960,
      uncapped). Both symptoms together point at textures refused on the Nvidia
      machine. Now a refused texture is tried again after 60 frames (`race -k
      TexturesRefused`, with `TestRetryEveryUse=1` as the old way), and the log says
      for each refusal which step failed with which result, how much texture memory
      is in use, and counts refusals ("TEXTURES REFUSED"). With this kit the owner
      reports the white and the low frame rate gone (reported, no log seen). Why the
      Nvidia machine refused textures before is not established. Hypothesis: the
      retries themselves caused it (each retry of a texture that did not fit asked for
      a new 16 MB block of texture memory until all 256 were taken, after which every
      new texture was refused). A log of that race with this kit would show whether
      any refusal is left ("TEXTURES REFUSED").
    - Also tried: invalid numbers in the modern shaders (they differ between
      vendors: Nvidia's min and clamp tend to turn a NaN into the upper bound, white).
      `[vkr] TestNaN=1` shows such pixels magenta; none in this race on AMD at
      1280x960 or 2560x1440 (five pictures each). Not excluded for Nvidia: the owner
      can run it there.

75. **The renderer's backend split** (2026-11-26). `src/vkr/vkr_vk.c` (1,931 lines) is
    now `vkr_vk.c` (689: shared state, memory, images, start and stop, uploads) and three
    parts it includes, one translation unit as module vkr's parts: `vkr_vk_setup.inc`
    (370: swapchain, pipelines, shadow and probe maps, 2D layer image), `vkr_vk_tex.inc`
    (165: textures, what the card may still use), `vkr_vk_frame.inc` (721: the frame
    and its passes). Whole functions moved, in their old order: the DLL without debug
    information is the same byte for byte as before (reproduced; a first cut that also
    moved three small functions changed the code's layout by 512 bytes and was
    redone). The static test for the two Vulkan functions the validation test ignores
    reads all of the renderer's files now, and a new one keeps them under 850 lines.
    - The full race level on the build before the split (b382df0), run while the owner
      had a heavy AI load running on the same machine: `FreeRoam` failed its frame
      rate check (median 34 fps; 55 to 60 for the first minute, then the game's own
      drawing went from 9 to 25 to 50 ms per frame as the load started; reported
      load, the timing fits it); its other checks passed. The other 22 classes: 72
      tests, all passed. Pushed after that, on the owner's word.

76. **Where the processor's time goes, measured with a profiler** (2026-11-26; AMD,
    2560x1440, uncapped, standing at the start of Blitz "Amazing Grace", about 8,100
    draws per frame; `scripts/cpu-cost.sh` and `scripts/cpu-funcs.sh`, `perf` from the
    flake; logs and profiles `work/report/review/perf-grace-*.log`, `prof-grace-*.data`).
    - The plan from research 74 was wrong: sending each draw's data twice in the main
      pass (`[vkr] TestTwice=1`) added 0.26 ms for 8,000 calls, about 0.03 µs per call
      as timed around the recording (reproduced). Fewer Vulkan calls through one
      shared buffer would not have halved the main pass.
    - The profile (`perf record -p`, 12 s): a third of the game process's samples in
      memory without a file, which is our DLL (Wine loads it that way: its sections are
      not page-aligned; at 0x7a000000, now logged); `ntdll` and Wine's crossings 25 %,
      the AMD driver 9 %, the game 8.5 %. In our code: reading the 2D layer 8 %, the
      kept shadow casters 4.8 % (the hash 3.2 %, the lookup 1.7 %), the new bounding
      spheres 4.2 %, walls, the frame and the capture about 2.8 % each.
    - Clock reads (reproduced): the module now times 100,000 reads at start and logs
      the cost: 114 to 171 ns a read here (a crossing into the system under Wine). The
      capture read it three times per draw, 2.7 ms per frame at 8,000 draws. Now it
      reads the processor's cycle counter (`rdtsc`, rate measured against the clock at
      start and logged), twice per draw in one frame of eight, and turns the sum into
      microseconds once a frame. The two once-per-frame uses (animation time, lights)
      keep the clock. The game's drawing phase went from 6.6 to 3.4 ms; 68 to 84 fps.
    - The 2D layer (reproduced): the scan for anything but the key colour and the
      conversion of 8-bit channels use SSE2 (`src/modules/ovscan.h`, host test against
      the old loops on 4,000 random rows; the functions realign their stack, as Windows
      code keeps only 4 bytes). The DLL as a whole stays plain i686: vector code
      everywhere would change floating-point results throughout. 1.6 to 0.9 ms; what is
      left is mostly the surface lock in Wine's DirectDraw.
    - The bounding spheres: the box is taken while the capture copies the vertices
      (`cull_sphere_box`), no second walk over them (host test: the same sphere).
    - Kept casters: keys and the frame last drawn moved out of the 100-byte records
      into dense arrays (the walk of a frame skips what the game drew without touching
      its record), and the key is two 32-bit lanes (`src/vkr/keyhash.h`; host test: no
      shared key among a million random pieces, at most 20 per table slot). 0.73 to
      0.61 ms.
    - All together: 68 to 87 fps at that start (uncapped), the game's drawing phase 6.6
      to 3.1 ms, capture 2.8 to 1.6 ms, 2D layer 1.6 to 0.9 ms. The renderer's main pass
      went from 3.0 to 3.5 ms in the same runs; capped at 60 fps it takes 2.7 ms: it
      costs more per frame the faster frames come (hypothesis: the driver's work with
      the card busier), not a change of ours. Capped, a frame now needs 9.8 of its
      16.7 ms. The ground of the picture against the uncut run of research 74: 0.3 %
      of its pixels differ (people and smoke moving).
    - What is left, by the profile: Wine's Vulkan layer 10 % (its 32-bit side, by
      function: `vkCmdDrawIndexed` 3.8 %, `vkCmdPushConstants` 3.2 %,
      `vkCmdBindDescriptorSets` 1.4 %, `vkCmdBindPipeline` 1.4 %) with `wow64cpu`
      6.5 %, the AMD driver 13.5 % (pushing a draw's data 4.3 %). So the crossing per
      call is not free after all, around 30 to 60 ns with the driver's part, and the
      draws themselves are the largest share. Next: each draw's data in one buffer,
      read by the shaders by draw number, and draws that share all state sent as one
      indirect call; a shader change (validation, the Nvidia machine owed).

77. **A draw's values sent only when they change** (2026-11-26; AMD, Amazing Grace at
    2560x1440 uncapped, as research 76).
    - Counted per frame in the main pass (timing line "renderer counts per frame"):
      7,998 draws with 3,067 texture, 2,383 pipeline and 1,015 depth layer changes:
      runs of about two draws in one state, too short for indirect draws to pay. Free
      roam: 2,140 draws, 1,046 texture changes.
    - The ceiling (`[vkr] TestTwice=2`: no values sent in the main pass, the picture
      wrong): main pass 3.65 to 2.23 ms, 87 to 108 fps (part of that the card drawing
      nothing much). More than the 0.03 µs per call of research 76 suggested: the AMD
      driver writes the values out at each draw that follows a change (4.3 % of the
      samples), and Wine's side of each call is in the profile (`vkCmdPushConstants`
      3.2 %).
    - Repeats: 4,550 of the main pass's draws (shadow 1,040, probe 1,528) send the same
      128 bytes as the draw before (the city's pieces: no placement of their own, the
      same material). Now a block is sent only when it differs (`push_draw`; the values
      stay with the command buffer across binds of the same layout; the 2D layer's own
      push makes it forget). 8,259 calls fewer per frame; renderer 7.31 to 6.61 ms;
      85 to 88 fps. No shader changed. `[vkr] PushRepeats=1` is the old way;
      `race -k RaceWithOpponents` checks that blocks are skipped, `-k Validation` that
      the layer has nothing to say about it.
    - On the Nvidia machine with kit 26b95f1 (reported by the owner, 2026-11-26, "it works
      now"; their log kept as `work/report/review/nvidia-26b95f1.log`): one clock read
      costs 69 ns there, the cycle counter runs at 2995 MHz; a race drawn at 1920x1080 in
      a 2560x1440 window, about 6,400 draws, the laptop in its balanced power mode, not
      performance (reported): 98 to 103 fps under a frame limit of 144 (the limiter
      waited 0.9 to 4.1 ms per frame: not the cap that holds it), work 3.5 to 9.3 ms
      per frame, capture 2.6 ms, 2D
      layer 0.8 ms, our renderer 4.8 ms (main pass 1.5 ms for 6,000 draws, 3,940 blocks
      not sent again). No texture refused, no exception record. Single frames of 300 ms
      and more at the start (loading). The shader-free changes of research 76 and 77
      hold there.
    - Not built, for now: each draw's values in a buffer the shaders read by draw
      number. What is left to gain is about 3,000 blocks per frame in the main pass,
      roughly half a millisecond, for a change to every shader of the modern look.

78. **Lights of traffic behind the camera** (2026-11-26; asked for by the owner after
    research 71 and 72: without the mirror, cars behind give no light).
    - Cause (confirmed in the code, research 72): our beams and tail lights came from
      glows the game drew, and the game draws nothing behind the camera. Police cars
      were fixed in research 72; ordinary traffic is another class of car.
    - Where the game keeps its traffic (our decompiles and disassembly; addresses in
      `game.h`, functions in the map): the AI map's look-up 0x5348B0 returns car number i
      as i * 0x1A0 + the array at aiMap +0x38, the count a short at +0x40 (300 in San
      Francisco). The address of the look-up was first seen in the reference project
      mm2hook and then decompiled here. The traffic car's draw object (class table
      0x5B590C) returns its placement from its third virtual function 0x553020: the car
      at object +0x14, a pointer to the 3x4 placement at car +0xD8.
    - Not every car of the array is on the map (logs `work/report/review/traffic-explore-*.log`,
      reproduced): unused ones stand at 0 0 0. Cars taken off the map go back into a
      list of free cars (aiMap +0x44, through car +0x90; its length the short at
      aiMap +0x1CA, which 0x53A600 counts down) and keep the place and the placement they
      had: in a 90-second drive up to 119 cars of the list still had a place on a road.
      Taken by place alone, each would have thrown a beam where it was taken off. So the
      list is walked first and its cars are left out; every step must land on a car of
      the array and the length must match the count, otherwise nothing is taken that
      frame ("looks refused" in the log line).
    - Checked against drawn traffic: the beam we make from a drawn car's glows lies on
      the car's forward axis (placement -z; agreement 1.00 in all 33 samples of a car's
      own beam, `traffic-explore-beams.log`), 1.7 to 4 m ahead of the middle (a bus
      7.6 m) and 0.6 to 0.85 m up. A car not drawn gets
      its beam 2 m ahead and 0.75 m up, and a tail light 2 m behind
      (`src/modules/carlamps.h`, host test). The cars drawn in the frame are marked by
      module scene and keep their lights from their glows as before.
    - Only cars out of the camera's view get these lights. A car not drawn although its
      middle is in view stands behind a building (the game leaves out rooms it does not
      see), and its beam would come through the walls (5 to 27 such cars per frame in
      the drives).
    - The lights share a budget (64 per frame: at most 16 beams, 12 small lights, the
      street lamps the rest). In the first version the cars out of view, being the
      nearest, filled the beams to 16 (10 to 14 without them) and took the places of
      the farthest street lamps, mostly with beams that pointed away and lit nothing in
      the picture. So now a car out of view is taken only when its beam reaches the
      picture (a point 12 or 30 m along it in view: `beam_in_view`, host test), its beam
      never pushes out a drawn car's, and its tail lights take only free places. At
      the start of free roam that leaves 1 to 3 such beams instead of 10 to 15.
    - `[vkr] TrafficBehind=0` (or `scripts/ctl.sh <run> traffic`) switches it off;
      `race -k TrafficBehind` (night, free roam): beams made for cars not drawn, no look
      refused; switched off, none. `race -k GameMemoryReads` (evening, rain) read up to
      148 cars, 18 of 18 looks accepted, no exception.
    - Picture (paused, the same frame with and without:
      `work/report/review/traffic-behind/p1.png`, `p2.png`, made by a scratch script
      that pauses, shoots, switches with `ctl.sh traffic` and shoots again): at the
      start in free roam the cars and the wall to the right are lit by traffic beside
      and behind the camera. First version (`first-p*.png`): the picture 7 to 9 %
      brighter on average, 9 to 20 % of its pixels clearly brighter, 0.06 % darker.
      With the limits above: 0.8 and 0.2 % of the pixels brighter, 0.3 % darker, all
      of these on a palm's leaves and a few lit windows (hypothesis: the wind's motion
      and the windows' own changes between the two shots; not checked). Once nothing
      is close behind, no difference (`p3`, `p4`). A small effect.
    - Cost (night, start of free roam, 1280x960, back to back, `perf-tb-on.log` and
      `perf-tb-off.log`, measured on the first version, which made more lights): the
      renderer 1.55 against 1.57 ms per frame, the game's work 3.2 against 3.2 ms, card
      load 27 against 28 %: not measurable. The number of beams
      stays at most 16 (the nearest), so the shaders' work does not grow.
    - The owner's Nvidia machine (kit 7af8485, 2026-11-26, `work/report/review/nvidia-7af8485.log`):
      "works amazingly well" (the owner); 31 statistics periods, no exception, no look at
      the list refused, 84 to 92 cars on the map, 3 to 5 beams and up to 7 tail lights for
      cars out of view.
    - Not done: a long vehicle's lamps are placed 2 m ahead like a car's. A car out of
      view behind a building beside or behind the camera still shines through it, as
      every light of ours does (research 50).

79. **Headlights of a police car that is not drawn strobe** (2026-11-26; open since
    research 70 and 72: a police car seen from its bumper or behind the camera had a
    steady beam while a drawn one flashes).
    - How the game flashes them (our decompiles of 0x4CEB90, 0x4CED50, 0x4C03D0; map
      and `game.h`): the headlights are two turning lamps of the same kind as a light
      bar's (0x4C bytes each, pointer at model +0xB0). With the siren off both point
      along the car's -z. With it on, each frame the first is turned about the upright
      by [0x5CE820] times 42.41 (the constant at 0x5B2D24), the second by as much the
      other way (0x5B2D20); each lamp's glow is drawn by the rule of research 72 (how
      much it points at the camera). One turn takes 0.148 s, nine frames at 60 a
      second: the period measured in research 70. The game does all this only while it
      draws the car, so a car not drawn has no flash anywhere in the game's state.
    - 0x5CE820 read in play: 0.0164 to 0.0169 s at 60 frames a second, the frame's
      seconds (was a hypothesis from its use; reproduced by the reading).
    - For a car of the player's class not drawn with its bar switched on, we turn its
      two lamps by the same rule (the game's constants and frame time, read at run
      time) and give the beam half from each lamp as seen from the camera
      (`siren_headlamps` in `sirenglow.h`, host test; the lamps' exponents read from
      the game). This also holds by day, as for a drawn one. `[vkr] SirenBehind=0` gives
      the steady beam of before.
    - Per frame (`[vkr] ReportSiren`, the player's police car from its bumper at night,
      `work/report/review/siren-unseen-strobe.log`): the beam 7.2 between flashes and
      up to 17.0 at a flash, every nine frames (frames 715, 724, 733, ...). A drawn
      one: 7.2 to 20.8 (research 70); the peak depends on where the camera stands, as the
      game's glows do.
    - `race -k SirenBehind` also asserts the strobing beam and the frame time read; with
      the switch off the beam is steady.
    - The owner's Nvidia machine (kit 7af8485, same log as research 78): seen and
      confirmed by the owner; 112 to 311 strobing beams per statistics period, and the
      frame time read 0.011 to 0.013 s while the log's own count gave 80 to 90 frames a
      second: the frame's seconds at another rate as well. That machine was under heavy
      other load at the time (the owner): its frame rates are no measure of our cost. (The log line names research 78 there; corrected to 79
      after this kit.)

80. **The headlight beams' hard edge beside the roof** (2026-11-26; seen in research 67's
    evening pictures of the VW New Beetle, not changed then).
    - Cause (reproduced, `work/report/review/beam-shapes/evening-0.png`): each car's beam
      is one cone from the point between its two lamps, about 44 degrees to each side,
      fading over only the outer 40 % of that (cosine 0.72 to 0.83). Seen from the chase
      camera that point sits just in front of the roof, and the cone's sides run from
      there across the road as two straight edges.
    - Three shapes to choose from (rule 4), the same moment with each, evening and
      night (`work/report/review/beam-shapes.png`: left to right A, B, C; single
      pictures in `beam-shapes/`): A as now; B soft sides (fading from 60 degrees all the
      way to straight ahead); C as B, the cone's point 1.5 m behind the lamps, so the
      beam is as wide as the car where it leaves it. Made with the test aid
      `[vkr] TestBeam` (the file `mm2fix.beam`, `scripts/ctl.sh <run> beam`, steps it)
      and a new field of a light, `edge` (how much of the cone its side fades over; 0
      keeps 0.4). The shader reads it; with 0 the picture is as before. The Vulkan
      validation run is clean (`race -k Validation`).
    - The owner chose B (2026-11-26). It is the default: `[vkr] SoftBeams` (0 = A;
      `scripts/ctl.sh <run> beam` switches it while the game runs; the test aid
      `TestBeam` and shape C are gone). `headlight_cone` in `carlamps.h`, with a host
      test of how fast each shape's side changes (hard: from dark to full within 10
      degrees; soft: by less than two fifths per 10 degrees out to 60). Cost: the same
      number of lights; each beam covers a little more ground. Checked in play: the
      default shows B, `ctl.sh beam` A (`beam-shapes/default-soft-then-hard.png`).
    - The owner's Nvidia machine (kit 7af8485, same log): seen and confirmed by the
      owner; the shader change ran there without an exception.
81. **The crash at race load with Music ticked: a band that did not load, played anyway;
    guarded** (2026-11-26, Wine 11.0; corrects 37 and 38).
    - Reproduced (`work/report/music/crash-repro.log`): Options > Audio > Music ticked, the
      launcher's `-nomusic` off (`[wine] NoMusic=0`), free roam: read through 0 at
      0x5179B1, stack 0x516DC1 <- 0x438C9A <- 0x433F7F. The audio switches are one word at
      0x6B1670, saved at offset 0x14 of `players/player0.cfg` (stock 0xCF3): bit 4 Music,
      0x800 Ambience, 0x400 Commentary (from the Audio page's code at 0x4F7F40 and the
      setters 0x4F8CB0, 0x4F8CD0, 0x4F8D20); the race class makes its profile from that.
    - The music is DirectMusic (61 segments, their styles, bands and six instrument
      collections in `mm2aud.ar`, `aud/dmusic`; which segments a race or the menu uses is in
      `aud/dmusic/csv_files`). The game reads it through its own loader, a copy of the DirectX
      SDK's sample loader (made at 0x516220, vtable 0x5B4D30), whose file stream opens
      `aud\dmusic\<name>.<ext>` from the archive (0x518AB0). Reproduced in Wine's trace: the
      styles, bands and the 1.5 MB `DLS Collection1.dls` are read from the archive with no
      loose file anywhere.
    - So 37 and 38 had it wrong: the hard-coded directory and the `.sgp`, `.bnp` and `.dlp`
      scans are that loader's ScanDirectory, a stub that returns E_NOTIMPL (0x518530). The
      set-up's last step therefore fails on every system, and its caller (0x517420) goes on
      regardless. The "ScanDirectory" errors are harmless and are not the cause.
    - The cause, read from Wine's source and confirmed by its trace
      (`work/report/music/trace-band-clone.wine.log`): Wine's collection loader keeps an
      `IStream::Clone` of the file at every sample's `data` chunk (`dlls/dmusic/wave.c`), and
      its segment loads every track from a Clone (`dlls/dmime/segment.c`). The game's stream
      answers Clone with E_NOTIMPL (0x518E40). So under Wine no collection and no segment
      track loads, and no band that names a collection ("Failed to load the band, hr
      0x88781150"). The game's error
      printer (0x5170F0) has no case for that code, so nothing is logged. The band of the Big
      Air motif stays 0, and the race's music set-up plays it: the fault. Windows' DirectMusic
      reads samples without Clone (hypothesis: the game shipped like this).
    - Shown by experiment (`[music] TestClone=1`, `clone-experiment.log` and `.wine.log`,
      free roam, Wine 11.0):
      - The clone: one buffer per file and a cursor per clone (`musicstream.h`, host test
        `test_musicstream.c`). Like the game's stream it also answers as
        `IDirectMusicGetLoader`, giving the game's loader.
      - Everything loads: the segments with all their tracks, the free-roam music's own
        instrument collections (`LeTigre.dls`, `TacoLoco.dls`, `DLS Collection2` and `3`),
        and the bands. The race comes up with no fault and no skipped band.
      - It still plays no note. Wine's trace shows the style track initialised and played:
        `style_track_Play` 55 times in about 30 s, each time its stub (`dlls/dmstyle/
        styletrack.c`: it prints "stub" and returns). Every one of the 61 segments carries
        its music in a style track (`sttr`), and only `bigair.sgt` has a sequence track
        besides. Wine's motif track and the composer's transitions are stubs as well.
        Reproduced for Wine 11.0 by its trace. Not tried: listening (the owner's listening
        test of 38 found no music), and Proton, whose Wine may differ.
      - The one collection still missing is the default General MIDI one, which Windows
        ships (`gm.dls`) and Wine does not have ("Failed to load default collection").
      - A first clone without `IDirectMusicGetLoader` (`clone-no-getloader.*`) let no
        track reach the loader for its style ("Failed to load default collection from
        loader, hr 0x80004002"). So the style tracks never loaded there; that run says
        nothing about Wine's playing.
      - The first version of the clone kept a reference to the game's stream between
        phases. The game empties its own memory at every BeginPhase, whatever an object's
        count says, so it faulted in our code (`clone-first-try-own-fault.log`). It now keeps
        no game object and knows a file again by its size and its first and last bytes.
    - The fix, module `music` (`[music] Guard`, on): every method of the music that uses
      a band, the performance, the loader or the composer without checking now checks
      first and skips the step. There are eight wrappers: 0x5179A0 play band, 0x517A00
      playing?, 0x517A40 play, 0x5178C0 load band, 0x516E90 change of piece, 0x516970 load
      motif, 0x516FB0 and 0x517020 volume and tempo. The ninth is the unchecked Stop in the
      teardown at 0x515E0F, now a call to our check.
    - Found one after another with `[music] TestNoPerformance=1` (research 35's experiment:
      the performance's set-up fails): IsPlaying at 0x517A0C, the teardown when leaving the
      menu at 0x515E15, the motif at 0x516AEA. With all of them guarded, the race loads
      (`guard-no-performance.log`).
    - Test: race class `MusicOn`, two starts with Music ticked and `NoMusic=0`.
      `[music] TestBandFails=1` makes every band load fail on any system, so the test does
      not rest on Wine. Then `TestNoPerformance=1`. Both reach the race with no exception
      and the skip logged. Before the guard the first start crashed as above. And the
      first reproduction run again, unchanged, with the guard: Wine's band failure
      skipped, race reached, no exception (`crash-repro-after.log`). "No performance"
      was run as far as the menu, the race load and 18 s standing in the race.
    - Left as it is: `[wine] NoMusic=1` stays shipped. Under Wine 11.0 the music cannot
      sound, and Ambience (`SFAmbience.sgt`) is style-based too. On Windows nothing is switched
      off. Whether the music plays there is still untried, as research 38 said.
    - Audible music under Wine would need a player of our own for DirectMusic styles and
      DLS instruments, or a Wine with style tracks implemented. Not started: it is the
      owner's decision.

82. **The Golden Gate mark and the comparison stills for the realism plan** (2026-11-27;
    the owner asked what modern rendering could do for realism and chose the first tier
    of the options: groundwork, materials, temporal smoothing, sky and haze, camera
    effects. Today's modern look is the base; everything new goes into an "Enhanced
    options" column of the F9 menu, off by default.)
    - The place (reproduced; run `ggb-drive`, log and frame in `work/report/ggb/`): the
      owner drove to the south end of the Golden Gate bridge and marked the view of the
      city they find slowest. There the game draws 10,951 draws per frame (6,808 ground
      and buildings, 2,157 standing objects, 845 vehicle pieces), against about 2,700 in
      ordinary free roam. At 1280x960 capped at 60 fps, kit settings: work 10.3 ms per
      frame, the game's scene 3.4 ms, capture 1.7 ms, our renderer 6.0 ms (main pass 3.3
      for 10,742 draws, shadow map 1.6 for 1,560 draws, probe 0.66 for 3,136 draws).
    - Getting back there (reproduced; run `ggb-warp`): `scripts/spot.sh <run> ggb` warps
      the car to `-1748.1 25.3 -756.5`, turned 222 degrees, and checks the camera
      against the mark: 0.1 m and 0 degrees off. The picture beside the owner's
      (`ggb2-vs-mark.png`) shows the same view; traffic, pedestrians and the drifting
      cloud shadows differ. The city drawn is the same: 6,806 ground and building draws
      and 2,147 standing objects against 6,808 and 2,157. The first try turned the car
      the wrong way (42 instead of 222) and a second stood 1.9 m off; the check is now
      1 m.
    - The stills (made from the marked frame's draw stream, `tools/render_stills.py` in
      Blender 5.1 Cycles, 128 samples, denoised, AgX tone curve, haze laid on from a
      distance picture; `work/stills/final/`, side by side in `work/report/ggb/three.png`
      and `crops.png`):
      today (our renderer, the kit's modern look), *light* (path-traced sun and sky,
      light that bounces, haze; the game's own textures) and *content* (the same light;
      the frame's 392 textures upscaled 4x by Real-ESRGAN on this machine, CC0 materials
      from ambientCG for grass, asphalt (the game's markings kept), pavement and metal,
      window glass and relief from the glass masks).
    - What they show (judged by eye, the owner's verdict owed): at this distance the light
      does more than the content. Sky light, bounced light, soft sun shadows and haze
      make the hillside of houses read as a city under a sky; the game's look is more
      saturated and flatter. The upgraded content sharpens facades and gives the road
      and pavement grain near the camera, but the CC0 grass laid over whole slopes is
      too even and too dark, worse than the game's own grass from afar.
    - Found on the way: a frame dump's textures can be named by comparing them with the
      archive's pictures (`tools/frametexnames.py`: 378 of 392, mean error under 0.04;
      the unnamed ones include the two large ground pictures). Banners are two faces
      back to back in one plane: a path tracer that makes the hidden face transparent
      skips the visible one at the same distance (hypothesis from the picture: half of
      each banner was missing); the stills keep only the face toward the camera for
      such flat two-sided pieces. A volume in Blender's world dims the sun over an
      endless path (the first still was black); haze is laid on afterwards instead.
    - Licensing: the upscaled textures and every still are derived from the game and
      stay in `work/`. The CC0 materials are downloaded into `work/cc0/` for these
      stills only; whether anything like them ships is the owner's separate decision.

83. **What the device offers, where the processor's time goes at the Golden Gate mark,
    and the city's draws joined** (2026-11-27; AMD, Wine 11; first step of the realism
    plan, research 82; baseline and runs in `work/report/bench/`, `scripts/bench.sh`).
    - What the device offers (reproduced; new log line "what this device offers", once at
      start): through Wine's 32-bit Vulkan layer our DLL sees Vulkan 1.4.354 with
      `KHR_acceleration_structure`, `KHR_ray_query`, `KHR_ray_tracing_pipeline`,
      descriptor indexing, buffer device address, indirect draw count; acceleration
      structures 1, ray queries 1, indirect draws with first instance 1, draw parameters
      in shaders 1, textures chosen by index 1 (any index, partly bound, update after
      bind). So ray tracing and drawing many draws from one buffer are open to the
      renderer here. The Nvidia machine and the Steam Deck are owed (their logs will
      carry the line).
    - Baseline at the mark (`base-1280`, `base-2560`; capped at 60 fps, kit settings, 45 s
      per run, three readings): at 1280x960 work 9.3 to 9.6 ms per frame, the game's scene
      3.2 ms (our capture included), capture 1.7 ms, renderer 5.6 to 5.75 ms (main pass
      3.2 to 3.3 ms for 10,600 draws with about 4,800 texture and 3,600 pipeline changes,
      shadow map 1.2 to 1.35 of which 0.65 to 0.71 the kept casters, probe 0.66). At
      2560x1440 work 11.0 to 11.3 ms, capture 1.9 to 2.0, renderer 6.4 to 6.5.
    - Where the city's vertices come from (reproduced, `[vkr] ReportSources=n`; frames at
      the race start, not at the mark): of the city's solid draws only about a quarter
      come from the same memory with the same bytes as in the frame before, 60 % from the
      same memory with other bytes, and 1,400 to 1,600 draws come from 370 to 440 places.
      The game builds the city into memory it reuses within and between frames: a piece
      cannot be known by its address, only by what it holds (as the kept shadow casters
      are, research 49).
    - Ceilings (reproduced; test switches `[vkr] TestSkipCity` bits 1 main, 2 shadow map,
      4 probe, and `TestSkipCityCapture=1`; the picture is wrong in these runs): the
      city's draws cost the main pass 1.8 ms (3.25 to 1.5), all three passes 2.35 ms
      (render 5.7 to 3.3), work 9.4 to 7.1 ms. Left out of the capture as well (render
      2.5, capture 0.7 ms): work 5.1 ms, and the game's "scene" fell from 3.2 to 2.2 ms,
      so that figure holds our capture. The city's draws in the shadow map (0.2 ms) and
      the probe (0.35 ms) matter little; the main pass's 6,800 do, at 0.26 µs each.
    - Run lengths in the marked frame (offline, `mm2fix.mark1.frame`): 3,566 solid draws
      without a placement of their own fall into 190 groups of one texture and state; the
      3,242 see-through draws that write depth (the faint layer of cloud shadows over the
      city) into 3. Research 77's runs of about two draws are the game's order, not the
      number of states.
    - The city's draws joined (`[vkr] BatchCity`, on; no menu line, the owner's rule of
      2026-11-27: optimizations that leave the picture alone are always on): pieces of the
      city (kind WORLD, no placement of their own, depth tested and written, not additive)
      are grouped by everything a draw sends (pipeline, texture, depth layer, lights, the
      block of values); each group's indices are copied together behind the frame's own
      (`src/vkr/batch.h`, host test `test_batch.c`: order kept within a group, groups in
      the order of their first piece, equal hashes of different states never joined) and
      drawn in one call where the first piece was. See-through pieces come after all
      solid ones. Used in the main pass, the shadow map and the probe. No shader changed.
    - Result at the mark (reproduced, `batch-1280` against `base-1280`): main pass 3.2 to
      3.3 ms to 2.2 ms (6,806 city draws in 305 calls; shadow map 214 in 2, probe 2,390 in
      109), shadow pass 1.2 to 1.35 to 1.1 ms, work 9.3 to 9.6 ms to 8.1 to 8.3 ms per
      frame, about 13 % of the processor's frame. The picture (paused at the mark, run
      `batchcmp`): joined against one by one 0.15 to 0.23 % of pixels apart, two
      pictures of the same paused scene 0.12 to 0.31 % (water, grass grain and wind keep
      moving); the difference images show the same pattern. `race -k CityJoined` holds
      it: picture, calls, and the main pass's time in both states in one paused run.
    - Left for later: what remains of the main pass (4,100 draws of standing objects,
      vehicles, people) are draws with placements of their own: the same mesh at many
      places, for drawing by instance from one buffer. The capture's 1.1 ms for the city
      could shrink if pieces known by content were kept on the graphics card between
      frames (the owner's wish: the city kept, for speed and later for ray tracing).

84. **Motion vectors** (2026-11-27; groundwork of the realism plan for temporal smoothing
    and motion blur; worked out only while something wants them, so far the test view
    `[vkr] MotionShow=1`).
    - Not a second output of the scene pass: the modern look's blended draws use the
      second colour of dual-source blending, which allows one colour target. A pass of its
      own after the scene (`src/vkr/vkr_vk_post.inc`, the new home of the enhanced
      options' passes): first the camera's motion for every pixel, from the scene's depth
      and the last frame's camera of the road view (`motion_cam.frag`, the place in the
      world worked out as `ao.frag` does); then the draws that moved since the last frame
      drawn over it with their two placements (`motion.vert`, `motion.frag`), the depth
      test made by hand against the scene's depth (no depth target: the same with and
      without multisampling; the scene's first sample is read). Target: two half floats,
      the change of place in fractions of the picture, 100 = not known (another view's
      part of the picture, a cut).
    - What moved (`src/vkr/motion.h`, host test `test_motion.c`; `vkr_motion.inc`): a
      draw with a placement of its own is known again by module scene's object, its place
      among the object's draws, its index count and texture; found in the last frame with
      another placement, it moved. Not found, the same placement, or a jump of more than
      20 m in a frame (put back on the road, warped): not moved, the camera's motion is all.
      Views are matched by their rectangle on the picture; a camera that moved more than
      25 m or turned more than about 32 degrees in a frame is a cut (not known). The seam
      carries both in fields of their own (`vkr_pass.prev_view`, `prev_proj`,
      `prev_valid`; `vkr_draw.prev`, `vkr_frame.prev_worlds`).
    - Seen (reproduced, run `mo`, the test view at the Golden Gate mark): standing, the
      picture is dark but for passing traffic; driving on, the ground near the camera
      moves, most at the bottom and the edges, while the player's car, moving with the
      camera, stays dark but for a thin rim where the scene's first depth sample is the
      ground behind it. 300 to 740 draws per frame moved; the first statistics lines
      count jumps (the warp) and three cuts. `race -k MotionVectors` measures both
      pictures. A frame without the option is drawn exactly as before (the pass does not
      run); but its final pass named the motion target for the test view, which such a
      frame never writes (the validation layer objected in every frame; nothing showed):
      corrected in research 87. Cost: to be measured with the first option that uses it.

85. **The city kept between frames on the processor's side: tried, slower; the grouping's
    hash made cheaper** (2026-11-27; AMD, the Golden Gate mark, 1280x960 capped; runs
    `prof-ggb`, `keepcmp`, bench `keep-1280`, `hash-1280` in `work/report/`).
    - Profile at the mark after research 83 (`perf`, 12 s, `scripts/cpu-funcs.sh ggb`;
      shares of all the game process's samples): our capture 8.5 %, `wall_layer` 6.1 %,
      the grouping's hash 3.6 %, `vkr_render` 3.6 %, the bounding spheres 3.3 %, the kept
      shadow casters' key and lookup 4.6 %, `main_push` 1.9 %.
    - The experiment (one cheap try before building more, how we work 7): every solid
      piece of the city, the first time it is seen, stored with its converted vertices,
      indices, box and wall plane, known again by three vertices' bytes, its counts and a
      sum over its indices; found, copied in one go (the wall layer still looked up each
      frame from the kept plane and box: the same result). The picture stayed the same
      (paused at the mark: 0.13 to 0.21 % of pixels apart, the scene by itself 0.11 to
      0.30 %; no kept piece changed). But the capture took 2.13 to 2.24 ms against 1.76,
      and work per frame 8.5 to 8.7 ms against 8.1 to 8.3 (reproduced). A piece is about
      eight vertices the game has just written, still in the processor's cache; finding
      it in a store of 45 MB costs several cache misses (table, record, vertices), more
      than converting it again. Taken out again (hypothesis for why, from the numbers).
    - So keeping the city pays only where it saves more than the lookup: on the graphics
      card, where ray tracing needs the city kept anyway (acceleration structures). There
      the pieces' stable ids would come from the same kind of key; left for that step.
    - What was done instead: the grouping's hash (`src/vkr/batch.h`) takes the first six
      words of a draw's key and the last sixteen, not the sixteen of its placement, which
      are the same for every piece of the city; groups are still compared by all words.
      Main pass 2.2 to 2.05 ms, probe 0.59 to 0.54, work 8.1 to 8.3 to 7.9 to 8.1 ms per
      frame (bench `hash-1280` against `batch-1280`). From the baseline of research 83
      (9.3 to 9.6 ms) that is about 15 % less of the processor's frame at the mark.
    - Left: the wall layering (6 %) and the kept shadow casters' lookup (4.6 %) are what
      remains of size in our part; the game's own drawing (about 1.5 ms) and Wine's
      crossings are outside it.

86. **Temporal smoothing, the first enhanced option** (2026-11-27; `[vkr] Taa`, off as
    shipped, the F9 menu's new "Enhanced options" column; AMD; runs `taa1`, `taacmp`,
    `test-taa`, bench `taa-1280` against `now-1280` in `work/report/bench/`).
    - The chain (`vkr_vk_post.inc`): with an enhanced option on, the final pass is split
      (`post.frag` compiled three times): the scene with its occlusion and reflections is
      composed into a picture in linear light (COMPOSE); temporal smoothing makes the
      picture to show from it (`taa.frag`); the final pass (FINAL) brings that to the
      screen with exposure, the tone curve and sharpening. With every enhanced option off
      the frame is drawn exactly as before.
    - Temporal smoothing: the road view's camera is shifted by a fraction of a pixel each
      frame (the Halton points of bases 2 and 3, eight in turn; the motion vectors take the
      shift out again); each pixel is this frame's sample mixed with the last result
      (share 0.9, less with fast motion), fetched where the motion vectors say the surface
      was, kept within mean +- 1.25 sigma of this frame's 3x3 neighbourhood (luma and
      chroma) so that what was uncovered leaves no trail, mixed with bright pixels counted
      less. Two result pictures used in turn (the frame of slot i writes picture i and
      reads the other). Then sharpening against the four neighbours (`[vkr] TaaSharpen`,
      50 %).
    - People near the camera are drawn with their vertices already in the world and
      animated: their motion cannot be followed, and a walking person left a faint trail
      (seen, run `taa1`). The motion pass now marks such draws "not known": nothing is
      taken from earlier frames there.
    - Seen (reproduced, paused at the Golden Gate mark, toggled in the same scene): the
      smoothed picture is 0.27 to 0.31 % of pixels apart from the plain one, at edges and
      thin structures (a sign's lattice is smoother), against 0.01 to 0.1 % for the paused
      scene by itself. Whether it is steadier cannot be told from a paused scene: the
      shifted samples keep a few edge pixels moving (288 changing pixels with smoothing,
      132 without, in one run; 650 and 1,379 in another). Driving on at 32 mph the picture
      showed no trails. The owner's eye is owed.
    - Cost at the mark, 1280x960, capped at 60 fps: graphics card 24 to 26 % load; the
      processor's work per frame 7.9 to 8.3 ms to 8.4 to 8.7 ms (the motion vectors'
      matching and pass, "passes after" 0.02 to 0.15 ms).
    - Tests: `race -k TemporalSmoothing` (it ran; the picture changes at its edges by more
      than the scene's noise and by less than 1.5 % of pixels), `-k ValidationEnhanced`
      (the validation layer with every enhanced option on: clean), and the static level
      checks that every enhanced switch ships off. The frame data per view grew to 1,024
      bytes (room for the options to come).

87. **The camera effects: lens, bloom, automatic exposure, motion blur, depth of field** (2026-11-27; enhanced options, each off as shipped, with a
    strength; AMD, the Golden Gate mark at 1280x960 capped at 60 fps; the owner waived the
    stills before building for this package and reviews the result).
    - The chain (`vkr_vk_post.inc`, the camera effects in `vkr_vk_post2.inc`): it now runs
      while any enhanced option is on, not only temporal smoothing: the scene composed, then
      smoothing if it is on, then the camera effects, then the final pass. Effects that
      read one picture and write another use the composed picture and a scratch picture of
      the same shape in turn (the smoothed history is never written by them). Every picture
      a shader of the chain names is drawn once (an empty pass) before it is first read,
      also while its effect is off. The pictures' sets read through the linear sampler
      (the effects read between pixels). With every enhanced option off the frame is drawn
      as before (the chain does not run). Plain logic in `src/vkr/camfx.h` (host test
      `test_camfx.c`). Each effect's values in the frame data: `frame_ubo.enh` (vkr_vk.c).
    - Lens (`[vkr] Lens`, `LensStrength` percent, 100 as shipped; final pass,
      `post.frag` FINAL): colour fringes (red drawn 0.25 % larger and blue 0.25 % smaller
      than green about the centre: about 1.5 pixels at the corners at 1280 wide), a
      vignette in linear light before the tone curve (the corners a fifth darker, the
      middle of the long edges about a tenth), and film grain after the tone curve: two
      draws of a whole-number hash (pcg3d) of the pixel and the frame summed, up to 2.2 %
      of the display range at mid grey, a third of that in deep shadow and highlights.
      Not in another view's part of the picture (the map).
    - Seen (reproduced, run `test-lens`, paused at the mark, switched on in the same scene):
      the corners are darker, the sky shows a fine moving grain, the fringes are visible
      only at high contrast edges near the corners (lamp posts against the sky). `race -k
      Lens`: the four corners (128x96 pixels each, display values) keep 0.93 of their
      brightness against 0.999 in the middle; two frames with grain differ by 1.1 % in the
      sky strip against 0.22 % without (the clouds drift).
    - Cost (bench `lens-1280` against `now-1280`): graphics card 27 % load against 24 %
      (the composing pass of the chain and the longer final pass); the processor's work per
      frame 8.0 to 8.2 ms against 7.9 to 8.3 ms, "passes after" 0.02 ms.
    - Bloom (`[vkr] Bloom`, `BloomStrength` percent, 100 as shipped; `bloom.frag`): no
      threshold (changed in research 92: a soft knee, added, not mixed), from the picture in linear light after smoothing. Six halvings (to 20x15
      at 1280x960), each from 13 taps in five boxes (Jimenez 2014; the first halving
      weights each box by 1 / (1 + its luminance), so that one very bright pixel does not
      flicker through the chain, and counts what is not a number as black); then back up,
      each level the halved one plus the smaller one spread by a 3x3 tent. The final pass
      mixes the result (the sum of the six, divided by six) into the picture at 5 %
      before exposure: light is spread, not added (until research 92). The chain's sets are written once when
      the pictures are made; every picture's set names the bloom's result as binding 1.
    - Seen (reproduced, run `test-bloom`, paused at the mark by day): a faint veil; the
      dark things against the sky (lamp posts and their arms, in the strip above the pause
      panel) 4.3 % lighter in display values (the paused scene by itself 0.08 %), the sky
      1.3 % darker, the whole picture 0.6 % lighter. By day at the mark there is little
      very bright light; bloom shows most at night and on bright reflections (not yet
      looked at; the owner's eye is owed).
    - Cost (bench `bloom-1280`): graphics card 26 % (24 % without enhanced options; the
      reading moves by a point or two between runs), the processor's work 8.0 ms per
      frame, "passes after" 0.04 to 0.05 ms (eleven small passes recorded).
    - Automatic exposure (`[vkr] AutoExposure`, `AutoExposureStrength` percent, 70 as
      shipped): the bloom chain's halvings down to the first level no wider than 64 pixels
      (40x30 at 1280x960; only those when bloom is off) are copied into a buffer the
      processor reads when the frame's slot comes round again, two frames later. There
      (`camfx.h`, host test `test_camfx.c`): the light meter, the mean of log2 luminance
      weighted towards the centre (1 at the centre, 0.25 at the corners; what is not a
      number left out); the eye follows it with a time constant of 1 s (wall-clock time,
      as paused scenes keep drawing); the picture is multiplied before the tone curve by
      2 to the power of strength x (target - eye), within +0.6 and -1.5 stops (since research 95 within 0 and +0.6: it never darkens). The target,
      -3.6, is the meter's reading standing at the Golden Gate mark by day with the kit's
      settings (bench `exposure-1280`: -3.62 to -3.64; the same at the cruise start), so
      that there the picture stays as it was. Strength 0 is today's fixed exposure, exactly.
    - Found on the way (reproduced): with the game paused the meter reads -4.27 at the
      mark against -3.63 (hypothesis from the reading: the game draws the pause panel into
      the scene, so our renderer meters it). So pausing with automatic exposure on lightens
      the picture: 2 s after Escape the hill and sky at the top right are 1.17 times as
      bright in display values as without it (bench pictures `exposure2-1280-paused.png`
      against `base2-1280-paused.png`, 0.436 against 0.373). Visible and open: the meter
      could leave out what the game draws over the scene, or the eye could stand still
      while the game is paused. The exposure test therefore stands at the mark unpaused. And the
      first buffer for the reading was in the first host-visible coherent memory, which
      here is the graphics card's own memory across the bus: reading its 9.6 kB took
      "preparing" from 0.22 to 0.82 ms per frame (bench `exposure-1280`). In memory the
      processor reads through its cache (`exposure2-1280`): 0.25 ms.
    - Seen (reproduced, `race -k AutoExposure`, runs `test-exposure-day`,
      `test-exposure-night`, standing at the mark, switched on in the same scene, the hill
      and sky at the top right measured): by day the meter reads -3.61 to -3.62, the
      factor is 1.003 to 1.010 and the picture 1.001 times as bright; at night the meter
      reads -5.7, the factor stays at the limit (1.516, +0.6 stops) and the picture is
      1.21 times as bright in display values: lighter, but still night (sky black, lamps
      the brightest things). Whether a lift at night is wanted at all is for the owner;
      `AutoExposureStrength` and the limit set it.
    - Cost (bench `exposure2-1280`): graphics card 26 %, the processor's work 8.0 to 8.2 ms
      per frame, "preparing" 0.25 ms (0.03 ms for the reading), "passes after" 0.04 ms.
    - Motion blur (`[vkr] MotionBlur`, `MotionBlurStrength` percent = the shutter, 50 as
      shipped: half a frame; `mblur.frag`, from one picture of the pair into the other,
      after smoothing): each pixel the mean of 10 samples along its own motion vector over
      the shutter's time, centred on the pixel, their start shifted per pixel and frame by
      a whole-number hash; the blur at most 4 % of the picture's width; nothing where the
      motion is not known. Depth decides what counts (McGuire et al. 2012): a sample in
      front of the pixel counts as far as its own blur reaches the pixel, one behind as far
      as the pixel's blur reaches it, two at the same depth both ways. So the player's car,
      which moves with the camera (motion under half a pixel), is left as it is, and
      neither it nor the ground beside it is smeared over the other. It turns the motion
      vectors on (`motion_wanted`).
    - Seen (reproduced, runs `test-mblur-blur` and `test-mblur-sharp`: from the mark the car
      drives off for 2.5 s, 37 mph in both): the grass and pavement at the bottom are
      smeared towards the edge of the picture (fine detail 0.71 and 0.24 of the picture
      without), a passing car is smeared along its way, the player's car (number plate and
      bumper: 0.93 of its detail) and the distant city stay sharp. `race -k MotionBlur`.
      On the way: module warp turns the car by its angle from where it faces, so a second
      warp in the same run (after driving) left the car facing elsewhere; the test uses two
      runs. And twice a picture came from the window with its frame (1328x1008, possibly
      seconds old) instead of the compositor; the test takes it again and checks the size.
      In a later run (`test-mblur-blur`, 07:03) gamescope wrote no picture for three
      requests in a row (5 s each, no late file in /tmp) while the car drove on and
      crashed; the cause is not known (reproduced once, hypothesis: the compositor's
      screenshot stalls under some condition while a key is held). The class now fails
      as "NOT RUN" when the drive has no picture from the compositor.
    - Cost (bench `mblur-1280`, standing at the mark: the pass runs, most pixels leave at
      once): graphics card 27 %, the processor's work 8.1 to 8.3 ms per frame, "passes
      after" 0.13 to 0.16 ms (the motion vectors' pass, as with temporal smoothing). Its
      cost while driving is not measured.
    - Depth of field (`[vkr] DepthOfField`, `DepthOfFieldStrength` percent, 30 as shipped;
      `dof.frag`, from one picture of the pair into the other, before motion blur): the
      focus is the nearest depth of 5 x 3 points in the lower middle of the road view
      (the car in the chase views, the road ahead in the bumper view), kept within 3 and
      40 m; within four times that distance nothing is blurred, beyond it the circle of
      confusion grows as a thin lens's focused there (largest radius x (1 - that distance
      / distance)); the largest radius 0.6 % of the picture's width at 100 % (2.3 pixels
      at 1280 wide as shipped). A gather of 24 taps on a golden-angle spiral within the
      pixel's own circle, each counting only as far as its own circle reaches the pixel:
      the sharp car is not smeared over the blurred ground beside it. Not in another
      view's part of the picture.
    - The first version focused the lens on the car itself (5 m): at 40 % the street 10 to
      30 m away, the lamp posts and the taxis there were soft too, and the picture looked
      like a miniature (run `test-dof`, its first pictures; seen, judged by eye; those
      pictures were overwritten by the next run and not kept). A lens that
      softens the far city at all, focused at 5 m, softens 15 m to two thirds of that. So
      the sharp range was widened to four times the car's distance (a choice of look, not
      physics: nothing nearer than the focus is blurred either), and the default lowered
      from 40 to 30 %.
    - Seen (reproduced, `race -k DepthOfField`, paused at the mark, switched on in the same
      scene, at 40 %): the hillside of houses left of the pause panel and the city seen
      through it keep 0.36 and 0.35 of their fine detail, the player's car 1.00; the street,
      the near lamp post and the taxis stay sharp. At 30 %, as shipped (the same class in
      the final run): 0.45 and 0.42, the car 1.00; bench `dof-1280-paused.png`.
    - Cost (bench `dof-1280`, 30 %): graphics card 29 %, the processor's work 7.8 to 8.0 ms
      per frame, "passes after" 0.03 ms.
    - Validation: `race -k ValidationEnhanced` (every enhanced option on) is clean. A new
      class, `ValidationEnhancedEach`, switches each option on alone for 4 s, then all of
      them (the states between, where a picture a shader names may not have been written).
      Its first runs failed on one message, `VUID-vkCmdDraw-None-09600` (an image read in
      the layout of one never written), which is older than this package (reproduced;
      evidence in `work/report/camfx/validation-*`): it came with every enhanced option
      off, also with the DLL of a4e9e3b. With the layer's limit of ten messages a kind
      lifted (run `valtoggle`) it came once a frame, from the race on until the moment
      the first enhanced option drew motion vectors, and never after; nothing else came
      while each option was on alone or all together. The cause: since research 84 the
      plain final pass names the motion target (for the `MotionShow` test view), which no
      pass writes while every enhanced option is off. The last clean base `Validation`
      run was at 03:51, before research 84 (04:10); `ValidationEnhanced` never saw it
      (its options draw motion vectors from the start). Fixed: the test view moved into
      the chain's final pass (`post.frag` FINAL; `MotionShow` now runs the chain), so the
      plain final pass names what it named before research 84. On the way two wrong
      guesses (the warp, a texture of the load) were ruled out by runs.
    - All of them together with temporal smoothing (bench `allcam-1280`): graphics card 31 %
      against 26 % for the kit's settings in the same hour (`base2-1280`; `now-1280` read
      24 % in the morning: the load moves by about two points between runs, so the single
      effects' 25 to 29 % are near that spread), the processor's work 8.3 to 8.6 ms per
      frame against 7.8 to 8.1, "passes after" 0.17 to 0.19 ms. Stills for the owner
      (standing at the mark, all on and then all off; the traffic differs):
      `work/report/camfx/all-day-off-on.png`, `all-night-off-on.png`; each effect's
      pictures beside them. Owed: the owner's eye on every default, and the kit on the
      Nvidia machine (how we work 5; the validation layer is clean here). Not run or not
      looked at: bloom alone at night (only together with the others); motion blur's cost
      while driving; depth of field while driving (its focus is the nearest of 15 depth
      points each frame, not smoothed: it may jump when something passes close in front
      of the car); the shaders' variants without multisampling (the kit and the tests use
      4x). Automatic exposure at night sits at its limit (+0.6 stops), in effect a fixed
      lift there.
    - Dropped: the lens (2026-11-27). In a live session with every enhanced option on the
      owner found that it "makes everything blurry which I hate" (the colour fringes shift
      red and blue apart by up to two pixels towards the edges); asked whether to keep the
      corners and the grain without the fringes, the owner chose to drop it all. The
      vignette, fringes and grain in `post.frag`, `[vkr] Lens` and `LensStrength`, the menu
      line, the switch file and race class `Lens` are gone; `frame_ubo.enh[3]` is unused.
    - Dropped: depth of field (2026-11-27). The owner looked at it live and found it "just
      terrible"; asked whether to redo it subtly or drop it, the owner chose to drop it.
      The pass, `dof.frag`, its settings (`[vkr] DepthOfField`, `DepthOfFieldStrength`),
      menu line, switch file and race class are gone; `frame_ubo.enh[4]` is unused. The
      cover pipelines after the temporal smoothing are numbered 8 motion blur, 9 and 10
      the bloom chain. What is written above about it stays as the record of what was
      built.

88. **The sky and the haze, two enhanced options** (2026-11-27; `[vkr] Sky`, `SkyStrength`,
    `[vkr] Haze`, `HazeStrength`, each off as shipped; AMD, the Golden Gate mark at 1280x960
    capped at 60 fps; the owner waived the stills before building for this package and
    reviews the result; pictures in `work/report/sky/`).
    - What the game gives (reproduced; new statistics line "the game's light in the last
      frame", runs `before-*` at the mark, logs in `work/report/sky/`): the light the frame
      takes for the sun (the brightest travelling downward) and the haze colour of the road
      view, by time and weather: noon travels -0.22 -0.84 -0.49, colour 0.95 0.90 1.00, haze
      0.63 0.67 0.78; morning -0.58 -0.20 0.79, 0.90 0.90 0.80, haze 0.98 0.90 0.78; evening
      0.86 -0.20 0.47, 1.00 0.95 0.80, haze 0.94 0.78 0.65; night -0.46 -0.38 0.80, 0.40 0.60
      1.00 (the moon, blue), haze 0.08 0.08 0.16; cloudy -0.43 -0.84 -0.32, 1.00 1.00 1.00;
      foggy -0.17 -0.99 0.00, 0.90 0.90 0.90; raining -0.43 -0.84 -0.32, 0.70 0.60 0.60. The
      game's fog at the mark runs from 600 to 1,000 m. So neither the sun's height nor the
      shadows' strength tells night from day: the moon travels 38 % downward (the morning
      sun 20 %), and the sun shadows are drawn at full strength on a clear night (research 47
      chose that; `fr.sun.w` is 0 in rain, with `Shadows=0` or without module scene, and in
      the reflection probe's views). The
      light's colour does tell: white and bright by day, blue and dim at night. The seam
      now carries that light whatever the shadows (`vkr_frame.sun_travel`, `sun_color`, and
      `weather`).
    - The game's sky (looked at in the archive, `tools/tex.py`; names read from the
      pictures, hypothesis): one painted dome per weather and time (`sky_pn_f` clear noon,
      `sky_pa_f`, `sky_pd_f` dusk, `sky_pm_f` night; `c`, `f`, `r` cloudy, foggy, rain),
      clouds painted in. Kind "sky" of module scene.
    - The sky (`src/vkr/sky.h`, mirrored in `modern.frag`; host test `test_sky.c`): the clear
      sky is Preetham, Shirley and Smits' analytic daylight model (1999; brightness and
      colour each a Perez function of the angle from the zenith and from the sun, turbidity
      2.4), worked out per pixel of the game's sky draws. Where the game's sky is coloured
      (its blue by day: colourfulness 0.55 to 0.75, measured) the model takes its place (since
      research 92 only its light: the colour stays the game's);
      its clouds (bluish white and grey, below about 0.45) stay as painted. Its brightness
      is tied to the game's: the clear horizon at right angles to the sun is 0.75 times as
      bright as the view's haze colour. Within 17 degrees of the horizon the colour is the
      haze colour's, at the model's brightness (Preetham's horizon is a little pink). The
      game's own fog then fades the far city into the sky behind it in each direction (the
      model's horizon is brighter towards the sun), not into one flat colour, so the far
      end meets the sky without a step. The sun: a disc (0.4 degrees, 20 times the sky's
      brightness at the sun) and a glow round it (falling to 1/e at 1.8 and 6.6 degrees),
      half as strong through the game's painted clouds. Daylight comes from the light's
      colour (`sky_daylight`): 1 at noon, morning and evening, 0 at night. Weather: clear
      all of it, cloudy half of the blue and 30 % of the sun, fog and rain none: there the
      game's own sky stays. The reflection probe draws its six views with the same shader
      and the frame data of the road view, so reflections show the same sky (seen in the
      test view `ReflShow=2`, run `sky4-probe`: the upward view shows the model's blue, the
      glow round the sun and the dome's clouds); the disc is left out there (water, paint
      and glass add their own glint). Every view but one looking straight down (the map)
      gets the sky and the haze, the rear mirror's as well (not looked at).
    - Three things changed after the first pictures (reproduced, runs `sky1-noon`,
      `sky3-evening-sun`, `sky4-probe`): tied 1:1 to the haze colour and without a roll-off,
      the sky looking towards the noon sun (the mark faces 18 degrees from its direction,
      57 degrees below it) was nearly white, 0.75 0.82 0.96 in display values against the
      game's 0.28 0.44 0.75. Now the brightness rolls off towards three times the tied
      level, and the colour is 1.3 times as far from grey as the model's (choices of look,
      not physics: Preetham's day sky is paler than a photograph of one). Facing the
      evening sun, the model replaced the game's painted sunset with a pale glow; Preetham's
      fit is weakest with a low sun. Now the model's share falls to nothing below about 10
      degrees of sun (full from 30): morning and evening keep the game's dawn and dusk and
      get the sun's disc and glow only, which sit inside the bright patch the painting has
      there (`work/report/sky/evening-sun-*`). And the first colour limit for clouds (0.10 to
      0.35) took the bluish clouds round the dome's top for sky (seen in the probe's upward
      view); now 0.25 to 0.55.
    - The haze (`modern.frag`, after everything else of a surface): light from a surface d
      metres away keeps exp(-tau): Rayleigh's extinction at sea level (5.8, 13.5, 33.1 per
      million metres for red, green, blue) plus the aerosols' (20 per million at sea level
      on a clear day), the latter thinning with height over 600 m (the integral along the
      path, `sky_haze_path`: the bay is hazier than the hills); both taken 8 times as thick (4 since research 92)
      as real air (the game's far city is a kilometre away and its fog ends there; a real
      view shows this much over several kilometres). In its place comes the air's light:
      (since research 92 per channel by the shares of molecules and aerosols, the former
      in the clear sky's blue 30 degrees up) the model's clear sky just above the horizon in that direction (brighter and warmer
      towards the sun, bluer away from it), by daylight and weather mixed with the game's
      haze colour (at night, in fog and rain the haze colour alone). Light that is added
      (glows), where the game fogs it, is only dimmed (which kinds the game leaves unfogged
      was not established); reflections, lamps' light and the reflection pass's mirror
      value are dimmed alike; the sky is not hazed, and only what the game fogs is (its
      world). The first version hazed every draw of every view but the map, and the game's
      pause panel, which it draws into the scene with a camera of its own (a second view,
      no fogged draws), turned pale in fog (reproduced, `race -k Haze`, run
      `test-haze-fog`, later overwritten by the same class: the panel 0.15 lighter in
      display values; the pair kept as `work/report/sky/haze-fog-panel-first-version.png`,
      left without, right with the haze). Weather thickens it: cloudy 1.4, foggy
      2.5, raining 2 times. At 100 %, from the camera at the mark, a surface 600 m away keeps
      about 84 % of its light (blue 78 %), one 10 m away all but 0.3 % (host test). The
      game's own linear fog still comes after and hides the far end as before.
    - Seen (reproduced, `work/report/sky/<when>-four.png`: off, Sky, Haze, both, toggled in
      one run each, standing at the mark, unpaused, the traffic differs; `<when>-off-both.png`
      the two ends; judged by eye): by day (`day`) the sky towards the sun is a paler,
      lilac-tinged blue with the game's white clouds kept, deeper blue facing away from the
      sun (run `sky5-away`, towards the bridge); the hill and the far city are paler and
      bluer with the haze, the street and the car as before. The far end with both on
      (`day-far-end-both.png`, run `final-day`, enlarged): the farthest towers fade into the
      sky behind them without a step (seen); measured, the far city just under the skyline
      against the sky just above it, red green blue: 0.39 0.42 0.50 against 0.48 0.56 0.74
      with both off, 0.44 0.48 0.59 against 0.54 0.59 0.74 with both on. Facing the evening sun
      (`evening-sun`) the painted sunset stays and the sun stands in it as a small white
      disc in a soft glow; at the mark in the evening and in the morning (sun behind or to
      the side) the sky is as before, the haze warm. At night, in fog and in rain the sky is
      the game's; the haze dims the far lamps a little at night, greys the far end a little
      more in fog and rain (the game's fog still hides it). Cloudy: the gaps between the
      painted clouds take half of the model's blue.
    - Tests: host `test_sky.c` (off gives all zeros; zenith darker and bluer than the
      horizon; brighter near the sun; the tie to the haze colour; a low sun warms the
      horizon under it; daylight from the logged lights, the moon is night; no blue and no
      disc at night, in fog and rain; cloudy in between; the haze's transmittance at 600 m
      and 10 m; the path thins with height; nothing undefined without a sun); the static
      level checks that `modern.frag` writes out the same constants as `sky.h`. `race -k
      Sky` (6 tests, passed; runs `test-sky-day`, `-away`, `-evening`, `-night`): paused by
      day the sky above the pause panel changes by 0.224 in grey (the paused scene by itself
      0.002); facing away from the noon sun (heading 222, towards the bridge) the model's
      sky high up is 0.33 0.50 0.71 and just above the horizon 0.38 0.54 0.72 (the game's
      0.19 0.39 0.77 and 0.24 0.41 0.74: the model is darker and bluer overhead too, but
      paler than the game's painting); facing the evening sun the 80x80 pixels round it
      are 0.83 against 0.66, the sky 18 degrees from it 0.506 against 0.515; at night the
      sky stays black (0.0003 both). A first form of the overhead test used the paused view
      towards the noon sun, where the sky 30 degrees from the sun is brighter high up than
      at the horizon (0.57 0.65 0.80 against 0.54 0.61 0.77): that is the model's
      circumsolar light, not a fault; the test now faces away. `race -k Haze` (4 tests,
      passed; runs `test-haze-day`, `test-haze-fog`): the hillside of houses left of the
      panel keeps 0.74 of its fine detail (0.0165 to 0.0123), the city through the panel
      0.83, and both move towards the colour of the sky beside them; the car's back changes
      by 0.005 in grey, the grass beside it by 0.012 (it sways by itself); in fog with sky
      and haze on, the fogged far end changes by 0.007 and 0.004. ValidationEnhanced and ValidationEnhancedEach
      (now with sky and haze switched on alone) clean, with Validation, ValidationOriginalLook,
      TemporalSmoothing, CityJoined and Lens in the same run (21 tests); smoke (11) and static
      (44) passed. Those run at night in rain,
      where the sky's branch does not run (no share, no sun) and the haze does; neither adds
      a pass, picture or descriptor, the frame data per view stays 1,024 bytes (the
      values take `enh[5]` to `[11]`).
    - Base untouched: with both off every value the shaders get is 0 and the new branch is
      not entered (`fogc` is the haze colour, as before). `race -k Sky` and `race -k Haze` switch
      their option on and off again in one paused scene and compare the picture before with
      the one after: sky 776 pixels apart by more than 2 %, the paused scene by itself 668
      over a second (0.06 % of the picture; in the last run, with the longer noise, 4,892
      against 2,517: the paused scene varies from run to run); haze 1,219 against 832 (`haze-day-test/`). A first
      run of the haze's form failed by a little (3,147 pixels against a limit of 3,011): the
      two pictures are 13 s apart and the cloud shadows drift over the city in that time (the
      difference lay on the ground and along edges, not where the haze acts: the far city
      0.006 in grey, the near road 0.011). Both now also measure the paused scene over the
      same 13 s (two more pictures after switching off) and take the larger noise.
    - Found on the way (reproduced, `race -k MenuKeys`): the menu test pressed Down 30 times
      for "the last line, which saves"; since the second column (research 86) the save line
      is the 25th of 41 lines (37 before this package), and 30 presses land in the enhanced
      column, where Return on a percent line does nothing ("settings saved" missing). With this package's five lines
      as well as with the 12 before, so not caused by them. The test now counts the presses
      from the menu's table.
    - Cost (benches `base3-1280`, `sky-1280`, `haze-1280`, `skyhaze-1280` in
      `work/report/bench/`, one after another, standing at the mark, 1280x960 capped at 60
      fps): graphics card 27, 27, 27 and 26 % load (the reading moves by a point or two
      between runs: no cost shows at this size); the processor's work per frame 7.6 to 7.9,
      7.5 to 7.9, 7.5 to 7.6 and 7.5 to 7.6 ms, main pass 2.0 to 2.1 ms in all four,
      "preparing" 0.21 to 0.23 ms (the sky's values are worked out once per view). The
      haze adds per pixel a few exponentials and powers and the clear sky's three Perez
      functions; its cost at larger sizes and on the Steam Deck is not measured.
    - Owed and open: the owner's eye on every default (above all the sky at noon, which is
      paler than the game's painted blue looking towards the sun, and the haze's strength);
      the kit on the Nvidia machine (how we work 5); the cloud limit is a rule of thumb (a
      saturated cloud would be replaced, a pale patch of painted sky kept); the haze has no
      shadowed air (no light shafts) and its colour is the horizon's, also for a surface
      seen above the horizon; London not looked at; the rear mirror's view not looked at;
      the sky while driving and turning (only standing views were taken); the shaders'
      variant without multisampling not run.
    - Dropped: the haze (2026-11-27). In a live session with every enhanced option on the
      owner found that it "makes distant objects dull and boring"; asked, the owner chose to
      drop it and to have the game's own fog reshaped in its place (research 95). Its code
      (`sky_haze_path`, `sky_haze_through`, `sky_air`, the Rayleigh constants, `[vkr] Haze`,
      `HazeStrength`, the switch file, race class `Haze`) is gone; `frame_ubo.enh[11]` keeps
      only the sky's roll-off in w.

89. **Physical materials, an enhanced option** (2026-11-27; `[vkr] Materials`,
    `MaterialShine`, off as shipped; AMD, the Golden Gate mark at 1280x960 capped at 60
    fps; the owner waived the stills before building for this package and reviews the
    result; pictures in `work/report/materials/`). The last effect of the first tier.
    - What it does (`src/vkr/shaders/material.glsl`, included by `modern.frag`; the same
      model in `src/vkr/material.h`, host test `test_material.c`): the city's dry surfaces,
      standing objects and props (kinds world, standing, prop; not water, lacquer, glass,
      glows, the sky, vehicles, people; of blended layers only the cut-outs) keep the
      diffuse light the game gave them and get a microfacet specular on top: GGX
      (Trowbridge-Reitz), Smith's height-correlated masking, Schlick's Fresnel, F0 0.04 for
      dielectrics. For the sun: in the colour of the light the frame takes for the sun
      (research 88), as bright as the game lights the place (its vertex light for the city,
      a lit object's light over its colour), only where the shadow map lets the sun through,
      by daylight (none from the moon) and weather (cloudy 30 %, fog and rain none). For the
      surroundings, where reflections are on: the reflection probe round the specular's
      main direction (leaning to the normal with roughness), nine taps in a cone as wide as
      the lobe (the probe has no smaller levels), times the specular's directional albedo
      (Karis' fit to the split-sum table). Energy is kept: the diffuse light is multiplied by
      1 - that albedo at the angle of view and by 1 - the albedo at the sun's angle times
      the sun's share (Kelemen and Szirmay-Kalos' coupling); metal loses its diffuse light
      as far as it is metal. The host test integrates the specular over the hemisphere and
      finds the fit within 0.02 (dielectric, views from 0.3 up; at flat angles the fit is
      lower, never more than 0.02 above), the sun's share taken within 0.02 to 0.05 of what
      its specular throws back, nothing taken at strength 0.
    - The classes (`material.h`, `MAT_*`: roughness, metalness, share of the specular):
      walls and objects of no other class 0.85, 0, 1; asphalt 0.76; concrete 0.82; road
      paint 0.50; grass 0.85 with 5 % of the specular (a lawn's blades hide their sheen from
      each other); bark 0.90, 0.8; leaves 0.55, 0.3; metal 0.45 with metalness 0.5, its
      reflectance its picture's colour in display values (mid grey 0.55: about zinc);
      painted 0.38. Metal and painted come from the game's texture names
      (`src/modules/vkr_texnames.h`, which now holds every name rule; the earlier ones,
      water, glass, ground, plants, unchanged and checked by the host test): metal is
      metal, pole, lightpost, railing, rails, manhole, grate, steel, chrome; painted is the
      props (p_...) but banners, cardboard, fruit, flowers, wood and trees, and signs,
      signals, meters, mail and news boxes, telephones, bollards, fences, dumpsters, bins,
      the Golden Gate bridge's steel and trusses; never a vehicle's (v...), rust, concrete
      or brick (sign-named textures are real signs: the gate in Chinatown, the wharf's, the
      lettering on Ghirardelli's, London's metro and castle signs, looked at in the archive). Over the archive's 3,665 names that gives 18 metal and 87 painted ones (the
      list in `work/report/materials/`, game data); at the mark 4 and 19 to 20 are drawn.
      The detailed car stays lacquer whatever its texture's name. On the ground and on
      plants the class follows the picture's colour at the place, blended (no step): asphalt
      or concrete by the picture around (as the ground's grain tells them), road paint where
      the grain found it, grass where it is green; trunk or leaf. A green surface of no
      other class counts as grass (some large ground pictures have no name the game gives,
      research 82). The normal: the ground's joint slopes, the maps' relief on walls, a lit
      object's own normals (round poles), else the face's.
    - What changed after the first pictures (reproduced, runs `mat-day` to `mat-day4`,
      `mat-h222*`, `mat-night*`; pictures overwritten as they were taken, the numbers kept
      here): the first build made every rough surface facing the sun grey with sheen (the
      whole picture 17 % brighter, the lawn pale), with three faults at once, not separated
      by runs: the sun at pi x its colour, pi counted twice (the light passed in must be a
      white diffuse surface's, the specular holds the pi), grass at 40 % of the specular.
      Now the sun's specular follows the game's light at the place (the city's baked light
      varies: in a test view near the sun's colour on the open ground at the mark, 0.5 to 0.8
      of it on the buildings). The grass blades' tint made that light look brighter on
      lawns: it is now taken before the picture and the ground's detail. With the sun's
      specular the picture was 2 to 5 % brighter whichever way one looked (facing away from
      the sun too: the sun's back-lobe on walls); the sun's share taken from the diffuse
      light was added to keep energy, and at the mark it changed the picture's mean by less
      than 0.1 % (hypothesis from the numbers: the sheen there lies in directions the
      coupling averages over).
      Street metal fully metallic mirrored the sunlit lawn in a lamp's arm, dark green (the
      probe is taken at the camera, not at the arm): metalness 0.5. The lamps' highlights
      on every surface at full strength made the night 39 % brighter and the metal poles
      under their lamps white; with the lamps' own diffuse light as the limit still 5 %:
      now on the ground only, at half strength and at most 0.3 times the lamps' diffuse
      light there (a choice of look).
    - Seen (reproduced; `work/report/materials/day-off-on.png`, `evening-sun-off-on.png`,
      `night-off-on.png`, `rain-off-on.png`, `away-off-on.png` and the crops
      `day-road-crop-off-on.png`, `evening-road-crop-off-on.png`, each left (or top) off,
      right (or bottom) on, standing at the mark unpaused, final build, the traffic
      differs; judged by eye; nothing burnt out or murky in any of them): by day the asphalt facing the sun has a
      grey sheen with a touch of the sky's blue, the pavements a little, the far grass a
      little paler, the metal lamp posts lighter and bluer (they mirror the sky), the
      buildings nearly as before. Facing the evening sun the pavement and road ahead glare
      where the low sun is mirrored. At night the street is as before but for a faint sheen
      under the lamps. In rain the wet ground is as before (its own reflections; the dry
      materials stay off it), walls and poles nearly so.
    - Brightness (a measurement, not a limit: the brief first asked for the day's brightness
      to stay within a few percent, and the shares of grass and lamps above were chosen
      with that in view as well as by eye; the owner dropped that requirement on
      2026-11-27, the effects are meant to change the picture, as long as nothing burns out
      or turns murky. Grass at 5 % of the specular, asphalt at roughness 0.76 and concrete at
      0.82 were set under the dropped limit and have not been judged again by eye since (the
      grass's share did not move the box the change was meant for, which was mostly road);
      the lamps' limit stays for another reason, at full strength they burnt the poles white
      (run `mat-night`, the pair in `work/report/materials/night-first-version-off-on.png`).
      Grey, the whole picture, final build, runs
      `mat-fin-*`, unpaused and paused): facing nearly into the noon sun (the mark's view,
      18 degrees from it) 3.7 % brighter standing, 2.8 % paused; facing away from it 1.0
      and 0.8 %; facing the evening sun 1.8 and 1.4 %; at night 4.8 % standing (the passing
      traffic alone moved it by 2 % there) and 1.9 % paused; in rain 0.5 and 0.2 %.
    - Tests: host `test_material.c` (off all zeros; noon, night, fog, rain, cloudy; the
      energy checks above; asphalt 30 m ahead with the sun 12 degrees up ahead 1.05 per unit
      of light against 0.015 seen from close by and 0.009 with the sun behind; metal's
      highlight more than ten times asphalt's and narrow; the names); static: the classes'
      values and the fit's constants the same in `material.glsl` and `material.h`. `race -k
      Materials` (6 tests, passed; runs `test-materials-day`, `-evening`, `-night`, final
      build): paused at the mark by day the asphalt left of the panel 0.262 to 0.319 in grey
      (the paused scene by itself 1.000), the metal pole's top 0.378 0.377 0.514 to 0.317
      0.360 0.514 (bluer: 0.405 to 0.427 of its sum), the whole picture 1.029 times as
      bright (printed, not held to a limit); switched off again 1,093 pixels apart from
      before (the paused scene by itself 677); facing the evening sun the road and pavement
      ahead (under the panel) 1.177 times as bright; at night the whole 1.019. Nothing
      burns out: by day and at night no more than 0.3 % of the picture may turn white that
      was not (0 here; the first night version, lamps' highlights everywhere at full
      strength, turned 0.8 % of it white: run `mat-night`). The statistics lines are checked
      in the night and evening runs (by day the option is on for only about 8 s). An earlier run of the class
      with the evening limit at 1.1 measured 1.106 there (the traffic differs from run to
      run); the limit is now 1.06. Without the option the asphalt, pole and evening tests fail.
      `race -k ValidationEnhancedEach` (the layer with each enhanced option on alone, the
      materials among them, then all; at night in rain): clean, 4 tests passed. Of the
      regression classes, in one earlier run with the final shaders: CityJoined, Haze,
      Materials passed; Sky's evening test failed once on drifting clouds (the sky away from
      the sun 0.5165, 0.5066 eight seconds later and 0.4944 nine seconds after that, the
      option alone switched between the last two; materials off in that class; evidence in
      `work/report/materials/sky-evening-flake/`), then passed in a second run together with
      TemporalSmoothing and the base Validation class. ValidationEnhanced and
      ValidationOriginalLook were not run here (the owner runs the regression set).
    - Base untouched: with the option off `fr.mat[0].x` is 0 and the block is not entered;
      moving the noise functions into `noise.glsl` gave the same SPIR-V but for two
      source-extension annotations (compared with spirv-dis); the new material bits in a
      draw's flags (16384 metal, 32768 painted) are read by nothing else; the frame data
      grew by 48 bytes within its 1,024. The probe's views and the map get no materials.
    - Cost (benches `mat-base-1280`, `mat-on-1280`, `mat-base2-1280`, `mat-on2-1280` in
      `work/report/bench/`, one after another, standing at the mark, 1280x960 capped at 60
      fps, the kit's settings with and without the option): graphics card 31 and 31 % load
      against 27 and 26 % (four to five points: nine taps of the probe and the model per
      pixel of the city); the processor's work per frame 7.5 to 7.8 ms against 7.5 to 7.9
      ms, main pass 2.03 to 2.09 ms in all four, "preparing" 0.21 to 0.23 ms: no cost on the
      processor's side. Larger sizes and the Steam Deck not measured.
    - Owed and open: the owner's eye on every value (above all the asphalt's sheen towards
      the sun and the far grass); the kit on the Nvidia machine (how we work 5; the
      validation layer is clean here); the probe is taken at the camera, so what a surface
      far from it mirrors is only roughly right (seen: the lamp's arm and the lawn); no sky
      ambient term (a surface facing up lit more by the sky; optional, not done); the moon
      makes no highlights; London, the rear mirror's view, driving and the shaders' variant
      without multisampling not looked at; the validation classes run at night in rain,
      where the sun's branch does not run (it adds no descriptor or picture).

90. **Faster game tests: a race set up in memory, and no waiting for the run timer**
    (2026-11-27; the owner found the game tests far too slow).
    - Where a race class's time went (reproduced, run `test-taa`): the game reaches its menu
      a second after our DLL loads; clicking through the Races page (police slider 20
      times, time, weather, vehicle page, fixed pauses) took 23 s; the race itself loads in
      under half a second; and every class then waited for the game's run timer (150 s for
      a one-minute class) although its script was done after 60 to 70 s.
    - The run timer: `drive()` (tests/common.py) ends the game with `pkill -x midtown2.exe`
      as soon as the drive or script is done (commit cb9be8c).
    - The Races page: what it chooses is kept only in memory, in the session state behind
      GAME_STATE_PTR (`players/player0.cfg` came out of a race start byte for byte the same;
      `player0.sav` holds the car's name, "vpbug" for the New Beetle, and the city). Its
      layout was read in mm2hook as a cross-check (its dgStatePack; names not taken) and
      confirmed by our own dumps (`[racesetup] Enabled=1` and a file `mm2fix.statedump`; run
      `rs1`): police density a float at +0x10 went from 1.0 to 0 as the slider went down,
      the time of day at +0x54 from 1 to 3 after two steps to night, the weather at +0x58
      from 0 to 3. +0x08 held 0.5 and +0x0C 0.25 (traffic and pedestrians by the
      reference); +0x14 held 8.0, a count, not a density.
    - Module racesetup (a test aid, off by default): writes the values of `[racesetup]`
      (Time, Weather, Cops, Traffic, Pedestrians) into that state on every tick; the menu
      resets them once as it loads, and they are written again. Then one click on Quick
      Race and one on Go Drive start the race as wanted: menu to race in 6 s (run `rs2`:
      night, rain, no police, as the screenshot shows). `scripts/enter-race.sh` has the fast
      way (`MM2_FAST=1`); `drive()` uses it with the section made from MM2_TIME and
      MM2_WEATHER unless a class needs the Races page (MM2_RACE, MM2_RACENAME, MM2_CITY);
      `scripts/spot.sh` and `scripts/bench.sh` use it too.
    - Together: `race -k Lens` took 64 s, against 154 s for a class of that kind before.

91. **Lights fade in and out instead of popping** (2026-11-27; reported by the owner: "very
    visible light pop-in when a car enters the visible range").
    - Cause (from the code, confirmed by the numbers below): the night lights (research 50,
      69, 78) are made anew every frame from what the game draws and has. A car's beams and
      lamps appear at full strength in the first frame it is drawn or becomes one of the
      nearest that get a light, and vanish in the frame it stops; out of view behind a
      building it gets no light on purpose (nothing shines through walls). Making lights
      start earlier would not catch the last two, so they fade.
    - `src/vkr/lightfade.h` (plain logic, host test `test_lightfade.c`): every light of the
      frame is followed from frame to frame (the same kind: beam, small light or lamp;
      within 3 m of where it was; pointing within 60 degrees of the same way, so an
      oncoming car's beam at the same place is another light). A new light starts dark and
      reaches full strength in 0.5 s, eased at both ends; one that is gone stays where it
      was last and goes out in 0.4 s. The frame's lights keep their places in the
      renderer's list (nearest first, the list cut at its end: at night it is always full,
      64 lights); a light going out gets one of 16 places above them (below: at first it got only room left over, which at night was none). A first version put the
      lights going out among them, so that one of the frame's lights could drop off the end
      while its track went on rising, and pop when it came back; the host test now has the
      case. A tracker full of lights going out gives its dimmest one up for a new light.
    - `[vkr] LightFade` (on in the code and the kit; `scripts/ctl.sh <run> lightfade`). The
      tracker also runs with it off, for the statistics line "vkr: lights fading in or out":
      how many lights were fading at once and the strongest light in the frame it came on.
    - Reproduced and measured (run `test-lightfade`, free roam at night in San Francisco,
      standing at the start while traffic passes; `race -k LightFade`): without fading the
      strongest light in its first frame was 44.6 (the sum of its colour; a headlight beam
      at full strength), with fading 0.02 to 0.19. Lights fading at once in the last ten
      seconds of each half: 9 with fading on, 8 with it off, so steady lights are not
      started again by the following (a light lost by it would count as fading).
    - Cost: a list of at most 160 lights per frame on the processor (96 at first); not measured apart, too
      small for the statistics lines.
    - Not shown in stills: a fade lasts half a second; the owner judges it live.
    - The owner's look (live, night cruise, 2026-11-27): the fade-in works; but a car
      overtaken, whose lights vanish behind, still cut off at once. Cause (reproduced from
      the log): at night the frame's 64 places are always taken (street lamps fill the
      rest), and lights going out got only room left over, so none. Now the seam carries
      80 (`VKR_MAX_LOCAL_LIGHTS`; modern.frag's block the same size, a static test checks
      it), the frame's own lights are still chosen up to 64 (`LIGHTS_CHOSEN`, the pictures
      of lights that are on unchanged), and the rest is for lights going out, the
      strongest first (a far lamp leaving the end of the list has already faded by
      distance). The statistics line gives the strongest light going out that found no
      place. Run `test-lightfade` after the fix: 1.12 once, in the camera's swing at the
      start (41 lights changing at once), else 0.00; `race -k LightFade` asserts under 2
      (a beam is about 45, a lamp 35). The extra places cost the graphics card only while
      lights are going out (at most 16 more in the per-pixel loop); not measured apart.
    - Also seen in that run: in the race's first frame after loading, the long frame step
      brought new lights up at full strength at once (44.6). A frame step now counts for
      at most 0.05 s when a light comes up (`LF_MAX_STEP`; host test); then 0.40.

92. **The enhanced options keep the game's colours** (2026-11-27; reported by the owner after
    a live look by day in clear weather: "the physical sky is very dull and in comparison to
    the original renderer the colors are all washed out with the effects on ... I want it to
    be more realistic but keep the vibrancy of the original which gives the game character").
    - Measured (reproduced; runs `colours-before` to `colours-after4`, `work/colours.py`;
      pictures in `work/report/colours-*`): standing at the Golden Gate mark at noon, clear,
      not paused, the original renderer, the modern base, each enhanced option alone and all
      on. HSL saturation proved a poor measure (it rises as pixels darken); chroma, the mean
      of a pixel's largest channel less its smallest (0 to 255), is the one used. Before:
      original 51.8, base 50.1, all on 36.9; the sky band 98 in the base, 51.8 with the sky
      option, 48.1 all on; the city in the distance 28.0 in the base, 24.9 with haze, 25.7
      with materials, 25.9 with bloom. TAA, exposure, lens (by design: darker corners) and
      motion blur within the noise (about 1 in the city box).
    - Causes (each from a measurement):
      - The sky: Preetham's colours in the band a level camera sees (3 to 15 degrees up)
        are the haze colour's (chroma 32 to 37, `sky_seen` turns the low sky to it); the
        game paints that band in a strong blue (94 126 192, chroma 98). Printed from the
        host logic at the noon values.
      - The haze: all of its own light was the game's haze colour (pale by day), at 8 times
        real air on top of the game's own fog.
      - Materials: the hill and the near grass took a white sheen (the hill 56 79 40 to
        63 84 52; in linear light about 0.011 of the sun's colour). A debug picture of the
        classes (one run, `matdebug`, not committed) showed both counted as grass (share
        0.05): the sun's specular at a grazing angle is large enough even so. A first guess
        (grass judged by its picture alone; then by a ratio) changed nothing and was kept
        only as the cleaner rule (grass judged by the colour as drawn, a ratio).
      - Bloom: every pixel gave a share (no threshold), mixed at 5 %: the wide blur of the
        whole picture greyed every colour a little.
    - Fixes, one principle: colour from the game, light from the models.
      - Sky (`sky.h`, `sky_shaped`; mirrored in `modern.frag`): the game's colour scaled by
        the model's brightness in the direction against its brightness 10 degrees up at
        right angles to the sun, within 0.5 and 2.5: brighter towards the sun, deeper
        overhead, the game's level and colour in between.
      - Haze (`sky_air`): its own light per channel by the shares of the dimming, the air's
        molecules (Rayleigh) in the model's clear sky 30 degrees up along the view, the
        aerosols in the haze colour; `SKY_HAZE_SCALE` 8 to 4.
      - Materials (`material.h`, `mat_tint`, `mat_tinted`): on rough dielectrics (roughness
        0.6 to 0.75 and above, not metal) the specular brightens the surface in its own
        colour, as much light as before; road paint, painted things and metal keep the
        light's colour.
      - Bloom (`camfx.h`, `camfx_bloom_part`; `bloom.frag`): only light above a soft knee
        (1.0 in linear light, half width 0.5) spreads, and the result is added at half its
        strength, not mixed; the chain's fourth channel carries the full luminance down to
        the level automatic exposure reads (`camfx_meter` reads it), so the meter reads as
        before (`race -k AutoExposure` passes unchanged).
    - After (run `colours-after4`): base 50.3, all on 49.0 (97 %), the original 51.7; the sky
      band 101.1 all on, 107.6 with the sky alone (the base 98.3); materials 50.4, bloom
      49.9, haze 49.0, the sky 51.6 alone in the whole picture. What is left is the haze in
      the distance (the city box 25.2 against 28.3), by design and at half the thickness;
      `HazeStrength` sets it. Bloom at night (run `test-bloom-night`): the dark round the
      lamps' heads 2.3 % lighter.
    - Tests: host tests for `sky_shaped`, `sky_air`, `camfx_bloom_part`, the meter's channel
      and `mat_tint`; static checks that the shaders' copies match; race class `Colours`
      (each option alone at least 97 % of the base's chroma, haze 95 %, all on 95 %, the
      sky with all on at least the base's); `Bloom` rewritten (by day the colours stay, at
      night the lamps glow); `Haze`'s near check measures the grass only (the car's paint
      and chrome mirror the hazed distance: the bumper changed by 0.0083, the haze itself
      about 0.001 at 6 m).
    - Street level (run `colours-street`, on the boulevard among traffic, warp 22 2 146,
      noon; `work/report/colours-street-compare.png`; moving traffic makes the boxes noisy):
      the whole picture 41.0 all on against the base's 41.1 (the original 44.3); the sky
      band 89.5 all on, 91.0 with the sky alone, against the base's 100.1: still a clear
      blue, deeper at the top and lighter towards the horizon (the model's gradient), which
      is what lowers the band's mean.
    - Owed: the owner's eye, by day and at night; the Nvidia machine for the shader changes.

93. **The distant city as bright as the game's own renderer** (2026-11-27; reported by the
    owner after research 92: looking from the Golden Gate mark at the city "the buildings in
    the distance are still so dull and dark", then "maybe it is the shadow side?").
    - Measured (reproduced, run `city-parts`, `work/colours.py` with each part of the modern
      look switched off alone; the houses on the hill behind the Palace of Fine Arts, box
      540x70+360+160): brightness (display values, 0 to 255) 95.1 in the modern base, 114.6
      with the game's renderer; with sun shadows off 114.1, every other part (ambient
      occlusion, reflections, surface detail, relief, ground) within 1 of the base. So the
      shadows; and the shadow map reaches 120 m there ("reach 120" in the log), the hillside
      lies several hundred metres off.
    - Cause (from the code): the shade multiplies the game's colour by 0.50 0.55 0.68 where the
      sun does not reach and on every surface turned away from the sun. The cast shadows fade
      out at the map's reach (`beyond`), the turned-away term did not: in the distance only
      half of the model was left, darkening without casting. At the mark one looks towards
      the noon sun, so the fronts seen are the turned-away sides (the owner's guess was right
      as far as the sides go).
    - Fix: the turned-away term fades out with distance too, from the map's reach to three
      times it (here 120 to 360 m): far off the game's own light comes back, as beyond the
      cast shadows; within the reach nothing changes. Brightness of the hillside 113.1 (run
      `shadeA`), colour as before.
    - Walls in the shade (the owner's choice of a second variant, run `shadeB`): a wall of
      the city in the shade also takes the light the sunlit ground throws at it: 0.66 0.67
      0.74 instead of 0.50 0.55 0.68 where the game baked the light; where the game lights a
      wall itself, 32 % red, 27 % green, 19 % blue of the sun's light the shadow takes come back
      (the same amounts). Only draws of the city (kind world): cars, poles and pedestrians
      stay as they were (the first version took every upright surface and lightened the
      pedestrians at the mark). It changes nothing at the hillside (beyond the reach). A
      debug picture (one run, `dbg-street`, not committed) showed the building on the left of
      the boulevard baked, as most of the city is. Measured paused on the boulevard, shadows
      on against off (runs `wallshade-without`, `wallshade-with`, same frame, the control
      93.0 both times): the wall keeps 0.603 of its red and 0.786 of its blue without, 0.729
      and 0.826 with (`work/report/wallshade-pair.png`). Race class `WallShade`. A first
      street check in moving traffic (in `Colours`) passed with and without the term (the car
      stood elsewhere each run) and was dropped; a switch file a broken-off run left behind
      started one run with shadows off: `drive()` now removes every switch file `ctl.sh`
      writes before the game starts (it did so 5 s after, too late, and for half of them).
    - Test: `race -k Colours` takes a picture with the game's renderer as well; the
      hillside in the base at least 93 % as bright (before 83 %; run `test-colours` 99 %).
      `SunShadows`, `Validation` pass.

94. **Streets shaded in broad daylight: kept shadow casters of another version** (2026-11-27;
    reported by the owner in a live session with every enhanced option on: "some street parts
    just completely shaded although they are in the broad daylight", at the Golden Gate mark
    and in the Marina; the session's view kept as `work/report/shade-fault-owner-view.png`,
    the cross street 38 41 52 against 74 73 77 around it).
    - Reproduced (runs `shade-via-mark`, `test-keptcasters` before the fix): warp to the
      Golden Gate mark, then to the owner's place in the Marina (camera -1537.4 22.4 -407.2,
      heading 69), paused: the cross street ahead keeps 0.79 of its light with the sun shadows
      on. Warped there directly (runs `shade-owner`, `shade-owner-all`) it is not shaded, with
      or without the enhanced options: it needs the street seen from afar first.
    - Cheap experiment first (rule 7): `[vkr] KeepCasters=0` (run `shade-via-mark-keep0`):
      the street lit. So the casters kept since research 49. (Three earlier runs, `shade-keep0`,
      `shade-survey0`, `shade-skipcity`, put their switch into a second `[vkr]` or `[scene]`
      section, which is not read: they show nothing.)
    - Cause, in two parts (each by an experiment with a build of its own):
      - The game draws each block (room) of the city in one of four versions by distance:
        beyond 300 m version 0, beyond 100 m 1, beyond 50 m 2, else 3 (0x445820 decompiled, the
        distances at 0x5C5708 read with rizin). Research 49 kept every piece in every version
        and named that as a limit. Fix one: module scene tells the renderer each piece's block
        and version (`scene_block`, the seam's `block` and `detail`), and of a block the
        renderer's shadow map takes kept pieces of the version the game draws it in this frame
        only, or of the finest version known when the game does not draw it
        (`src/vkr/keepblock.h`, host test `test_keepblock.c`). The log line "shadow casters
        kept" counts them ("1188 left out"). The street stayed shaded (0.789).
      - Leaving out every kept piece without a block lit the street (experiment C); leaving
        out only the city's (experiment D) as well: the casters were the quads each block
        leaves in the game's batch. The game draws that batch once after all blocks, a draw
        per texture across them (0x4A5620 decompiled), so a draw mixes blocks and versions
        and its make-up changes with the blocks in sight; every mix was kept (2719 such
        pieces, about half of them flat). Fix two: while the renderer casts sun shadows,
        module scene has the batch drawn after each block (the game's own routine, as its
        flush calls it; `[scene] BlockQuads=0` for the old way): the quads then belong to
        their block and its version.
    - After (run `test-keptcasters`): the cross street 69.23 with the shadows on, 69.20 off;
      still 719 kept pieces drawn in place of what the game left out (research 49's purpose).
      The reverse order (the Marina, then the mark; run `rev-mark`) shows no shaded patch.
      Cost at the place, paused: the processor's work per frame 10.5 to 11.2 ms against 12
      to 15.7 ms in the experiment builds there; main-pass calls 244 against 243. The
      picture at the mark with and without the batch drawn per block (runs `bq1a`, `bq1b`,
      `bq0`, paused): the two runs with it differ from each other by 4.6 (mean of the
      difference, display values), from the run without by 3.9 and 4.7: within the noise
      (traffic, pedestrians, the grass's grain).
    - Test: race class `KeptCasters` (the mark, then the Marina, paused: the cross street at
      least 0.95 of its light with the shadows on; kept pieces still drawn; pieces of other
      versions counted).
    - Also from that session: the owner could not start a rainy night race. The live ini had
      `[racesetup] Enabled=1` (a test aid), which sets every race to its time and weather:
      noon and clear. Live sessions no longer get it.

95. **The distance fog reshaped, in place of the haze; the lens dropped; automatic exposure only lifts** (2026-11-27; the
    owner in a live session with every enhanced option on: "the lens effects makes everything
    blurry which I hate and the distance haze makes distant objects dull and boring").
    - Asked, the owner chose to drop both (the lens: research 87; the haze: research 88), then
      asked whether the haze could rather "look like the usual fog, like replace the fog".
    - What the game's fog is (reproduced, research 88's logs): linear in distance from its
      start to its end (by day in San Francisco 600 to 1000 m), to one colour. It hides where
      the game stops drawing; everything beyond its start loses colour and contrast evenly.
    - Enhanced option `[vkr] Fog` (off as shipped; `FogStrength` percent, `FogLow` percent;
      `scripts/ctl.sh <run> fog`): `src/vkr/fog.h` (`fog_seen`, host test `test_fog.c`;
      `modern.frag` has a copy the static level checks) takes the game's fog f (0 at its
      start, 1 at its end) to f^(1 + 2 x strength): at strength 100 half way through the
      range 0.125 of fog instead of 0.5. From 80 % of the way the game's own fog comes back
      (a smoothstep to all fog at the end), so the edge stays hidden. `FogLow` lets a share of
      it lie low: above the water it thins by e every 60 m. In the game's fog and rain
      (weather 2, 3) nothing changes: there the fog is the weather. It acts only on draws the
      game fogs (the pause panel stays out); `frame_ubo.enh[3]` carries strength and low share.
    - The target agreed first (rule 4): stills at the Golden Gate mark, unpaused (runs
      `fog-late-u`, `fog-low-u`; `work/report/fog-stills-unpaused.png`): the game's own
      renderer, the modern look with the game's fog, reshaped, reshaped and lying low. The
      owner chose "clear for longer" (`FogLow=0` by default). Measured in those stills (fine
      detail of the city seen above the pause panel's place, mean difference to a 2-pixel
      blur, display values): the game's renderer 4.20, the modern look with the game's fog
      4.15, reshaped 5.01, lying low as well 5.54; the hillside's colour (chroma) about the
      same in all (42.5 to 42.7). The first stills were taken paused (runs `fog-late`,
      `fog-low`): the panel hides the far city, useless for judging.
    - The lens was taken out whole (`post.frag`'s fringes, vignette and grain, the menu
      lines, `[vkr] Lens`, race class `Lens`); `frame_ubo.enh[3]` went to the fog.
    - Automatic exposure only lifts now (the owner, 2026-11-27: "should never make the picture
      darker than the baseline. It does not look good on noon"): `camfx_exposure` no longer
      lowers a bright scene (until now by up to 1.5 stops, `CAMFX_DOWN_EV`, gone); host test
      `test_camfx.c` and race class `AutoExposure` (`test_never_darker_than_the_base`: every
      logged factor at least 1, by day and at night) check it.
    - Also: the race classes that pause at the mark lingered (the owner: "these tests linger
      and wait at the end for no good reason once the menu is opened"): they slept 22 s for
      two statistics lines every 10 s. Test switch `[vkr] TestStatsEvery` (seconds) and
      `wait_stats` in `tests/test_race.py`: they now ask for a line every 3 s and wait for two.
      Its first run (`work/report/race-fog-2013.log`): the night start of class `AutoExposure`
      stayed at the menu (no second "Just before GameLoop" in 180 s); not explained. The
      faster statistics are not the cause by how the wait reads the log (`enter-race.sh`
      counts the marker over the whole log); the same class went through in the next two runs (`race-fog2`, `race-fog3`).
    - Test: race class `Fog` (paused at the mark: the far city's fine detail at least 1.1
      times and its colour farther from the sky's with the option on, the car's back and the
      grass beside it unchanged, off again as before; in fog weather nothing changes).
    - Cost (AMD, the Golden Gate mark at 1280x960 capped at 60, `scripts/bench.sh` with the kit's
      ini and Fog 0 and 1: `fog0-1280`, `fog1-1280`): the graphics card's load 25 % and 26 %
      (mean of 30 s), the renderer's processor time 4.17 to 4.34 ms and 4.22 to 4.44 ms per
      frame: within the noise.
    - Race runs (`work/report/race-fog2-*.log`, `race-fog3-*.log`): AutoExposure, Bloom,
      Colours; then AutoExposure, Fog, KeptCasters, Materials, Sky, WallShade, Validation
      (all its classes), Colours with the exposure change: 45 tests pass. By day the logged
      exposure factor stays 1.000, at night 1.516 (the limit, 2 to the 0.6).
    - Not yet: the Nvidia machine, London.

96. **Volumetric light, in fog and rain** (2026-11-27; the owner's plan: "volumetric light
    and/or a subtle lens flare"; enhanced option `[vkr] Volumetric`, `VolumetricStrength`,
    off as shipped).
    - First built for the sun in clear air (rule 4, stills first): each pixel's line of
      sight marched through the sun's shadow map (24 samples, interleaved gradient noise) in
      the compose pass, Henyey-Greenstein's forward scattering. Runs `vol-eve-100`,
      `vol-eve-300` (the Golden Gate mark at evening facing the sun): adding lit air turned
      the sky round the sun white (`work/report/vol-evening.png`; the game's sky already holds
      the light of the air before it). With the sky only losing the shaded air's light (runs
      `vol2-*`) the effect was faint; a screen-space prototype for comparison (rays from the
      sun on the picture, after Mitchell, GPU Gems 3; run `vol3-eve-screen`) as faint
      (`work/report/volumetric-choice.png`). The owner: "I don't see too much difference …
      Maybe only use it for fog and rain but way stronger. But also make sure to focus on
      the lights from streetlamps and traffic lights especially." Both dropped.
    - As built (`src/vkr/volume.h`, host test `test_volume.c`, `post.frag` COMPOSE mirrors it,
      static test): only in the game's fog and rain (weather 2, 3). Each light at a place (the
      list the surfaces are lit by: lamps, signals, headlights, tail lights; `post.frag` now
      binds it and the depth, with a variant for a multisampled depth) scatters into the fog
      along the line of sight up to the surface or the fog's end: density (3 / the fog's end)
      / 4 x VOL_LIGHT_GAIN x colour x the closed-form integral of its fall-off (an arctangent:
      no sampling, no noise), beams cut exactly by their cone (and by the inner edge, the two
      averaged), the sum levelling off towards VOL_LEVEL. By day in fog the shaded fog loses
      the sun's share of its colour (the march above). The chain runs for it only in fog and rain.
    - What the stills taught (night fog on the boulevard, 22 2 146, `vf*-blvd-*`; night rain
      in Chinatown, `vr*-china-*`; `work/report/vol5-*` to `vol9-*`):
      - The lights are made for the game's dark textures (a lamp 13 to 17 at its foot, the
        surfaces' sum levelling off at 12): taken as they are, the picture went white (`vf-*`).
        VOL_LIGHT_GAIN 0.2 and the levelling off.
      - With the surfaces' fall-off size the whole fog glowed evenly (`vf2-*`, dull); in the
        air VOL_AIR_SIZE 0.3 of it, at least VOL_AIR_MIN 2.5 m (a signal's glow shows).
      - The even veil left was our own beams: the camera behind the car looks along them
        (run `vf3-blvd-nohead`, `[vkr] Headlights=0`: lamps' tents of light, dark between).
        Forward scattering (taken along a beam's axis) made a car beside us facing the camera
        a glare over everything with rings at its cone (`vf5-*`). Beams now count at
        VOL_BEAM_SHARE 0.3, every way alike (`vf6-*`, `vr6-*`).
      - Fog by day (`vd2-mark-100`): the sun nearly overhead, no shafts to see, nothing white.
    - The owner chose strength 100 (the default) from `work/report/vol9-vf6-blvd.png` and
      `vol9-vr6-china.png`.
    - Test: race class `Volumetric` (paused at the mark at night: in fog the picture beside
      the panel 1.48 times as light, run `test-volumetric-fog`; at a clear night nothing
      changes; off again as before). At night in fog the game's light is white and straight
      down, so the sun's part runs; on the black night fog it changes nothing.
    - Cost (AMD, the Golden Gate mark at night in fog, 1280x960 capped at 60, `scripts/bench.sh`
      with the kit's ini and Volumetric 0 and 1: `volfog0-1280`, `volfog1-1280`): the graphics
      card's load 31 % and 34 % (mean of 30 s), the renderer's processor time 4.41 to 4.49 ms
      and 4.33 to 4.53 ms per frame: about 3 points of the card, the compose pass included.
    - Race runs: `Volumetric` (`work/report/race-vol2-*.log`); `Validation`,
      `ValidationEnhanced`, `ValidationEnhancedEach` (night and rain: the pass ran under the
      layer, 7 log lines in `test-validation-enh`), `Colours`: 17 tests pass
      (`race-vol3-*.log`).
    - Not yet: the owner's eye on it live, the Nvidia machine, London; the cone's cut is
      checked against points one by one on the host only (the shader's copy by text).
97. **A subtle lens flare** (2026-11-27; the owner's plan: "volumetric light and/or a subtle
    lens flare"; enhanced option `[vkr] Flare`, `FlareStrength`, off as shipped).
    - What it is: with the sun in view by day and nothing in front of it, five faint ghosts
      of the lens (crisp discs with a slightly brighter rim, tinted) along the line from the
      sun through the picture's centre. Nothing in the picture is blurred (the owner dropped
      the lens effects of research 87 for blurring it). `src/vkr/flare.h` (host test
      `test_flare.c`): the processor puts the sun on the picture (the way its light travels,
      reversed, through the view's camera) and sets the strength from the daylight
      (`sky_daylight`) and the weather (`sky_weather`: clear all, cloudy a third, fog and rain
      none); `frame_ubo.enh[12]` (the array grew to 13). The final pass (`post.frag` FINAL,
      which now reads the depth, with an `_ms` variant under MSAA) looks at 16 depth samples
      round the sun (how much of it is sky) and draws the ghosts, antialiased one pixel wide.
    - Stills first (rule 4; runs `fl-eve-0`, `fl-eve-100`, the Golden Gate mark at evening
      facing the sun): ghosts alone, and ghosts with a thin rainbow ring round the sun. The
      owner chose "Ghosts plus a visible ring"; the ring as first built (0.012 of the light)
      did not show, at 0.08 it did (`fl2-eve-100`, `work/report/flare-ring.png`). The owner,
      seeing it: "Forget the ring around the sun! WAY TOO MUCH". The ring, its setting
      (`FlareRing`) and its menu line were taken out again; the ghosts stay.
    - Test: race class `Flare` (the evening mark facing the sun, unpaused: the brightest tenth
      of a box on the car's roof, inside a ghost, 25 grey levels lighter with the flare, 0 by
      itself; the sky beside the sun, where the ring ran, unchanged; at night nothing; the log
      line). A first box beside the sun at the ring's height caught a pedestrian walking past
      (`race-flare4-*.log`); it now lies in the sky above.
    - Cost (AMD, the evening mark facing the sun, 1280x960 capped at 60, the kit's ini, two
      pairs of 30 s back to back in run `flcost-race`): the graphics card's load 19.9 and
      17.2 % without, 16.9 and 16.4 % with: below what the scene's own changes move it; the
      renderer's processor time unchanged (0.8 to 1.0 ms).
    - Race runs: `Flare`, `ValidationEnhanced`, `ValidationEnhancedEach`, `Colours` with the
      ghosts and the ring (`race-flare3-*.log`, 37 tests pass), then without the ring
      (`race-flare4-*.log`, `race-flfr-*.log`).
    - Not yet: the owner's eye on the ghosts alone live; the Nvidia machine.
98. **F7 freezes the game without its menu** (2026-11-27; the owner: "add a hotkey so I can
    freeze the game like when pulling up the esc menu. Just without the menu. I want a way
    to make exact comparison pictures between effects on and off"; module `freeze`, on).
    - The flag (reproduced by our decompile): 0x4016D0 loads `ecx` with 0x661738 at
      0x401720 and calls 0x4A0C60, which returns the byte at +0x48 of that object, then
      0x4A0C80 with 0, which sets it; the game's pause stops the simulation there while it
      goes on drawing. mm2hook's `asRoot::IsPaused`/`SetPause` for the same addresses was
      the cross-check. `GAME_ROOT_PAUSED` in `game.h`; the module checks the `mov ecx`
      at 0x401720 before it does anything.
    - F7 (or the file `mm2fix.freeze`, `scripts/ctl.sh <run> freeze`) sets the flag and opens
      no menu; F7 again clears it. A pause the game's menu set is left alone.
    - Frozen, two pictures were still not the same (run `test-freeze`, 1659 to 5442 pixels
      apart by 2 %, grain over the grass and road markings). Experiments (rule 7):
      - Two captures back to back of the game's own renderer differ in 108 pixels, ours
        with every effect off (F8) 262, ours with the modern look 2865 (run `frz-exp`): the
        compositor's AVIF capture is not the cause.
      - Each part of the modern look off in turn (run `frz-exp2`): only ground detail off
        brought it down to the capture's noise (147).
      - The camera at full precision every half second while frozen (run `frz-exp3`, a
        temporary log line): it still eases towards its resting place, 0.15 mm and 2e-5 of
        its direction per half second, slowing down. The game's follow camera runs while
        paused (the same under its pause menu). Sub-pixel, but the grass blades (a few
        pixels each) turn it into shimmer.
      - Fix: while frozen, our renderer keeps the view it had when the freeze began, as long
        as the game's differs from it by no more than 0.2 % per element
        (`vkr_state.inc`, `hold_view`); the game's own matrix is untouched. Our clock for
        water, wind and rain rings (`f_frame.time`) now stands whenever the game is paused.
        Two frozen pictures 2 s apart: 188 pixels (capture noise); the modern look switched
        off on the frozen frame: 32,444.
    - Test: race class `Freeze` (the mark: frozen pictures the same, frames keep coming, the
      camera stands, the modern look switched off shows on the frozen frame, it runs again).
    - The game's own renderer (F10) still shows the easing while frozen.
99. **White textures after several races in one session: texture slots never given back**
    (2026-11-27; reported by the owner in a live session, night and rain in Chinatown;
    reproduced).
    - The owner's picture (`work/report/live-white-chinatown.png`): the street, the banners over it and
      a sign drawn white. The log (`work/report/live-white-2327.log`): "all 4096 texture
      slots taken: a new texture is drawn white", about 19 textures a second refused and
      retried, texture memory 214 MB in use, 4096 of 4096 slots.
    - Cause (reproduced): at the game's last Release of a texture (`my_SurfRelease`) we
      dropped our copy of its pixels but kept its slot on the card and its surface-detail map;
      the table entry stayed too. The session had loaded the city six times (new race, Quit to
      Race Menu); each load releases about 1,000 textures and makes as many new ones (the log's
      "Release 1052" and so on), and texture memory grew from 32 MB by 16 MB steps with each
      load until the slots ran out (a texture and its map take one slot each: 3,320 textures
      and 1,125 maps were in use).
    - Fix: at the last Release the texture's slot, its map and our pixels are given back
      (`vkr_texture_free`, which waits until no frame on its way uses them) and its place in
      the table is marked gone (`CACHE_GONE`): searches go on past it, a new object takes it.
      The vertex-buffer table the same (it filled with places too, without a limit to show
      it). The log line "texture memory" now gives the slots in use and how many textures
      the game's Release gave back.
    - Test: race class `TextureSlots` (the city loaded three times in one game: slots in use
      after each load 526, 526, 511, 1,886 given back; with the freeing switched off for a
      check 526, 1,054, 1,570, and the class fails: `race-texslots-nofix-*.log`).
    - Research 74's white streets on the Nvidia machine (Blitz "Amazing Grace", gone with a
      later kit) may have had the same cause after several races (hypothesis; that session's
      log is not here).
100. **The Golden Gate bridge's cable lights shine all round** (2026-11-28; reported by the owner
    in a live session: "The lights on the cables of the golden gate bridge do not point down.
    These are point lights"; reproduced: `work/report/live-ggb-cables.png`, at night in the
    rain each light on the main cables threw a downward cone into the fog).
    - Our lamps are made from the game's glows (research 50): each shines down and to the
      sides (cone -0.05) unless a post drawn under the same object stands straight below it (a
      lantern). The cable lights' glows are `s_yel_glow` like the street lamps', the same size
      (2.1), and 94 of 314 lamps met at night (the boulevard's and the bridge approach's among
      them) have nothing else drawn under their object (run `cables3`): neither tells them apart.
    - The glow report (`[vkr] ReportGlows`) now gives each glow's object's class and fields, and
      the post's place. The cable lights' objects are of the street lamps' class (0x5B150C); the
      word at +8 differs (`0327 02d3`): the instance's layout (+6 room, +8 flags, +0xA model
      number) as mm2hook's `lvlInstance` has it, as a cross-check (run `cables4`, traffic 0).
    - The model's name (reproduced by our decompile): 0x4632C0 adds a model, keeps its name at
      0x651760 + 4 x the count at 0x655764 and returns count + 1, the number an instance keeps
      at +0xA (`GAME_MODEL_NAMES`, `scene_model_name`, read through `mem_read`). At night over
      the bridge, Chinatown and the boulevard (run `cables5`): the cable lights are all 38
      `sp_light_white_f` (x -1766 and -1795, 46 to 169 m up); street lamps `sp_lightstreet_f`,
      `sp_lightstreet_rt_f` (the deck's), `sp_lightbanrg_f`, `sp_lightpark_f`; Chinatown's
      lanterns `sp_chinalight_f`; signals `sp_traflitdual_f`, `sp_traflitsingle_f`.
    - Fix: a lamp of a point-light model (`src/modules/lampmodels.h`: `sp_light_white`,
      `sp_chinalight`, host test `test_lampmodels.c`) shines all round from the glow's middle,
      as the lanterns did (range 30 m, size 7). The glow keeps its yellow colour, as the game
      draws it. Log line "N of the lamps known shine all round by their model".
    - Test: race class `CableLights` (night, rain, no traffic, on the deck: 38 lamps round by
      their model, 0 without the rule). Stills: `work/report/cables-before-after.png`,
      `cables-after-crop.png` (every enhanced option on: the cable lights a small halo in the
      rain, the street lamps' light still downwards).
    - `scripts/spot.sh` takes `MM2_TRAFFIC` (percent of the traffic, the owner's idea: the
      first report's warp landed among cars), and so does the race classes' `drive()`.
101. **A street lamp run over goes dark** (2026-11-28; reported by the owner in a live session: "If
    I run over a street light the cone and lamp still is there although the mesh lies broken
    on the road. those lamps need to vanish"; reproduced in run `knock4`).
    - Our lamps are kept once their glow has been seen (research 50), by place, so that they
      light the street also when their glow is out of view; nothing told a kept lamp that it
      had been knocked over.
    - What the game does (runs `knock`, `knock2` to `knock4`: at night without traffic, a
      temporary log line for the kept lamps within 20 m; the car warped onto a lamp's post at
      -67.0 -5.5 on the Embarcadero and driven off): the lamp's glow is no longer drawn from
      that frame on, and its instance's flags go from 0x02d3 to 0x82d2 (bit 0 cleared, bit 15
      set) while it moves to another list. Our decompile: 0x469620 (the collision of two
      instances, "CollideInstances") sets bit 15 on what the player's object touched; 0x442010
      (mm2hook: `dgBangerInstance::Impact`, cross-check) takes the instance out of its room,
      clears bit 0 and hands the drawing to a moving copy (0x442780). So bit 0 says the prop
      stands where it was placed (`GAME_INSTANCE_STANDING`).
    - Fix: a kept lamp whose instance has bit 0 clear gives no light
      (`scene_prop_standing`, through `mem_read`, only for the lamps near enough to be
      chosen); the light fade (research 91) takes it out over 0.4 s. Should the game set the
      prop up again, the bit and the light come back. The log line "lamps knocked over and
      dark, at most N in a frame".
    - Test: race class `KnockedLamp` (the same hit: from the hit on, 1 lamp dark). Pictures in
      `work/report/knocked/` and `knocked-three.png`, looking back at the fallen lamp: the ground
      round it 55.5 grey levels with the fix, 67.6 with the check switched off (the pavement),
      38.5 and 49.5 across the road.
    - Follow-up (the owner, the same day: "it feels like there are not as many volumetric lights
      drawn at the same time as before"): the lights lit at once were as many as in the
      sessions before (64 to 70 a frame, `work/report/live-fewer-lights.log`); up to 5 lamps
      near the camera were dark as knocked over, which the owner had just tried. Each such
      lamp is now named once in the log ("lamp at ... knocked over: dark", its model and
      flags). Two minutes standing at night with full traffic and without (runs `kn-traffic`,
      `kn-notraffic`): none, so the check does not take standing lamps (reproduced). The
      difference the owner saw is the weather: that session was in the game's fog, which at
      night ends at 50 m (the volumetric light's line: fog's end 50 m), the ones before in rain
      (120 m); in fog the far lamps vanish in it and fewer glows show
      (`work/report/vol-rain-vs-fog.png`, runs `wx-rain`, `wx-fog`). The volumetric light
      itself left out every lamp beyond the fog's end: changed in research 102.
102. **The lamps' glows reach past the fog's end** (2026-11-28; the owner, on the Golden Gate
    bridge at night in fog: "It still feels like only the closest ones are lit ... I don't
    care for the fog distance. This is supposed to look nice"; enhanced option
    `[vkr] VolumetricReach`, percent of the fog's end, 100 to 1000, 400 in the kit).
    - Cause (reproduced, `work/report/live-ggb-lamps.png` and runs `rch-100`): the
      volumetric light (research 96) followed the line of sight only up to the game's fog
      end, and at night in fog that is 50 m. A lamp further off kept its glow sprite but no
      glow in the fog round it, so on the bridge only the nearest few had their cones.
    - Not the number of lights: on the deck with full traffic (run `deck-traffic`, the new
      statistics line "places for lamps ..., the list cut at ... m") 45 places were left
      for lamps after the car lights, and the list was cut at 283 to 309 m. A ranking that
      put lamps ahead of the camera first was written and dropped again: it was not the
      limit.
    - Change: the lights' line goes on to reach x the fog's end (the sun's part of research
      96 still stops at the fog's end). Up to the fog's end a lamp's glow is whole, as
      before; beyond it fades, to 5 % at the reach, and stops a third of the extra distance
      further (`src/vkr/volume.h`, `vol_far` and `vol_seen`; the shader's copy in
      `post.frag` is checked by the static level). `frame_ubo.enh[13]` carries it (the
      array grew to 14). At 100 % the lines and weights are exactly those of research 96.
    - Choice: stills at 100, 250, 400 and 700 % on the deck and on the boulevard
      (`work/report/reach-bridge.png`, `reach-blvd.png`, runs `rch-*`): at 100 % the lamps
      past 50 m are dots, from 250 % their cones show down the deck, 400 and 700 % differ
      little. The kit ships 400 % (200 m in night fog, 480 m in rain).
    - Test: race class `Volumetric` gains a run at 100 % (`test-volumetric-short`): right of
      the pause panel at the horizon the shipped reach adds more light than 100 % (0.251
      against 0.204 of full grey); the log line "the lamps' glows followed to 200 m" is four
      times the fog's end. Host test `test_volume.c`: 100 % cuts at the end, 400 % fades to
      e^-3 at four times it, nothing past the stop.
    - Cost (AMD, the Golden Gate mark at night in fog, 1280x960 capped at 60, `scripts/bench.sh`
      with the kit's ini, Volumetric 1 and the reach 100 and 400: `volreach100-1280`,
      `volreach400-1280`): the graphics card's load 37 % both (mean of 30 s), the renderer's
      processor time 4.21 to 4.36 and 4.21 to 4.37 ms per frame: no difference measured.
    - Race runs: `Volumetric`, `Validation`, `ValidationOriginalLook`, `ValidationEnhanced`,
      `ValidationEnhancedEach`: 18 tests pass (`work/report/race-reach-0230.log`).
    - Not yet: the owner's eye on it live, the Nvidia machine.
103. **Brake lights and lamps run over switch at once** (2026-11-28; the owner: "break lights
    should not fade and when destroying a street light or something like that it should also
    instant off and not fade").
    - Cause: the light fade of research 91 treated every light alike. The game draws the
      red `fxltglowred` glow while a car brakes, so its light came up over half a second; a
      lamp knocked over (research 101) left the frame's list and went out over 0.4 s.
    - Change (`src/vkr/lightfade.h`): a light marked `instant` is at full strength at once
      and gone at once; `lf_drop` takes the lights of one kind near a place out of the
      tracker at once. The renderer marks the brake glows' lights instant and drops the
      light of each lamp it finds knocked over. Host test `test_lightfade.c`: a brake light
      on and off within one frame, a light not marked still fades in, a dropped lamp gone
      in the next frame while a lamp 5 m off and a beam at the same place stay.
    - Statistics line "night lights switched at once, not faded: brake lights, at most n in
      a frame; lights of lamps knocked over taken out m".
    - Race runs (`KnockedLamp`, `LightFade`, both pass): with traffic at night up to 10
      brake lights in a frame switched at once (`test-lightfade`); the lamp run over in
      `test-knockedlamp` was taken out at once (1). In that run, without traffic, one or two
      brake lights were counted while the player's car stood (whether the game draws the
      glow for a car standing still was not looked into).
    - Not yet: the owner's eye on it live.
104. **The lifting bridges: fogged, and drawn while paused** (2026-11-28; the owner, London at
    night in rain: "The moving bridges in london are not shaded correctly ... very visible from
    afar where the road towards it is darker", "the bridge is lighter than the road around it",
    "not affected by fog or something", "It is the same for all the bridges", and "The bridge
    does not draw anymore when the game is paused").
    - Reproduced: the owner's view and the game's own renderer at it
      (`work/report/live-london-bridge2.png`, `live-london-bridge2-game.png`): in both the
      halves' railing about 1.3 times as light as the fixed railing beside it. With `[vkr]
      ShowKinds=1` the halves were magenta: no kind (run `ldnfog`). A frame dump with the code
      behind each draw (run `ldnfog2`) put them under 0x5780BC in 0x577FF0, called from the
      game's root list 0x4A1450 after the city's frame, not through the rooms the scene module
      follows; the trace gives those draws `fog=0`, unlit, with their own vertex colours. At
      night the fog's colour is near black, so the rest of the city darkens with distance and
      the halves did not (reproduced). 0x577FF0 sits in slot +4 of the class table 0x5B6004
      (found by searching the exe for its address); it picks each piece's version by distance
      and draws it through prop_draw. While the game is paused the root list does not call it:
      the halves vanish in both renderers (the owner's finding; run `ldn5-old`: the car stood on
      a raised half that was not drawn).
    - A first guess, wrong: class 0x5B5F8C (draw 0x578240, in our table as "bridge", moving)
      was taken for the halves and made a standing object; with it nothing changed. It was
      undone; what 0x5B5F8C draws is not known.
    - Change (module scene, `[scene] Bridges`, on in the kit): the slot is wrapped through
      `hook_vtable` after checking it holds 0x577FF0; inside it every draw counts as a
      standing object and is marked; module vkr gives marked draws the fog in the modern look
      only (the original look keeps the game's way). While the game is paused, module scene
      calls the wrapped draw at the end of the city's objects, for the objects of the level
      last seen, each checked through `mem_read` to still have the class table.
    - Result (run `ldnfix`, the owner's spot): the halves fade into the night fog like the
      fixed part and the bank; magenta no longer; frozen with F7 they stay (module scene drew
      them in 255 and 188 paused frames). `work/report/ldnfix-4.png`.
    - Test: race class `LiftingBridges` (London at night in rain, on the grass by the
      bridge): the log line counts draws given fog (up to 2172 per statistics line) and frames
      drawn while frozen; the bridge's part of the picture frozen as running (0.0318 against
      0.0305). That picture check is weak in the night fog (the halves are faint there); the
      log counts carry the test.
    - The owner's next look (London by day in fog, `work/report/live-ship.png`): a ship on the
      Thames dark and crisp in the fog, and Tower Bridge's halves gone again while frozen. The
      ships are the same pattern: class table 0x5B61F8, slot +4 the function 0x579820, each ship
      through prop_draw, from the root list, fog off (run `ldnday`, the ships' draws under
      0x5798F5; magenta with `ShowKinds`); the game draws them while paused. Wrapped as well
      (moving objects, marked for fog only).
    - The bridges while paused: in the owner's session the count of frames drawn by us stayed
      at 88 from the first freeze on through five more (`work/report/live-ship.log`). Not
      reproduced: a run with the minimap shown (the first hypothesis: the minimap drawing the
      city through another level object) drew them while paused (run `ldnday2`). The way they
      are kept was made simpler instead: each running frame's sky starts the list anew, the
      game's draw adds the objects it draws, and while paused exactly those are drawn (nothing
      is freed while paused); the comparison of level objects is gone. Run `ldnday3`: four
      freezes with the car moved away and back between, the count rose each time (279, 399,
      722, 1037); the ship fades into the fog and is cyan (moving) with `ShowKinds`
      (`work/report/ldnday3-crop.png`). `LiftingBridges` freezes twice with a drive away
      between and asserts both freezes drew the bridges (434, then 541 and 615) and that the
      ships are followed.
    - Not yet: the owner's eye on it live; the Nvidia machine (no shader changed).

105. **Versions, and the kit built by GitHub** (2026-11-29; the owner: make the repository
    public at 0.9, with the steps between from the history, and let GitHub build the
    release zip).
    - The steps: the changelog's Unreleased section was split by the commit that added each
      entry; each step ends at a commit where a whole test level ran or the owner had a
      kit, where there was one: v0.2 `5154456` (the modern mode beside the original look),
      v0.3 `b379e11` (the whole test level with all reads guarded), v0.4 `a36d0a2` (the
      masks ship), v0.5 `5b625a5` (the whole test level on the kit's build), v0.6 `b382df0`
      (the owner's report with kit `c5cd4b7`), v0.7 `a994ec4` (three 20-minute lane-check
      drives), v0.8 `a2ea24f` (the enhanced options' last before the fixes of 99 to 104);
      v0.1 is `f2c64ea`. A script compared the changelog's entries before and after the
      split: the same 104, unchanged (two were then divided, [96]/[102] and [91]/[103], so
      0.9 lists what came then).
    - The version is the file `VERSION`; `scripts/version.sh` gives it, with the commit for
      a build that is not the tagged version. Seen: the smoke level's log reads "mm2fix
      0.9-61f556e loaded"; at the tag `version.sh` gives `0.9`.
    - `.github/workflows/kit.yml` runs in the flake's `ci` shell (MinGW, glslang, 7z, uv:
      all found in cache.nixos.org for the locked nixpkgs, so nothing is compiled).
      Rehearsed here, not on GitHub: a shallow clone (`--depth 1`, no `work/`), the
      workflow's commands in `nix develop .#ci`: the static level passed with 12 tests
      skipped (those that read the game's files), the kit built as
      `mm2fix-0.9-<commit>.zip`, and with `MM2FIX_VERSION=0.9` as `mm2fix-0.9.zip`
      whose readme's first line names 0.9; the release notes' cut of the changelog
      checked. **Not yet run on GitHub**: the first push to `main` is its first test.
    - Reported (CircleCI's support article and a GitHub Community thread citing GitHub
      support): GitHub sends no push event for more than three tags in one push, so the
      release tag is pushed on its own.
    - Released (2026-11-29): `main` pushed and built (run 46312434686), then `v0.9` alone
      (run 46312613804: static level, kit, release "mm2fix 0.9" with `mm2fix-0.9.zip`), then
      `v0.1` to `v0.8` together (their commits have no workflow: no runs, no releases).
      The release's files are the same as the local kit's except `mm2fix.dll`.
    - Open: the DLL is not reproducible bit for bit. GitHub's, the local one and one from a
      fresh clone in the `ci` shell (the same compiler and glslang store paths as GitHub's)
      are the same size and differ from each other in 19,734 bytes each (most in `.text`);
      no build paths are embedded and `__DATE__` is the shell's fixed 1980 date. Cause not
      looked for yet. So the DLL the owner tested on both machines is not byte-identical to
      the released one, though built from the same commit.

106. **Race resolution, edge smoothing and texture filtering in the F9 menu** (2026-11-29;
    the owner: MSAA 2 as installed; resolution "game setting, 720p, 1080p, 1440p/2k, 4k,
    screen" in the menu, with AA and filtering; a notice in the menu when a change needs a
    restart; a hint that other sizes go in the ini).
    - What can change while the game runs: edge smoothing (the sample count of every pass,
      pipeline and target) and texture filtering (the samplers, and the device feature) are
      made in `vkr_start`; changing them live would mean rebuilding most of the renderer.
      So both apply at the next start and the menu saves them the moment they change
      (`menu_item.save_now`). The race's size is taken by module display at the game's
      switch to a race (`my_SetRes`), so it applies from the next race on.
    - A trap found before building (reproduced by reading the logs: all 377 race starts in
      `work/run` asked for 640x480): the game's own setting is 640x480 in our profiles, and
      module vkr took any picture 640 wide or less, or larger than the window, for a menu;
      our renderer, and with it the F9 menu, would have stayed off. Module display now says
      when a race is on (`display_in_race`, from the switch's menu flag); the width rule
      stays only for module display off.
    - Shape: our renderer stretched a picture of another size over the whole window. Now
      the copy goes where module display puts the game's own picture (`display_fit`,
      `[display] KeepAspect`; the seam's `vkr_frame.present`), the rest of the window's
      image cleared to black, and the menu's mouse is mapped round the bars
      (`display_window_to_picture`; before, the whole window was taken for the picture).
    - The menu: kinds `MENU_CHOICE` (named values) and `MENU_SIZE` (saved as `[display]
      Width`, `Height` in `mm2fix-graphics.ini`, `-1` the game's own setting, new;
      `display_race_size` in `placement.h`); choices step once per press, never run when
      held; a line's note on the bottom line; an orange notice (`menu_set_notice`) while
      a change waits ("restart the game ...", "new race resolution: quit to the race menu
      and start a race (save to keep it)"). Host tests `test_menu.c`, `test_placement.c`;
      the static level checks that every menu text has letters the font has and fits.
    - Runs (each class once, AMD, 1280x960 window): `GameSettingResolution` (the game's
      640x480, drawn by us), `AboveWindowResolution` (1920x1440 made smaller into the
      window), `ResolutionMenu` (the screen's size, then 1280x720 chosen in the menu, Quit
      to Race Menu, the second race at 1280x720: bars above and below mean 0.0000, the
      picture 0.315; a click on the edge smoothing line through the bars raised it and saved
      it; the notice in orange in both menu pictures), `ValidationBars` (the layer clean at
      1280x720 with the bars cleared), `SetResolution` and `MenuKeys` again: all passed.
    - Cost on the processor (statistics lines, free roam): reading the game's 2D layer
      0.07 ms per frame at 640x480, 0.56 ms at 1920x1440 (0.23 ms at 1280x960 in an earlier
      run). The graphics card's load per size was not measured here; MSAA 2 against 4 not
      measured either. The benchmark baselines `base-1280`, `base-2560` (finding 83) were
      taken at 4 samples.
    - The frame rate limit (the owner, the same day: 30, 60, 80, 100, 120, 144, screen,
      unlimited): module display's `[display] MaxFps`, until now read at the start only; now
      `display_set_max_fps` changes it at once (`display_frame_us` in `placement.h`, host
      test). The line is saved as `[display] MaxFps`. Our renderer presents in mailbox or
      immediate mode where offered, so "unlimited" is not held at the screen's rate by it.
      `FrameLimit` (race class, gamescope at 60 Hz): 59.9 fps at the screen's rate, lowered
      with the keys to 30: 30.0 and 30.0, raised back: 60.0; unlimited not tried (an uncapped
      run is said first). Its first version pressed Down again on reopening the menu and
      changed another line: the menu keeps its chosen line, the test now relies on that.
    - Not yet: the Nvidia machine (the copy into the window changed: rule 5), a real screen
      of another shape than the test window, the owner's eye on the menu.

107. **The water: the game's teal, depth and chop** (2026-11-29; the owner: "the original water
    in the San Francisco map looks a lot more teal than ours which is way more blue", then
    "the sky reflections are okay but the base color is too blue", then after the fix "some
    more depth ... it looks very.. made out of flat tiles that move").
    - Reproduced (runs `water-before`, `water-base`; the water view frozen with F7, the camera
      facing the bay; pictures in `work/report/water/`). In the patch of water left of the car
      (560x150 at 20,420, display values): the game's own renderer r 38 g 85 b 97 (green/blue
      0.88); ours r 55 g 76 b 100 (0.76); ours with our reflections off r 40 g 85 b 98, the
      game's colour. Ours with the reflection at 1 % (its own colour alone): r 17 g 38 b 45:
      the right hue at about 45 % of the brightness. Cause, from the shader: the water's own
      colour was half a fixed blue-green and was multiplied by a wave shading of about 0.45
      and by the share the mirror does not take; so the sky's reflection (in linear light as
      bright as the game's whole water in blue) decided the colour.
    - Three base colours with the sky's reflection unchanged (runs `water-A`, `-B`, `-C`):
      A the game's colour at about its own brightness (g 93, green/blue 0.79), B leaning
      green (0.86), C greener (0.91). The owner chose A (`variants.png`).
    - Then depth and chop, three strengths (runs `water-D1`, `-D2`, `-D3`,
      `depth-variants.png`): the waves now give a height as well as a slope; looking down
      the water is darker and less red, troughs darker, light passes through the crests
      turned to the viewer (lighter, greener, more in sunshine); twelve finer trains (4.8 m
      to 20 cm) in directions a golden angle apart, each at the deep-water speed sqrt(g k),
      over a place bent by noise, faded out with distance sooner than the swell. The owner
      chose D2 (`WATER_CHOP`, `WATER_GLOW`, `WATER_DEPTH` at 1.0 in `modern.frag`).
    - Cost (AMD, the water view facing the bay, 1280x960 at 60 fps, `scripts/gpu-cost.sh`,
      runs `water-A`, `water-D2`): the reflections row (it includes the water) 31 % (31 to
      32) with A, 32 % (32 to 33) with D2; every part on 33 % both. About a point.
    - `gpu-cost.sh`'s default place, "the water view", turned the car 40 degrees, which faces
      the quay, not the bay; its earlier tables measured the quay. Now 220 (facing the bay).
      The same turn in `Mirror` and `MenuKeys` is meant (the road, the quay).
    - Tests: `race -k WaterColour` (the green near the car at least 97 % of the game's
      colour, green/blue above 0.74; passed with A: 94 against 86, with D2: 96 against 86, and
      the validation layer clean with D2; the colour before fails
      it: 76 against 85); the static level reads the shader for the game's colour, the chop
      at deep-water speed and the three strengths. The chop itself has no picture test: a
      still of moving water measured its fine detail unreliably (the old water scored
      higher than A, by the contrast of its dark base against the sky's streaks).
    - The screenshots' hard colour steps come from gamescope's lossy picture format, not
      from the game: our window picture is 8 bits per channel (format 44), and the measured
      patch holds 2690 colours.
    - Not yet: the Nvidia machine (a shader change, rule 5); London's Thames and the
      fountains (the same code, not looked at); night and rain on the water.

108. **Sliding triangles on tunnel ceilings** (2026-11-29; the owner: "a reflection on the
    tunnel ceilings ... most prominent in the golden gate bridge turnaround tunnel ... it
    changes while driving through it"; also the city, possibly London's subway, not tried).
    - Reproduced in the owner's session, parked in the turnaround tunnel (camera -1766.6 33.3
      -2394.8, heading 168; every option on as the owner plays): the ceiling (700x200 at
      290,80) grey 21.3 with everything on. Switched off one at a time in the same frame:
      physical materials 15.9, reflections 15.9 (the materials mirror the probe only while
      reflections are on), surface detail 21.8, ambient occlusion 21.5, sun shadows 31.1
      (lighter: unrelated). So the materials' mirror of the surroundings
      (`material.glsl`, `mat_shade`): on a ceiling the surface faces down, the mirrored
      direction leans to the normal for rough concrete, and the probe, taken at the camera,
      is read along its lower faces; their seams are the diagonal triangles, and they move
      with the camera. Hypothesis, not checked by a dump: the probe's lower views show the
      road near the camera, not the tunnel's floor where the ceiling would look.
    - Fix: a surface turned down mirrors none of the surroundings and loses none of its
      diffuse light to them; between a wall (the up part of its direction above -0.15) and
      a ceiling (below -0.6), smoothly (`mat_env_share` in `material.h`, host test in
      `test_material.c`, the static level checks the shader's copy).
    - Test `race -k TunnelCeiling` (the owner's place by warp `-1765.3 31.3 -2400.6 348`,
      no traffic, frozen; materials switched on in the same frame): without the fix the
      ceiling 14.1 grey off, 19.3 on (failed: 5.1 lighter); with it 14.1 and 14.5 (passed).
      `Materials`, `Colours` and `Validation` pass with it. Pictures
      `work/report/tunnel-before-*.png`, `tunnel-after-on.png`.
    - Not yet: London's subway (the same code; not looked at); the Nvidia machine (a
      shader change, rule 5).

109. **Mud drawn as yellow sand** (2026-11-29; the owner, at the pond by the Golden Gate: "the
    part between water and grass looks very bright and wrong ... it does look more like sand").
    - Reproduced in the owner's session (camera -1509.3 11.1 -673.7, every option on), the
      shore (300x120 at 930,500): the game's renderer 75 59 21; ours 104 86 47; ground detail
      off 84 64 24; materials off 102 82 20; reflections off 104 84 27. Two parts: the ground
      detail made it lighter and yellow, the materials (their mirror of the surroundings) bluer.
    - Cause, from the shader and the log ("ground map for s_grass2mud"): `s_grass2mud` starts
      with `s_grass`, so it is ground (`VKR_MAT_GROUND`); the ground block tells road paint by
      `own.r - own.b` (yellow lines), and brown mud passes: the paint ramp pushed it to fresh
      yellow, chipped it (the dark blotches) and marked it `ground_paint`, which the materials
      give a glossy class. The other unpaved ground of the archive is named alike:
      `s_grassndirt`, `r2_dirt_walk`, `r2_dirtwalk_f`, `r1_gravel...`.
    - Fix: `VKR_MAT_EARTH` (`vkr_texnames.h`: ground whose name has mud, dirt or gravel;
      host test in `test_material.c`), flag 65536 for the shader: ground (grass blades and
      grain stay), no paint, and the materials take it as rough as grass.
    - Test `race -k PondMud` (the owner's place by warp `-1509.3 9.2 -673.7 29.5`, frozen; the
      mud's pixels found in the picture with ground detail off): before, ground detail on
      119 84 19 against 80 49 17 (failed: lighter); after, 80 49 17 and with the materials
      81 50 19 (passed). Pictures `work/report/mud-*.png`.
    - Not a regression of the day's water or ceiling changes: the paint test is from research
      59; the owner had not stood there with ground detail on before.

110. **The Golden Gate's deck cut off in mid-air** (2026-11-29; the owner, at the same pond:
    "it is very visible where in the distance the golden gate bridge is not loaded anymore.
    Before that it was kind of covered by the fog").
    - Reproduced: in the owner's session the deck's last metres, red over blue: the game's
      renderer 3 and 0 (x 810, 825), our original look about as faded, ours 45 and 20.
      Switched off one at a time: only the enhanced option Fog (research 95) gave the game's
      fade back (5 and -8); sky, materials, reflections, exposure, smoothing, motion blur,
      shadows, AO, volumetric light, bloom, flare, lights, city batching changed nothing.
      (Read wrongly by eye at first as "fog makes no difference"; the numbers said otherwise.)
    - Cause: the game's fog by day in San Francisco runs from 600 to 1000 m ("views of the
      last frame" in `mm2fix.log`); the deck ends about three quarters in (game visibility
      0.25, about 900 m). The reshaped fog (f cubed) left 0.58 there. It brought its own fog
      back only from 80 % of the range (`FOG_END_FROM`), after the cut. Three variants that
      ended the fog sooner (full at 93 %, 90 %: runs `fog-F1`, `fog-F2`) changed nothing at the
      deck: there the reshaped value still won. One experiment, `[lod] Scale=400` (nothing
      beyond 1200 m instead of 900, run `fog-L4`): the deck ends where it did, only cables
      farther out show faintly; so the cut is the game's drawing of the city, not module lod.
      At a second spot 40 m off the game's own renderer shows the cut too, fainter.
    - Fix (the owner's choice of G1 and G2, `work/report/fog-variants.png`): from half the
      range (`FOG_GAME_FROM` 0.5) the reshaped fog turns back into the game's, which it is from
      three quarters on (`FOG_GAME_TO` 0.75); `fog.h`, host test `test_fog.c`, the static level
      checks the shader's copy. At the deck's tip: game 0, before 45, G1 18, G2 39.
    - Tests: `race -k PondMud` (the bridge's end with and without the option, x 810 to 830):
      without the fix 78 against 16 (failed), with it 34 against 14 (passed). `race -k Fog`:
      the far city through the pause panel at the mark is much of it beyond three quarters
      now; its fine detail still 1.11 times the game's (0.0080 against 0.0072), its colour no
      longer farther from the sky's (0.0669 against 0.0650; 1.11 times in research 95), so
      that check now asks only for no more haze than the game's. `Sky`, `Colours`,
      `Validation` pass.

111. **Flickering sheets across the picture in police chases** (2026-11-29; the owner, playing
    the 0.9 kit: "HEAVY graphical glitches ... Evening foggy with police on", "heavy flickering",
    "it's with the old renderer and the new one", "not when the game is paused").
    - Reproduced in the owner's session: of six screenshots a second apart one was a flat
      grey-brown sheet over most of the picture; at another place a green one cutting across
      it; with F10 (the game's own renderer) the same. Frame dumps (`work/report/sheet/`): in
      each, three to twelve draws of a police car's wheels (texture `vpcop_whl`) carried
      world matrices of NaN or about 10^36 to 10^38; the car's body was placed normally.
    - A first lead was wrong: the wheel's angle (+0x1E4) grows by spin x frame time and the
      matrix is built with x87 fsin/fcos, which return their argument beyond 2^63; a diagnostic
      (module wheelwatch, since removed) wrapped the wheel's update (0x4D34E0) and the
      drivetrain's (0x4D9E90), and in a chase with 12,700 broken matrices no spin went above
      139 rad/s (run of the owner's, `work/report/sheet2/chase1-mm2fix.log`).
    - The call stack of the first broken matrices (module worldguard logs it): 0x4CE4C9,
      0x4CE504, 0x4CE53F, 0x4CE57B, the four wheel draws of the car's draw (0x4CE040), from the
      city's object drawing (0x446000). The car's draw reads the wheels' matrices from the car's
      physics object (car +0x1C), its wheels at +0x4B8, +0x724, +0x990, +0xBFC, each matrix at
      +0x24. Logged at the first broken draw (`chase3-mm2fix.log`): the physics object a real
      one (class table 0x5B2C74, "vehCarSim"), its four wheels real (0x5B2DCC, "vehWheel"),
      the body placed at -415.5 58.9 -525.5, the four wheels' matrices random memory, the same
      values every time; the same car at the same place in all three of the owner's chases and
      in the first frame dump. A police car parked beside a hill street whose wheels the game
      has not written (hypothesis: it writes them once the car comes to life).
    - Ours or the game's: the car's draw takes a version 0 to 3; version 0 is the body only.
      The game draws beyond 200 m only version 0 and nothing beyond 300 m; module lod (300 %)
      makes that 600 and 900 m. Test (runs `lod-100`, `lod-300`, police on, the
      car warped to the owner's place 293 m from it, facing it): with the game's distances 0
      broken-wheel draws (and 0 at 120 and 60 m, where the police were awake and driving); with
      300 % 1,052 in 12 s. Reproduced: caused by our module lod, which drew a car the game would
      have drawn without wheels. Whether the game shows such wheels within 200 m of a car not
      yet woken was not seen (at 60 m the police had woken).
    - Fix: module lod wraps the car's draw; a car whose four wheel matrices are not all fit to
      draw with (`wheels_placed` in `worldguard.h`, host test `test_worldguard.c`) is drawn in
      version 0, as the game would draw it there. The log line "lod: a car whose wheels the
      game has not placed is drawn in its lowest version". Safety net: module worldguard (on)
      leaves out any draw of untransformed vertices while the world matrix is broken (NaN or
      beyond 10^5; the largest element of a sane one in five frames was 1325), with its own
      switch and a test switch; its hooks are installed last and so run first.
    - Tests: `race -k ParkedPolice` (the owner's place, police on: 0 broken matrices reach the
      device, no sheet in six pictures, the lod line present; passed), `race -k WorldGuard`
      (`TestBreak=50`: without the guard 1 of 6 pictures with a sheet in ours and in the
      game's, with it 0 of 6 and 71,964 draws left out; passed).
    - The warp test aid sometimes replaces only three copies of the car's place and the game
      puts the car back (runs `holes-all`, `lod-100`): the class retries until the camera is there.

### Reported, not yet reproduced

| Problem | Source | Stated fix |
|---|---|---|
| **The game starts under Wine but crashes after a while of driving.** The complaint that started the project. Never reproduced here; the owner has not had it since the first kit and takes it as solved (2026-11-23; their guess: the enlarged heap, finding 16) | Project owner, own experience | None known |
| SafeDisc DRM on the CD exe does not load on modern Windows | MyAbandonware notes | Use the RIP or a cracked exe |
| Heap overrun and random crashes; fixed 32 MB game heap | mm2hook README and `memSafeHeapHandler` (default raised to 128 MB) | mm2hook |
| Crash from the "available memory" check | mm2hook `CheckGlobalMemory` patch | mm2hook |
| Slow start from CPU speed measurement and the video autodetect | mm2hook `ComputeCpuSpeed`, `AutoDetectCallback` | mm2hook |
| Timers freeze when two frames land on the same tick (a high frame rate effect) | mm2hook `mmTimerHandler` | mm2hook |
| Frame-rate dependent behaviour (gold rotation, others) | mm2hook `mmMultiCRHandler` | mm2hook, case by case |
| Uninitialised memory used after `operator new` | mm2hook `memMemoryAllocatorHandler` | mm2hook zero-fills |
| Crashes on missing images, missing dashboards, vehicle select, sirens, results screen | mm2hook bugfix handlers | mm2hook |
| Kicked from multiplayer on losing focus | mm2hook patch in `main.cpp` | mm2hook |
| `memMemoryAllocator::FindHeap failed` at race load under Wine | WineHQ bug 21249 (closed, fixed in Wine 5.0) | Historic: `winetricks directmusic directplay` |
| Page fault at `0x0040e41a` on start under Wine 9.0 | WineHQ bug 57006 (unconfirmed, no cause given) | None |
| Fullscreen glitches that vanish in a virtual desktop | WineHQ bug list (search result) | Virtual desktop |
| Lag and low frame rate on Windows 10 without a wrapper | MyAbandonware comments | dgVoodoo2 or DDrawCompat |
| No sound in races unless "default device" is chosen | MyAbandonware comment | Pick the default device |
| Game cannot start at ultrawide desktop resolutions | MyAbandonware comment | Lower the desktop resolution |
| New dgVoodoo2 builds fail under Wine; 2.79.3 and 2.80.2 named as last working | WineHQ bug 58731 (search result) | Pin an old build, or avoid dgVoodoo2 on Linux |
| Widescreen needs a `gfxconf.dat` hex edit or the MM2 Extreme widescreen tool; dashboards need a fix | WSGF, Lutris installer (`MM2WidescreenDashFix.zip`) | Those tools |
| DirectPlay missing on modern Windows (multiplayer) | Preinstalled download ships `dplay-setup.exe` and IPXWrapper | Install DirectPlay |

The Lutris "CD + fixes" installer is the closest existing recipe for Linux: XP patch,
`speedboot.zip`, the widescreen dash fix, the NuHook release of mm2hook, dgVoodoo2, and
overrides `ddraw=native`, `dinput=n,b`, plus `winetricks directmusic`.

### The crash while driving: how to chase it

The crash shows up only after minutes of play, so start-up checks cannot find it. Candidate
causes, all hypotheses until a run shows one: the fixed 32 MB heap filling up as the city
streams in (mm2hook's "heap overrun"), the uninitialised-memory and timer bugs listed above,
audio (the old Wine bug crashed in the DirectMusic path at race load and after a few races),
and frame-rate dependent logic running far faster than it was written for.

What is needed to pin it down:

1. **A way to get into a race without hands.** Scripted menu input, or a start-up path that
   skips the menu. Then input that keeps the car moving through the city (cruise mode with
   traffic, police and pedestrians on gives the most streaming and the most objects).
2. **Long soak runs on the real GPU**, since Xvfb's software renderer runs at a different
   frame rate and would hide timing bugs. One run per scenario: city, mode, traffic density,
   sound on and off, frame rate capped and uncapped, each suspected fix on and off.
3. **A crash record for every run.** The engine has its own exception filter that prints a
   stack (`datStack::ExceptionFilter`); together with Wine's `+seh` log and the game's
   `Heap MemUsed` lines this gives the faulting address and the heap level at the time.
   Addresses are resolved against our own map of the 3393 exe.
4. **Bisecting by switches**: each suspected cause gets a toggle (heap size, zero-filled
   allocations, frame cap, audio off) so a crash that disappears names its cause.

### Open questions

- (Answered for Wine, see the findings: the traffic removal fault 43, the lane chain 56,
  our own reads of game memory 49. Windows 10/11: not tested.)
- What limits the frame rate (vsync only, or a frame limiter), and what breaks above
  60 fps beyond the timer bug above. mm2hook offers `-novsync`; nothing says it makes the
  physics frame-rate independent.
- How far `-width`/`-height` go (4K), and whether HUD, menus and field of view scale.
  mm2hook replaces `gfxPipeline::SetRes` and the window creation, and adds `-borderless`.
- Renderer path on Linux, to be measured rather than assumed: Wine's built-in ddraw,
  dgVoodoo2 (version trouble under Wine, see above), or a Vulkan translation layer for
  Direct3D 7 if one works with this game.
- Controllers: the game uses DirectInput. In our headless run it logged `no JOYSTICK device
  found`, which is expected there. To test: an Xbox One pad and Steam Input on Wine/Proton,
  trigger axes (DirectInput merges both triggers into one axis on Windows), force feedback.
- The engine's crash handler looks for a `.MAP` file to turn addresses into names
  (strings `.MAP`, `Exception %x at EIP=%s`). If we generate one from our own map, crash
  stacks come out symbolised for free. To verify.
- Ghidra's automatic analysis finds 8,710 functions in the exe, of which it names 1,539
  (library code). Raw export in `work/ghidra/out`, made by `scripts/analyze.sh`.
- Our code gets into the game through a launcher (`mm2launch.exe`): it starts the game
  suspended, loads `mm2fix.dll` into it, then lets it run. Works on Wine 11. A `dinput.dll`
  stand-in (the exe imports one function from it) also builds, but Wine did not load it
  from the game folder without a DLL override, so it is the fallback, not the default.
  Neither has been tried on Windows yet.
- The exe has no MSVC RTTI names. It does carry about 290 `Class::Method` strings in error
  messages, a first seed for naming functions.
- What differs in the RIP's audio archives compared with the CD's.
- Launching through `wine explorer /desktop=...` did not start the game in two runs, while
  setting the virtual desktop in the registry did. Cause unknown.
- The nested gamescope window sometimes comes up at 1328x1008 instead of the 1280x960 it is
  given (`-W/-H/-w/-h`), on a GNOME (Wayland) desktop: 3 of about 40 runs on 2026-11-27,
  all after 13:00 (runs `cfgA`, `test-display`, `test-mblur-sharp`; pictures and logs in
  `work/report/gs-window-size/`). The game's picture inside is right, scaled into the
  larger output, so race classes that compare the compositor's pictures fail
  (`DisplayAndHud`: the size; `MotionBlur`: "NOT RUN"); each passed when run again.
  Hypothesis: the desktop resizes the window as it maps it. Not from our code (the game
  window inside stays 1280x960).

## Assets: keeping the originals as reference

A later goal is higher-resolution textures (possibly AI-upscaled) and reworked 3D models,
edited by hand in Blender. That needs the original textures, vehicle and prop models and the
city geometry extracted into editable form and kept as the reference, and a way to load
replacements without rewriting the original archives.

- Everything lives in the four `DAVE` archives. An extractor is needed (community tools
  exist; none evaluated yet). Extracted assets are game files: they stay under `work/`.
- Formats seen in the exe's strings and mm2hook: `PSDL` for city geometry, `.pkg` for
  models, bound files for collision. Texture formats and Blender import/export tools are
  still to be surveyed.
- Loose-file overrides are known to be possible (mm2hook does it), which is the natural
  delivery route for replacement assets.
- Any engine limit on texture size or polygon count is unknown and matters here.

## Existing community work

| Project | What it is | Notes |
|---|---|---|
| [Dummiesman/mm2hook](https://github.com/Dummiesman/mm2hook) ("NuHook") | DLL hook loaded as `dinput.dll`; crash fixes, heap fix, Lua, many features | Active (last commit Aug 2026). Build 3393 only. **No licence file.** Builds with MSVC v143 and C++/CLI |
| [Fireboyd78/mm2hook](https://github.com/Fireboyd78/mm2hook) | The original hook | Quiet since Oct 2022. No licence file |
| [0x1F9F1/OpenMM2](https://github.com/0x1F9F1/OpenMM2) | Partial rewrite on top of the original binary | GPL-3.0, archived, "mostly abandoned" |
| [0x1F9F1/Open1560](https://github.com/0x1F9F1/Open1560) | Reimplementation of Midtown Madness **1** (same engine family) with an OpenGL renderer and SDL gamepad support | GPL-3.0. A model for the far-off engine work, not usable directly |
| dgVoodoo2, DDrawCompat | DirectDraw/Direct3D wrappers for Windows | Redistribution terms of dgVoodoo2 not yet checked |
| MM2 Extreme (mm2x.com) | Community site: speedboot exe, widescreen tool, dash fix | Hosts the files the Lutris script downloads |

mm2hook's source is the best existing map of the 3393 exe: it names hundreds of functions
and addresses. Decision (2026-11-20): this project does its own mapping and its own fixes
and depends on none of the above. mm2hook is read as a cross-check only.

## Sources

- MyAbandonware page and comments: `source/MidtownMadness2/INFO.md`
- mm2hook source at commit `dc081c6` (2026-08-30), cloned to `work/ref/mm2hook`
- [WineHQ bug 21249](https://bugs.winehq.org/show_bug.cgi?id=21249), [WineHQ bug 57006](https://bugs.winehq.org/show_bug.cgi?id=57006)
- [Lutris installer "CD + fixes"](https://lutris.net/games/install/11129/view)
- [WSGF entry](https://www.wsgf.org/dr/midtown-madness-2) and the PCGamingWiki page: both
  refused automated fetches; only search-result summaries were used, so read them by hand
- The game's own `README.TXT`, `badvideo.txt` and shortcuts
- Our runs: `scripts/run-wine.sh`
