# Midtown Madness 2 revival

A project to make Midtown Madness 2 (Angel Studios / Microsoft, 2000) playable again on
Linux with Wine or Proton, on the Steam Deck, and on Windows 10/11, with modern resolutions,
high frame rates and modern controllers.

The game is no longer sold. This repository contains **no game files**. It contains tools and,
eventually, a patch that you apply to a copy of the game you obtained yourself.

**Status: research phase.** Nothing here makes the game better yet. What exists is the analysis
of the available downloads, a reproducible way to run the game under Wine, and a first list of
what is broken. See [docs/research.md](docs/research.md).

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

## What you will get

- **A patch kit** for everyone: our own files plus an installer script that checks your copy
  of the game by hash and applies the fixes. It contains nothing from the game.
- **A ready-to-copy overlay zip** for personal use, built locally from the same sources. It
  is never published.

Neither exists yet.

## Getting the game files

Download the **RIP version** of Midtown Madness 2 from
an abandonware site and put the zip in
`source/MidtownMadness2/`:

```
source/MidtownMadness2/Midtown-Madness-2_Win_EN_RIP-Version.zip
sha256 9c4f90737828061b34829e927390f87ecb96197c48e4a1326d49ed9966259b7c
```

This is the only supported input. It carries game build 3393 (the "XP patch" version) without
copy protection, which is the build all community fixes target. The ISO, NoCD, XP patch and
"preinstalled" downloads from the same page are not needed; why is explained in
[docs/research.md](docs/research.md#the-downloads).

## Trying it now (Linux, Nix)

```sh
nix develop
scripts/unpack.sh                       # verifies the zip, unpacks to work/game
scripts/run-wine.sh baseline -nomovie   # headless test run with screenshots
```

Results land in `work/run/<name>/`. With plain Wine 11 and no fixes the game reaches its menu
inside a Wine virtual desktop. Races have not been tested yet. Running on the real desktop
(`MM2_HEADLESS=0`) is implemented but untried.

## What is known so far

Reproduced on this project's test setup (Wine 11.0):

- On a display that cannot switch modes (our headless test display) the game refuses to
  start: "Your machine does not have a display adapter that meets the minimum
  requirements". In a Wine virtual desktop it starts. Real desktops are untested here.
- It misreads modern video memory sizes (logs a negative amount).
- It caps its resolution list at 1600x1200.
- After an unclean exit it leaves a lock file behind; the effect on the next start is not
  yet isolated.

Reported by the community and still to be reproduced here: crashes from a fixed 32 MB heap
and other memory bugs, timers that freeze at high frame rates, poor performance on
Windows 10/11 without a DirectDraw wrapper, sound device problems, widescreen needing
third-party tools. The full list with sources is in [docs/research.md](docs/research.md).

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

1. **Diagnose**: the game usually starts and then crashes after a while of driving, so this
   step is built around automated long runs: scripted entry into a race, unattended driving,
   a crash record per run, and switches to rule causes in or out. Alongside that, compare
   renderer paths (Wine's Direct3D, dgVoodoo2, Vulkan-based translation) and test on Windows.
2. **Stabilise**: fix start-up (display detection, lock file, memory checks) and the crashes
   found in step 1. Verify on Proton, the Steam Deck and Windows.
3. **Display**: arbitrary resolutions up to 4K, correct aspect ratio for HUD and menus,
   borderless window, frame rate unlocked as far as the simulation tolerates.
4. **Controllers**: Xbox pads with separate trigger axes, Steam Input, sensible defaults.
5. **Package**: the patch kit with installers for Linux and Windows, and the personal
   overlay zip.
   Running through all steps: **map the executable** (functions, classes, data) so each fix
   rests on understood code.
6. **Stretch**: an alternate graphics mode next to the original look (better shadows,
   real-time reflections, ambient occlusion), upgraded textures and models, a native Linux
   build.

## Repository layout

| Path | Contents |
|---|---|
| `docs/research.md` | Findings, evidence, file hashes, open questions |
| `scripts/` | Unpack and run helpers |
| `flake.nix` | Development shell with all tools |
| `CLAUDE.md` | Working rules for AI coding agents |
| `source/`, `work/` | Your downloads and everything derived from them. Git-ignored |

## Legal

Midtown Madness 2 is the property of its rights holders. This project distributes none of it
and is not affiliated with Microsoft, Angel Studios or Rockstar.
