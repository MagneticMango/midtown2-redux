mm2fix for Midtown Madness 2 (build 3393)
=========================================

Fixes and additions for the original game on Wine and Proton (written for Windows too, but
not tested there yet). It adds files to your own copy of the game and changes none of the
game's.

What is in this kit
  mm2fix.dll, mm2launch.exe   our code (source: see LICENSE.txt, MIT)
  mm2fix.ini                  the settings, with a comment on each
  mm2fix-modern.ini           the same with every part of the modern look switched on (see below)
  install.sh, install.bat     the installers
  mm2fix-masks.bin            where the windows are in 430 of the game's wall pictures,
                              marked by hand. It is the one file here worked out from the
                              game: picture names and, for each pixel, "glass or not". It
                              holds no picture and no colour of the game's.
  No file of the game itself is in the kit.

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

What you see after installing
  The game in a borderless window at your desktop's resolution, menus scaled up, the
  speed and damage display enlarged, and the race drawn by a renderer of our own
  (Vulkan) in the game's original look. Without Vulkan the game's own renderer draws
  instead. To go back to the game's own 640x480 mode, set Enabled=0
  under [display] in mm2fix.ini; F10 switches between our renderer and the game's
  while playing.

Modern look (experimental)
  Off as installed. In a race press F9: a menu with every graphics setting and the
  frame rate. Switch on MODERN LOOK, then the parts you like, one at a time (sun
  shadows, ambient occlusion, night lights, reflections, window glass, ground detail,
  plants), and watch the frame rate. Arrow keys or the mouse choose and change, Enter
  switches a switch over; the last line saves the settings as your default
  (mm2fix-graphics.ini). F8 switches all effects off for the moment. While the menu
  is open the arrow keys and Enter belong to it and do not drive the car (it coasts).
  If the picture is one flat colour with our renderer on (F10 brings the game's own
  picture back): set CopyToWindow=1 under [vkr] in mm2fix.ini, or a resolution under
  [display] Width and Height. Seen on one Nvidia card at 2560x1440; cause not known yet.
  mm2fix-modern.ini is the same settings file with every part switched on: to use it,
  copy it into the game folder under the name mm2fix.ini.
  Tested under Wine on Linux with an AMD card. Earlier kits also ran on an Nvidia card
  and, through Proton, on the Steam Deck (there with the game's own renderer only);
  this kit's settings have not been tried there yet. Nothing has run on Windows.

Remove
  Delete mm2fix.dll, mm2launch.exe, mm2fix.ini, mm2fix-graphics.ini, mm2fix-masks.bin, mm2fix.log,
  mm2fix.status and the folder mm2fix-cache from the game folder.

Game pad
  Plug it in before starting; nothing to configure. Right trigger accelerates, left
  trigger brakes, left stick steers, A handbrake, B horn, X camera, Y map.
  Menus: left stick moves the pointer, A clicks. In a race Start opens the menu, the
  d-pad moves through it and A picks the entry.
  A steering wheel plugged in together with a pad stays the game's controller.
  To press both triggers at once, bind them yourself in Options > Control > Customize
  Controls (click Throttle, pull the right trigger; click Brakes, pull the left one).
