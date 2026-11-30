# Changelog

What mm2fix changes for a player. Evidence for each entry is in `docs/research.md`
(finding numbers in brackets). Everything was tested under Wine 11 on Linux in a nested
gamescope session; kits have also run on a second Linux machine with an Nvidia card (0.9
too, the owner, 2026-11-29) and, through Proton, on the Steam Deck (the owner's reports,
findings 40, 61, 62). **Nothing
has been run on Windows yet.** Entries below that name the keys F2 to F7 describe how a
feature was first switched; since finding 60 everything is in the F9 menu.

Version numbers: 0.1 was named on the day it was made. 0.2 to 0.8 were given afterwards,
at 0.9, to steps of the history: each ends at the commit its tag (`v0.2` ... `v0.8`) marks,
and its entries are the ones that commit had added. At the time no kit carried those
numbers; kits were named by their commit (for example kit `7af8485`, inside 0.7). From 0.9
on the version lives in the file `VERSION`, and a workflow on GitHub builds the kit of
each tagged version (finding 105).

## 0.9.1 (2026-11-30): every effect on

### Changed

- **Every Enhanced option is on as installed**: temporal smoothing, motion blur, bloom,
  automatic exposure, the physical sky, the reshaped fog, volumetric light, the lens flare
  and physical materials (the owner's decision). Each can still be switched off in the F9
  menu's second column, or with 0 in `mm2fix.ini`. If the frame rate is too low, the readme
  says what to lower first (the race resolution, then volumetric light, then MSAA).
- **Updating from 0.9 keeps the effects off**: the installer leaves your `mm2fix.ini` alone.
  Delete it (and `mm2fix-graphics.ini`, if you saved in the F9 menu) before installing to
  get the new defaults.
- **`mm2fix-original.ini` switches the Enhanced options off too**, so it really is the game's
  own look.
- The readme says 0.9 was also played on a machine with an Nvidia card. The repository's
  README shows the game's renderer beside ours in three scenes.

## 0.9 (2026-11-29): ready to go public

### Added

- **Release kits built by GitHub**: pushing a tag `v<version>` builds the kit from the
  repository alone (in a Nix shell with only the build tools), runs the static tests that
  need no game files, and publishes `mm2fix-<version>.zip` as the release with this
  file's section as its notes. A push to `main` builds the kit too, as a download of the
  run. `.github/workflows/kit.yml`.
- **The version is shown**: `mm2fix.log` starts with "mm2fix 0.9 loaded", and the kit's
  `README.txt` names it in its first line. A build that is not the tagged version adds its
  commit (`0.9-1a2b3c4`, `-dirty` with uncommitted changes).

- **Race resolution, edge smoothing and texture filtering in the F9 menu** (a new
  "Picture" heading). Race resolution: game setting (the game's own options), 1280x720,
  1920x1080, 2560x1440, 3840x2160 or the screen's; it applies from the next race on and is
  saved as `[display] Width` and `Height` in `mm2fix-graphics.ini` (`Width=-1`: the game's
  own setting, new). Edge smoothing (MSAA off, 2x, 4x, 8x) and texture filtering
  (trilinear, 2x to 16x anisotropic) are made when the renderer starts: a change is saved
  at once and applies at the next start of the game. While a changed setting waits, the
  menu says so in orange: "restart the game" for edge smoothing and filtering, "quit to the
  race menu and start a race" for the resolution (the owner's request). The resolution
  line's note says where other sizes go: Width and Height under `[display]` in `mm2fix.ini`,
  or in `mm2fix-graphics.ini` once saved. [106]
- **The frame rate limit in the F9 menu** (Picture): 30, 60, 80, 100, 120 or 144 fps, the
  screen's refresh rate (as installed) or unlimited. It applies at once and is saved as
  `[display] MaxFps`; before, it was read only at the start. [106]
- **The readmes explain the F9 menu**, with recommendations: what to lower first when the
  frame rate is low, and how edge smoothing (MSAA) and temporal smoothing (TAA) differ.

### Changed

- **Edge smoothing at 2 samples as installed** (was 4; `[vkr] Msaa=2`, the owner's
  decision, 2026-11-29). The benchmark baselines `base-1280` and `base-2560` (finding 83)
  were taken at 4 and no longer compare with a new kit's numbers as they are.
- **A race resolution of another shape than the screen keeps its shape** with our renderer:
  black bars, as with the game's own picture (`[display] KeepAspect`), instead of being
  stretched over the window. A race larger than the window (4K on a smaller screen) and
  one 640 wide (the game's own setting) are now drawn by our renderer too; before, it
  stayed off for both, and the F9 menu with it. [106]
- **Lifting bridges and ships**: in the modern look London's and San Francisco's lifting
  bridges and the ships on the Thames take the distance fog like everything around them (the
  game draws them with its fog left off, so they stood out from the fogged city), and the
  bridges stay drawn while the game is paused (the game stops drawing them; with F7 they
  vanished). `[scene] Bridges`. [104]
- **The sea and rivers keep the game's teal** in the modern look (the owner: ours was far
  bluer). Their own colour is now the game's at about its own brightness; before, half of it
  was a fixed blue-green and it came out at about 45 % of the game's brightness, so the sky's
  mirror decided the colour. Near the quay in San Francisco the water's green went from 76
  to 94 (the game's own: 86). The sky's reflection is as it was. [107]
- **Water with depth and a livelier surface**: looking down into it the water is deeper and
  darker, the troughs darker, and light passes through the crests turned to you, lighter
  and greener in sunshine. Twelve finer trains of ripples, in scattered directions and at
  the speed real waves of their size run, break the broad smooth sheets into small facets.
  Chosen by the owner from three strengths. [107]
- **Volumetric light reaches farther**: far lamps glow in the fog too, fading out beyond
  where the game's fog closes, instead of only the nearest few (`[vkr] VolumetricReach`,
  400 % of the fog's distance). [102]
- **Brake lights and lamps run over switch at once**: the lights' fade of 0.8 no longer
  applies to a brake light going on or off, or to a street lamp knocked over. [103]

### Fixes

- **No more flickering sheets in police chases.** A police car parked in San Francisco
  keeps four wheels the game has not placed yet (random memory) until it wakes. The game
  draws such a car only from afar, without wheels; with module lod's longer distances it was
  drawn with them, and each wheel became a sheet across the whole picture, changing every
  frame, in our renderer and the game's own. Module lod now draws a car whose wheels are not
  placed without wheels, and a new module, worldguard, leaves out anything the game asks to
  draw at a broken position (NaN or far beyond the city) as a safety net. [111]
- **The Golden Gate's cut end stays in the fog** with the reshaped fog on. The game stops
  drawing the bridge's deck at about 900 m, three quarters into its fog; the reshaped fog
  left that distance twice as clear as the game does, and the cut showed in mid-air. From
  half its range the fog now turns back into the game's, which it is from there on; the
  city nearer than about 800 m stays as clear as before. Chosen by the owner from stills. [110]
- **Mud looks like mud again**, not yellow sand (the shore of the pond by the Golden Gate;
  also dirt paths and gravel). With ground detail on, its brown was taken for yellow road
  paint: brightened, chipped and given paint's sheen by the physical materials. Unpaved
  ground now has a class of its own (by the texture's name: mud, dirt, gravel). [109]
- **No more sliding triangles on tunnel ceilings** with physical materials on (the
  Golden Gate turnaround tunnel most of all, also the city's underpasses). A surface facing
  down mirrored the reflection probe, which is taken at the camera; the seams between its
  views slid over the ceiling as you drove. Ceilings and undersides now mirror nothing;
  walls and the ground are as before. [108]
- **A street lamp you run over goes dark**; its light stayed where it had stood. [101]
- **The lights on the Golden Gate bridge's cables shine all round** instead of down like
  street lamps (told by the game's name for their model). [100]
- **Textures drawn white after several races in one session.** Textures the game let go
  of kept their place on the graphics card; after a few loads of the city all 4096 places
  were taken and every new texture came out white. They are given back now. [99]

## 0.8 (2026-11-27): enhanced options

### Added

- **Enhanced options**: a second column in the F9 menu for effects beyond the modern
  look, each off as installed. The first is **temporal smoothing (TAA)**: smoother edges
  and steadier fine detail, at some softness, sharpened again (`[vkr] Taa`, `TaaSharpen`).
  About 2 % more load on the graphics card at 1280x960. [84, 86]
- **Motion blur** (an enhanced option, off as installed): what moves on the picture is
  smeared along its way over the time a camera's shutter is open (half a frame); the
  car you drive, which moves with the camera, stays sharp, and nothing is smeared across
  its edges (`[vkr] MotionBlur`, `MotionBlurStrength`). [87]
- **Bloom** (an enhanced option, off as installed): bright light (lamps, the sun,
  highlights) spreads into its surroundings, as in a lens and the eye; what is darker
  stays as it is, colours too (`[vkr] Bloom`, `BloomStrength`). [87, 92]
- **Automatic exposure** (an enhanced option, off as installed): the picture's
  brightness follows the scene over about a second, as a camera's light meter does; by
  day in the city it stays as it was, a dark scene is lifted by at most 0.6 stops, so
  night stays night; it never makes the picture darker than the fixed exposure
  (`[vkr] AutoExposure`, `AutoExposureStrength`). [87, 95]
- **Physical sky** (an enhanced option, off as installed): by day the sky keeps the
  game's blue and gets the light of a clear sky worked out from the sun's height (deeper
  overhead, brighter round the sun), and the sun shows as a disc with a glow, also low
  in the morning and evening; the game's clouds and its dawn, dusk, night, fog and rain
  skies stay, and the city's far end fades into the sky behind it. Reflections show the
  same sky (`[vkr] Sky`, `SkyStrength`). [88, 92]
- **F7 freezes the game** without its pause menu: cars, people and the camera stand still
  while the picture keeps being drawn, so effects can be compared on the same moment;
  F7 again lets it run (`[freeze]`, module freeze). [98]
- **Lens flare** (an enhanced option, off as installed): with the sun in view by day and
  nothing in front of it, faint crisp ghosts of the lens along the line from the sun
  through the centre; nothing in the picture is blurred (`[vkr] Flare`, `FlareStrength`). [97]
- **Volumetric light** (an enhanced option, off as installed): in the game's fog and rain,
  street lamps light up tents of fog under them, traffic lights, tail lights and
  headlights glow in the fog round them; by day in fog the fog that buildings shade from
  the sun is darker. Nothing changes in clear weather (`[vkr] Volumetric`,
  `VolumetricStrength`). [96]
- **Distance fog, reshaped** (an enhanced option, off as installed): the game's fog keeps
  hiding where it stops drawing, but the view stays clear and colourful for longer and the
  fog closes in only towards its end; with the physical sky on it fades into the sky
  behind. The game's fog and rain stay as they are (`[vkr] Fog`, `FogStrength`, `FogLow`:
  how much of it lies low over the water). It replaces the physical haze, which made the
  distance dull. [95]
- **Physical materials** (an enhanced option, off as installed): roads, pavements,
  walls, plants, metal poles and painted signs get a sheen of their own as real surfaces
  do. The sun makes a broad sheen on asphalt looking towards it (most with a low sun
  ahead) and a smaller, brighter one on metal; street lamps a faint one on the ground;
  the surroundings show faintly in every surface, more at flat angles, and metal takes
  their colour. What a surface throws back it no longer scatters; on rough surfaces
  (walls, asphalt, grass) the sheen keeps the surface's own colour. Measured at the Golden
  Gate mark: facing nearly into the noon sun the picture is 3 % brighter as a whole, at
  night 2 % (`[vkr] Materials`, `MaterialShine`). [89, 92]

### Changed

- **The distant city is as bright as with the original renderer**: beyond the reach of
  the sun shadows (120 m), the sides of buildings turned away from the sun are no longer
  darkened either; seen from the Golden Gate the houses on the hills were a sixth darker
  and bluish. [93]
- **Walls in the shade are lighter and less blue**: a wall of the city in a sun shadow
  also takes the light the sunlit ground throws at it, as real walls do; the ground's shade
  stays as it was. [93]
- **The enhanced options keep the game's colours**: with all of them on, the picture by
  day had lost over a quarter of its colour and the sky was grey-lavender. Now the sky
  keeps the game's blue, the haze (since replaced by the reshaped fog) half as thick, the
  materials' sheen keeps the colour of rough surfaces, and bloom spreads only bright
  light. Measured at the Golden Gate mark: all on keeps 97 % of the base's colour, the
  sky is a little bluer than the base's. [92]
- **Lights no longer pop on**: headlight beams, tail lights, signals and street lamps
  fade in over half a second when a car comes into view, and out over 0.4 s when it
  goes, instead of switching on and off at full strength (`[vkr] LightFade`, on; 0 as
  before). [91]
- **The city costs the processor less**: its thousands of small pieces are drawn in a
  few hundred calls, one per texture and state. At the costliest view known (the Golden
  Gate bridge looking at the city) a frame needs about 1.4 ms (15 %) less of the
  processor; the picture is the same. `[vkr] BatchCity` (on; 0 only for comparing). [83, 85]
- **mm2fix.log says what the graphics card offers** beyond what is used today (ray
  tracing, drawing many draws from one buffer), as the game sees it. [83]

### Fixes

- **Streets no longer lie in shade in broad daylight** with the modern look: after a
  street had been seen from afar, a coarser version of it (and the game's quads of every
  block in sight, drawn together) went on casting onto the street up close. Now one version
  of each block of the city casts, and the quads are drawn with their block while sun
  shadows are on (`[scene] BlockQuads=0` for the old way). [94]

### Fixes to our own code

- **The modern look's last pass named a picture it never drew** (since the motion
  vectors, finding 84): with no enhanced option on, the Vulkan validation layer objected
  in every frame; nothing showed on screen. The motion vectors' test view moved into the
  enhanced options' own final pass. [87]

## 0.7 (2026-11-26): lights behind the camera, less processor time, music no longer crashes

### Changed

- **Headlight beams fade at their sides** instead of showing two hard straight edges
  from beside the car's roof (the owner chose this of three shapes). `[vkr] SoftBeams`. [80]
- **A police car behind you flashes its headlights** as a drawn one does: their beam
  was steady while the game did not draw the car. Its two headlamps are turned by the
  game's own rule. `[vkr] SirenBehind`. [79]
- **Traffic behind you lights the road**: headlight beams and tail lights of traffic
  cars the game does not draw (behind or beside the camera) are made from where the game
  has the cars, when their light reaches the picture. Cars hidden behind buildings in
  front of you get none, and these lights never take the place of a drawn car's. A
  small effect at no measurable cost. `[vkr] TrafficBehind`. [78]
- **A draw's values are sent to the graphics card only when they change** (`[vkr]
  PushRepeats`): about 8,000 calls fewer per frame in a race that sees the whole city,
  0.7 ms less for our renderer. [77]
- **Less processor time per frame in busy scenes**: our statistics read the system's
  clock three times per draw, which under Wine costs a crossing into the system each
  (114 ns here); the 2D layer is read with vector instructions; the kept shadow
  casters are looked up without touching their records. Blitz "Amazing Grace" at
  2560x1440 without a frame cap: 68 to 87 fps on the AMD machine. The log now says
  what a clock read costs on the machine. [76]

### Fixes

- **Music ticked no longer crashes a race at load.** Under Wine a band of the music could
  not be loaded (the game's file stream has no `Clone`, which Wine's DirectMusic needs),
  and the game played it anyway. Module `music` skips every piece of music that did not
  load, and also gets through the menu and a race load when DirectMusic cannot be set up
  at all. Under Wine the launcher still starts without music (`[wine] NoMusic=1`):
  Wine 11.0 plays none of the game's music, which is all DirectMusic styles. [81]

### Tooling

- `[traffic] CheckLanes=1` (diagnostic, off): follows every change of the traffic lanes'
  chains of cars and logs the first damage with what led to it, to find the cause of
  the broken chain that `LaneGuard` puts right. [56]

## 0.6 (2026-11-25): the Nvidia sessions: police lights, high resolutions, detail distance

### Changed

- **As installed, the modern look is on with every part, and reflections are at 70 %**
  (were 30 %; the owner's decision, 2026-11-24, replacing the 0.5 default of the day
  before). `mm2fix-original.ini` in the kit has the look and its parts off;
  `mm2fix-modern.ini` is gone.
- **The rear mirror no longer changes the fog** (reported by the owner; reproduced: with
  the mirror on, the road was drawn with the mirror's fog of 70 to 100 m instead of 600
  to 1000 m, and the mirror with the road's). [65]
- **The pause menu at high resolutions**: the "Resume Driving" box was enlarged and
  pushed out of place from about 1080 lines up (reported by the owner at 2560x1440;
  reproduced: its lower edge lies one pixel outside the area the HUD scaling leaves
  alone). [65]
- **The pause menu's option screens (controls, graphics) at high resolutions** are no
  longer garbled: while a menu is up over the race nothing is enlarged (reported by the
  owner at 2560x1440; reproduced; the screens' pieces lie all over the picture, so the
  "leave the middle alone" rule could not hold). [66]
- **Full-detail models from three times as far** (module `lod`, on as installed): the
  game draws buildings' fronts, props and cars in full detail only up to 70 m at its
  highest setting and nothing beyond 300 m, which shows as pop-in. `[lod] Scale=300`
  multiplies its four distances (210 m, 390 m, 600 m, 900 m). Measured here: 30 % more
  draws, 0.5 ms more per frame, one point more GPU load. [67]
- **Cars lit on one half only** (the owner: the VW New Beetle "cut in half" in the
  evening, the right half far too bright): the game draws some pieces of a car with
  the alpha test on, and our lamps lit every such piece from both sides, as they do a
  leaf. Beams of cars ahead lit the Beetle's right half from behind. Car pieces are
  now lit from their outside only. [69]
- **A texture the graphics card refuses no longer drags the frame rate down** (the
  owner, Nvidia machine, Blitz "Amazing Grace": streets, traffic lights and trees
  white, frame rate very low). Such a texture is drawn white; it used to be tried
  again at every use, every frame, which with refusals made here on purpose cut the
  frame rate from 186 to 31 fps. Now it is tried again once a second, and the log
  says why it was refused. With this the owner reports the race right and at full
  frame rate on the Nvidia machine; why textures were refused there is not
  established. [74]
- **The shadow map and the reflection probe leave out what cannot show in them**
  (`[vkr] Cull`): in Amazing Grace, which sees the whole city, the renderer's own
  work per frame fell from 10.5 to 6.6 ms and the frame rate at 2560x1440 rose from
  55 to 70 fps. [74]
- **Races with opponents no longer collapse at high resolutions** (the owner: down to
  9 fps in races on the Nvidia machine at 2560x1440, 50 to 60 in free roam). Our own
  HUD enlargement was the cause: each piece of the HUD was enlarged by a stretching
  copy of DirectDraw's on the game's surface, slow under Wine and slower the larger
  the surface, and a race has about twenty pieces (free roam five). The pieces are
  now enlarged in our renderer's own copy of the 2D layer. Measured here at 2560x1440
  without a frame cap: race start among six opponents 40 fps before, 97 after; free
  roam 72 before, 87 after. [73]
- **Police cars behind you light the road without the mirror**: the game draws nothing
  behind the camera, and our lights came from what it draws, so a police car behind
  was dark unless the rear mirror was up. The lamps of a light bar are now read from
  the game for police cars that are not drawn (`[vkr] SirenBehind`). Ordinary traffic
  behind you gave no light then; it does since [78]. [72]
- **With the rear mirror up, lamps no longer count twice**: the game draws a lamp's
  glow once per view that shows it, and we made a light of each: a police car's bar and
  headlights at double strength while the mirror showed them. One light per lamp now.
  A police car of the game's flashes its headlights in turn; the beam takes half its
  light from each. [71]
- **A police car's headlights strobe as lights too**: with the siren on the game
  flashes both headlights about seven times a second; our beam stayed steady. It now
  follows the flashes (at night the dipped beam stays between them, by day only a
  faint flash). [70]
- **Police lights light what is around them**: the flashing red and blue lamps of a
  light bar throw their colour on the road, the walls and the cars near, in step with
  the game's own flashing; strong at night, faint by day (`[vkr] SirenLights`, percent;
  part of the night lights' small lights). The lamps are no longer taken for headlights. [68]
- **Tail lights throw less red on the road** (`[vkr] TailLights=30`, percent; was the
  equivalent of 100: a red wash around every car at dusk). [67]
- **No second pointer in the menus with a pad.** The arrow we drew where the pad moves
  the pointer is off: it was made for a report that turned out to be the remote
  desktop's doing, and on a real screen it stood beside the system's pointer
  (`[pad] DrawPointer=1` brings it back). [66]

## 0.5 (2026-11-23): the F9 menu, ground detail, and the review

### Changed

- **What a fresh install looks like** (the owner's decision, 2026-11-23): the borderless
  window at the desktop's resolution, the enlarged HUD and our own renderer are on; the
  modern look and each of its parts are off. The player switches on what they like in
  the F9 menu, one part at a time. `mm2fix-modern.ini` still has everything on. Before,
  all of these were off and the player had to copy a file.
- **The F9 menu shows the frame rate**, has a switch for all ground detail and one for
  wind and plant detail, and Enter switches a switch over (it used to raise values too).
- **Keys of ours (F8, F9, F10 and the menu's) count only while the game is the window
  in front.** They used to react to keys typed into other programs.
- Blocks out of sight are drawn for shadows only while sun shadows are on.
- **Window glass and ground detail come on when switched on while playing.** A texture's
  map used to be decided once, when the texture was first met, and only with window glass
  on at that moment: starting with it off (as the kit now ships) and switching it on in
  the menu gave neither windows nor pavement joints (reproduced: "0 textures drawn with
  a map"). The maps are now made and handed out from the moment a part needs them.
- Without Vulkan the game's own renderer draws (tested by a race with no Vulkan driver).
- **While the F9 menu is open its keys no longer drive the car.** The arrows, Page
  Up/Down, Home, End and Enter chose lines in the menu and steered and accelerated at
  the same time (reproduced: 39.8 m driven in three seconds of "Up" with the menu
  open). They are now kept from the game while the menu is open, so the car coasts;
  the hand brake and every other key still work. `[vkr] MenuTakesKeys=0` gives the
  old behaviour. [64]
- `[vkr] CopyToWindow=1`: the finished picture is copied into the window's image instead
  of being drawn into it. Made for "nothing but one colour" at 2560x1440 on the
  owner's Nvidia card; not needed there in the end (the picture came with the kit's
  own settings file; cause of the fault not known). [64, 66]
- The HUD's pieces can no longer be placed outside the picture (found by a new test of
  the placement arithmetic for a 4K screen; never seen on a screen). [64]
- **A steering wheel keeps working with a pad plugged in as well** (the pad used to take
  the place of whatever controller the game read; `[pad] ReplaceWheel=1` for that). Not
  tried with a real wheel: none here. The pad is read only while the game is the window
  in front, and an empty controller slot is asked again every two seconds instead of in
  every frame.
- Our map of the exe: thirteen functions and globals that carried the names the reference
  project mm2hook uses now have names of our own; its names stand in the notes as a
  cross-check only. (The earlier commits keep the old names: history is not rewritten.)
- The frame-trace diagnostic is off by default (`[d3dtrace] Enabled=1` switches it on).

### Fixes

- **After the review (63): guards and ground maps.** Not seen as faults in play; found by
  reading the code, each now with a test.
  - Pavement joints are cut as deep in large pictures as in small ones (256-pixel
    pictures had a quarter of the depth); a joint lying on a picture's edge is one joint,
    not two; road pictures taller than wide are judged by all their rows.
  - The crash record no longer stops after 40 exceptions: the first three at each place
    are written in full, repeats are counted, and a fault at a new place is always
    written. Before, the faults the game catches itself could use the limit up and leave
    the one that ends the game without a record.
  - The record of where a stuck game is no longer writes to the log while the game's
    thread is stopped (it could have frozen the game it was describing).
  - Our hooks into Direct3D, DirectInput and DirectSound are installed under a lock,
    and each knows the original function before it goes live.
  - Our renderer: a surface the game uses again for another picture now gets that
    picture's windows and joints (it kept the first one's); texture memory that is
    freed is used again (it only ever grew); a frame that fails after it began no longer
    stops the game for good (reproduced with a test switch: the game stood still at the
    first refused frame); rain rings and wind no longer jump at every full hour.
  - Found by the Vulkan validation layer, which now runs as a test: the probe of the
    surroundings was drawn while bound for reading, and the shadow map was read once
    before it had been written. Both corrected; the layer is clean for our renderer at
    night in rain on the AMD card. Not yet tried on the Nvidia card.
  - The grain, puddle and rain-ring patterns are worked out with whole numbers instead of
    a sine: the same on every graphics card and far from the map's origin. The patterns
    lie elsewhere than before; their look is meant to be the same.
  - The kit: both installers stop with a message when a file is missing or cannot be
    copied (the Windows one used to say "Installed." whatever happened; it is still not
    run on Windows); the licence is in the kit; the readme lists every file and says
    which one is worked out from the game (`mm2fix-masks.bin`). The masks file is now
    in the repository, so a clone builds the same kit.

### Experimental

- Our renderer now works with `[display] Width`/`Height` below the screen's size: it
  draws at that size and stretches the picture (before, it did not come on at all). [62]
- Shaders no longer take screen differences inside branches (black lines reported on an
  Nvidia card; fix not yet confirmed there); ambient occlusion no longer goes to black. [61]
- **Graphics menu**: F9 opens a menu with every setting of our renderer, its last line
  saves them as the default; F8 switches all effects off for the moment; F10 switches
  the renderer. The F2 to F7 keys are gone. [60]
- **Pavement joints, wheel tracks, wind in palms and trees, ringed trunks** in the
  modern mode (`[vkr] Joints`, `TyreWear`, `Puddles`, `Wind`, `PlantDetail`). [60]
- **Roads, pavements and grass have fine grain near the camera** in the modern mode,
  made up by the renderer over the game's blurry ground pictures (`[vkr] GroundDetail`). [59]

## 0.4 (2026-11-23): night lights and window glass

### Experimental

- **A crash while driving in traffic is caught**: when a lane's list of cars is broken,
  the game's traffic update read through a null pointer and the game ended. The lane is
  now put right and the game goes on (`[traffic] LaneGuard`). Seen once; whether it is
  the long-standing crash is not known. [56]
- **See-through glass on buildings** is plain glass in the modern mode, softly mirroring
  its surroundings, in place of the game's blue streaked sheet (the parking garage and
  the white tower's lobby in San Francisco). Windows lean slightly differently from one
  to the next and catch the sun. [54, 57]
- **Windows mirror their surroundings** in the renderer's modern mode, from a map per
  texture that marks the glass. The maps are made from your own game files at the first
  start (under a second) and kept in `mm2fix-cache`. For 430 textures the kit says where
  the glass is (`mm2fix-masks.bin`, gone through by hand); the rest is found by rule.
  `[vkr] Detail=0` turns it off, `MakeMaps=0` the making. [53, 55]
- **Rain rings** on puddles and on water in the renderer's modern mode (`[vkr]
  RainRings=0` turns them off). [52]
- **Street lamps and headlights light the night** in the renderer's modern mode (`[vkr]
  Lights=0` or F2 turns them off, `LightStrength` sets how much): the game's lamp glows
  become lights on the road, pavements, walls and cars near them, and every car near by
  throws a beam, the player's own also seen from the bumper. Signals and tail lights
  colour what is near them, lanterns shine all round, and a lamp's body no longer cuts
  through its own glow. [50]

### Fixes to our own code

- **Bright pink start-up screen with our renderer on**: its see-through colour filled the
  game's picture also while there was no frame of ours to show under it. [51]

## 0.3 (2026-11-22): sun shadows, ambient occlusion, reflections

### Experimental

- **Sun shadows** in the renderer's modern mode (with `[scene] Enabled=1`; `[vkr]
  Shadows=0` or F5 turns them off): cars, trees, lamp posts, people and buildings cast
  shadows where the game's sun stands, long ones in the morning and evening, moonlight
  shadows at night, faint ones under clouds and in fog, none in rain. Walls facing away
  from the sun are in shade. They reach 120 m from the camera; beyond that, and in
  rain, the game's own flat shadows stay. [47]
- **Ambient occlusion** in the renderer's modern mode (`[vkr] AmbientOcclusion=0` or F4
  turns it off): soft darkening where things meet, under cars, at the foot of walls,
  along kerbs, inside tree crowns. [48]
- **Reflections** in the renderer's modern mode (`[vkr] Reflections=0` or F3 turns them
  off): in rain the wet road mirrors lamps, traffic lights, headlights, trees and cars,
  in puddles sharply, on the damp asphalt between them as faint drawn-out streaks; car
  paint and glass get a sheen in any weather, in place of the game's painted-on
  highlight (`[vkr] GameShine=1` keeps that). Cars mirror their surroundings from a
  probe drawn around the camera, the same whichever way they point; traffic only
  faintly. The sea and rivers have a moving surface of their own that mirrors sky,
  bridge and skyline. [49]
- **Shadows of buildings out of sight** stay: the renderer remembers the city's pieces
  it has been given and lets them go on casting when the game stops drawing them
  (`[vkr] KeepCasters=0` turns that off). [49]

### Fixes to our own code

- **The game ending with "FindHeap" while the new renderer was on** (three times in play
  tests): our code followed pointers of the game's into memory that could not be read.
  Every such read now goes through a guarded copy that fails instead of faulting, and a
  drive test exercises it in every frame. [49]

## 0.2 (2026-11-21): a renderer of our own

### Fixes

- **Traffic cars lost at the edge of the simulated area.** The game only keeps traffic
  alive on the roads around the player. A car that reaches the end of a one-way road
  whose continuation is not alive is taken off the map, and there the game looks the
  car's position up as an intersection without checking that it is one. For a car
  already standing on the next road the number is a road number: San Francisco has 428
  roads by the game's count but only 214 intersections, so a high road number names an intersection that
  does not exist, and the game reads through a null pointer. The game's own safety net
  catches the fault ("Vehicle 227 biffed" in its debug output); by our reading of the
  code the car is then never handed back to the pool of free traffic cars (the effect
  on screen was not looked at). The fix checks what the number means
  and takes the car out of the right list. Seen once in play; provoked on demand with
  a test switch: four faults in three minutes before, none in nine such removals
  after. Module `traffic`. [43]
- **Start hanging with no window.** Before anything else the game measures the
  processor's clock rate and repeats until three measurements agree within 5 MHz,
  which a millisecond clock cannot promise on a processor of today. Replaced by one
  measurement against the high-resolution counter. The loop could not be provoked on
  demand, so this rests on the stack of three stalled starts and on reading the code,
  not on a before/after run. Module `cpuspeed`. [20, 44]

### Experimental

- **A renderer of our own (Vulkan) behind the game's Direct3D calls**, off by default
  (`[vkr] Enabled=1`): fog, the game's depth layering, HUD and menus on top, the map
  view, pedestrians and sparks. A first step towards a modern graphics mode. Compared
  with the game's own picture at noon, in the evening, at night, in fog and rain and in
  London: they match. The game changes its lights several times within a frame; the
  renderer follows that now. It reports every drawing state it does not reproduce. [42]
- **The renderer is told what it is drawing** (module `scene`, off by default): sky,
  ground and buildings, standing objects, vehicles, pedestrians, props, the game's own
  flat shadows, glows, effects, and which object a draw belongs to. The groundwork for
  real shadows, reflections and lighting. F7 tints the picture by kind. [45]
- **A modern frame pipeline** in the renderer (`[vkr] Modern=1` or F6, off by default):
  linear light, a floating-point picture with room above white, lighting per pixel, a
  tone curve at the end. Made to look like the original for now (measured: within a few
  percent); it is what shadows, reflections and real lighting will be built on. [46]

### Tooling

- **Test suite in levels** (`scripts/test.sh`): static checks in seconds after every
  change (build, every code patch against the supported exe, module table, settings
  file, map, no game files in the repository), a headless start to the menu (1.5
  minutes), drives on the real GPU on demand (10 minutes), the 30-minute soak only on
  request.
- `scripts/sites.sh` and `tools/drawsites.py`: which game code issues each draw of a
  frame, as a tree of functions.
- Module `hitch` (test aid, off): makes the game stutter on purpose to look for faults
  that depend on frame time.
- `tools/bai.py` also reads each road side's flags (bit 0: no traffic this way).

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
  it again. Cause found and fixed after 0.1, see 0.2. [20, 27, 44]
- HUD: the "Check: 0/11" text is not scaled; dashboard view, full-screen map and
  widescreen are unchecked. The loading picture is stretched on widescreen.
- Pad: both triggers together cancel out with the stock bindings (bind Throttle and
  Brakes to the triggers themselves to avoid it); no pad pointer in the in-race menu;
  keyboard driving with a pad plugged in needs `[pad] AutoSetup=0`.
- Untested: Windows 10/11, Steam Deck, Proton, Steam Input, London, multiplayer, sessions
  longer than 30 minutes, 1440p and 4K.
