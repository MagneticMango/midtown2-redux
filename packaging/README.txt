mm2fix for Midtown Madness 2 (build 3393)
=========================================

Fixes and additions for the original game on Wine and Proton (written for Windows too, but
not tested there yet). It adds files to your own copy of the game and changes none of the
game's.

What is in this kit
  mm2fix.dll, mm2launch.exe   our code (source: see LICENSE.txt, MIT)
  mm2fix.ini                  the settings, with a comment on each
  mm2fix-original.ini         the same with the modern look and all its parts switched off (see below)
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
  (Vulkan) in its modern look, every part and every Enhanced option switched on. Without Vulkan the game's own renderer draws
  instead. To go back to the game's own 640x480 mode, set Enabled=0
  under [display] in mm2fix.ini; F10 switches between our renderer and the game's
  while playing.

The F9 menu: every graphics setting, while you drive
  PRESS F9 DURING A RACE. A panel opens over the picture with every setting of our
  renderer, and the frame rate at its top right. Open it on your first drive.
  Arrow keys (or Page Up/Down, Home/End) choose a line and change it, Enter switches a
  switch over; the mouse works too (left button more, right button less). While the
  menu is open its keys do not drive the car.
  First column: the modern look and its parts, and under PICTURE the race resolution
  (game setting, 720p, 1080p, 1440p, 4K, screen), the frame rate limit (30 to 144 fps,
  the screen's refresh rate or unlimited; at once), edge smoothing (MSAA: off, 2x, 4x,
  8x) and texture filtering. Second column, "Enhanced options": effects beyond the modern
  look, all on as installed since 0.9.1 (temporal smoothing, motion blur, bloom, automatic
  exposure, sky, fog, volumetric light, lens flare, materials).
  The last line of the first column, SAVE AS DEFAULT, keeps your settings for the next
  start (in mm2fix-graphics.ini, which wins over mm2fix.ini; delete it to go back).
  Edge smoothing and texture filtering are saved the moment you change them: they apply
  only at the next start of the game. The race resolution applies from the next race on.
  While a change waits, the panel says so in orange: restart the game, or quit to the
  race menu and start a race.
  F8 switches all effects off for the moment, F10 switches between our renderer and the
  game's own, F7 freezes the game without its menu.

Recommendations and FAQ
  What is switched on? Everything: the modern look with every part and every Enhanced
  option. The F9 menu shows the frame rate at its top right; if it is lower than you
  like, lower things in the order below.

  The frame rate is too low. What do I lower first? In this order:
    1. The race resolution (PICTURE, RACE RESOLUTION). It costs more than anything else:
       every effect is worked out for every pixel. Recommended: 1920x1080 (1080p) on a
       larger screen, about half the pixels of 1440p and a quarter of 4K. A size of
       another shape than your screen gets black bars instead of being stretched. Any
       other size: Width and Height under [display] in mm2fix.ini, or in
       mm2fix-graphics.ini once you saved in the menu (that file wins).
    2. Volumetric light (Enhanced options): worked out through the fog for every lamp;
       it only shows in the game's fog and rain.
    3. Edge smoothing (MSAA): switch it off and let temporal smoothing (TAA), on as
       installed, smooth the edges alone. It is 2x as installed.
  Then the other Enhanced options one by one, then the modern look's parts (sun shadows
  cost most), or the modern look as a whole. mm2fix-original.ini has all of it off.

  MSAA or TAA? Both smooth jagged edges, in different ways.
    MSAA takes 2, 4 or 8 samples per pixel along the edges of shapes, within one frame:
    sharp, and nothing lags behind when things move. It does not smooth the cut-out
    edges inside textures (leaves, fences, railings), grass, or the shimmer of fine
    detail and highlights. Its cost grows with the samples and the resolution. Applies
    at the next start of the game.
    TAA blends each frame with the ones before it, following how every pixel moved: it
    smooths everything, cut-out leaves, grass and shimmer too, and steadies the picture.
    It is cheap (about 2 % more load on the graphics card at 1280x960). The price: a
    slightly softer picture (TAA SHARPENING takes some of that back) and, on fast
    movement, faint trails where the frames before do not fit. Applies at once.
    Both can be on. For speed: MSAA off and TAA on.

Detail from further away
  The game shows buildings, props and cars in full detail only up to 70 m. Module lod
  makes that three times as far ([lod] Scale=300 in mm2fix.ini; 100 = the game's own,
  Enabled=0 switches it off). Tried on one machine only. A parked police car the game
  has not woken yet is drawn without wheels, as the game itself draws it from afar (its
  wheels were drawn as flickering sheets across the picture before 0.9).

Broken positions left out
  Module worldguard leaves out anything the game asks to draw at a broken position (not
  a number, or far beyond the city): one such wheel covers the whole picture. On in the
  kit ([worldguard] Enabled=0 switches it off); mm2fix.log counts what it left out.

Modern look (experimental)
  On as installed, with every part (see "The F9 menu" above). In a race press F9: a menu with every graphics
  setting and the frame rate. If the frame rate is too low, switch off parts one at a
  time (sun shadows cost most; then ambient occlusion, reflections, night lights,
  window glass, ground detail, plants) or MODERN LOOK as a whole. Arrow keys or the mouse choose and change, Enter
  switches a switch over; the last line saves the settings as your default
  (mm2fix-graphics.ini). F8 switches all effects off for the moment. F7 freezes the
  game where it is without opening a menu (F7 again lets it run): the same moment with an
  effect on and off, for exact comparisons ([freeze]). While the menu
  is open the arrow keys and Enter belong to it and do not drive the car (it coasts).
  With the night lights, a police car's flashing lamps light the road and walls
  around it ([vkr] SirenLights, percent), also from behind you without the mirror,
  its headlights flashing as well ([vkr] SirenBehind), and tail lights throw a little
  red ([vkr] TailLights).
  Ordinary traffic behind you lights the road as well ([vkr] TrafficBehind).
  Headlight beams fade softly at their sides ([vkr] SoftBeams).
  Lights of cars and street lamps fade in and out over half a second instead of
  popping on when a car comes into view ([vkr] LightFade); brake lights and a lamp
  run over switch at once.
  The lifting bridges and the ships take the fog like the rest of the city, and the bridges
  stay drawn while the game is paused ([scene] Bridges).
  The F9 menu's second column, "Enhanced options", has effects beyond the modern look,
  each on as installed (since 0.9.1; 0 in mm2fix.ini switches one off): temporal smoothing (TAA: smoother edges, steadier fine detail;
  [vkr] Taa, TaaSharpen); motion blur (what moves on the picture is smeared over the
  time a camera's shutter is open, your own car stays sharp; [vkr] MotionBlur,
  MotionBlurStrength); bloom (lamps, the sun and highlights spread into their
  surroundings, the rest stays as it is; [vkr] Bloom, BloomStrength); automatic exposure (the brightness follows the scene
  over about a second, within limits: night stays night, nothing gets darker; [vkr] AutoExposure,
  AutoExposureStrength); a physical sky (by day the game's blue gets the light of a
  clear sky worked out from the sun's height, the sun's disc and glow; the
  game's clouds, dawn, dusk, night, fog and rain skies stay; [vkr] Sky, SkyStrength);
  the distance fog reshaped (the view clear for longer, the fog closing in only towards
  its end; from half its range back to the game's own fog, which hides where the game
  stops drawing; [vkr] Fog, FogStrength, FogLow); volumetric light (in the game's fog and rain
  only: street lamps, traffic lights and car lights light up the fog round them; [vkr]
  Volumetric, VolumetricStrength, VolumetricReach: how far out lamps glow); a lens flare (with the sun in view by day, crisp
  ghosts of the lens along the line from the sun through the centre, nothing blurred;
  [vkr] Flare, FlareStrength); physical materials (roads, pavements, walls, plants, metal poles and
  painted signs get a sheen of their own: the sun and the lamps make highlights, the
  surroundings show faintly in them; what a surface throws back it no longer scatters;
  rough surfaces keep their colour; [vkr] Materials, MaterialShine). All of these keep
  the game's colours.
  Speed: the HUD and the shadow and reflection passes were made cheaper for the
  processor ([vkr] HudPieces, Cull, PushRepeats), and the city is drawn in a few
  hundred calls instead of thousands ([vkr] BatchCity); a texture the graphics card refuses is drawn
  white and tried again once a second, and mm2fix.log says why it was refused.
  mm2fix.log also says what one read of the system's clock costs on your machine.
  If the picture is one flat colour with our renderer on (F10 brings the game's own
  picture back): set CopyToWindow=1 under [vkr] in mm2fix.ini, or a resolution under
  [display] Width and Height. Seen once on an Nvidia card at 2560x1440 with a settings
  file from an older kit; gone with this kit's own mm2fix.ini. Cause not known.
  mm2fix-original.ini is the same settings file with the modern look, every part and
  every Enhanced option switched off (the game looks as it always did, and it costs least): to use it, copy
  it into the game folder under the name mm2fix.ini.
  Played under Wine on Linux with an AMD card and with an Nvidia card (0.9 on both).
  Earlier kits also ran through Proton on the Steam Deck (there with the game's own
  renderer only); 0.9 has not been tried there yet. Nothing has run on Windows.

Music
  Under Wine and Proton the game starts without its music ([wine] NoMusic=1 in
  mm2fix.ini; sound effects stay): Wine 11 does not play the game's kind of music
  (DirectMusic styles); Proton has not been tried. With Music ticked and that switch off, the game used to crash
  when a race loaded; module music now skips a piece of music that did not load
  ([music]). On Windows the music is not switched off; whether it plays there has not
  been tried.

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
