mm2fix for Midtown Madness 2 (build 3393)
=========================================

Fixes and additions for the original game on Wine/Proton and modern Windows. This kit
contains no game files. It adds three files to your own copy and changes none of the
game's.

Needs: the "RIP version" of the game (midtown2.exe build 3393). The installer checks the
exe and refuses any other build.

Install
  Linux:    sh install.sh "/path/to/Midtown Madness 2"
  Windows:  double-click install.bat inside this folder, then pick or type the game folder
            (or: install.bat "C:\Games\Midtown Madness 2")

Play
  Start mm2launch.exe instead of midtown2.exe (same folder, same command-line switches).
  Under Wine:  wine mm2launch.exe

Settings are in mm2fix.ini next to the game, with a comment on each. What happened during
a session is in mm2fix.log.

Modern graphics (experimental)
  The kit also holds mm2fix-modern.ini: the same settings with our own renderer switched
  on (sun shadows, ambient occlusion, reflections on wet roads, cars and water) in a
  borderless window with an enlarged HUD. To try it, copy it into the game folder under
  the name mm2fix.ini. It needs a graphics card with Vulkan. F9 opens a
  menu with every graphics setting (Page Up / Page Down, Home / End; its last line saves
  them as your default), F8 switches all effects off for the moment, F10 switches
  between our renderer and the game's own.
  Tested under Wine on Linux only; nothing of it has run on Windows yet.

Remove
  Delete mm2fix.dll, mm2launch.exe, mm2fix.ini, mm2fix-masks.bin, mm2fix.log and the folder mm2fix-cache from the game folder.

Game pad
  Plug it in before starting; nothing to configure. Right trigger accelerates, left
  trigger brakes, left stick steers, A handbrake, B horn, X camera, Y map.
  Menus: left stick moves the pointer, A clicks. In a race Start opens the menu, the
  d-pad moves through it and A picks the entry.
  To press both triggers at once, bind them yourself in Options > Control > Customize
  Controls (click Throttle, pull the right trigger; click Brakes, pull the left one).
