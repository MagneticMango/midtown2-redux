/* Known addresses in midtown2.exe build 3393 (sha256 4f24cf2d...174eb0).
 * The exe is not relocatable: these are absolute virtual addresses.
 * Each entry says how it was found, so it can be re-checked. */
#ifndef MM2_GAME_H
#define MM2_GAME_H

/* "Angel: 3393 / Nov  3 2000 14:34:22". Found by searching the exe for the build string. */
#define GAME_BUILD_STRING_ADDR 0x5C28FC
#define GAME_BUILD_STRING      "Angel: 3393 / Nov  3 2000 14:34:22"

/* Code section bounds, from the PE section table (.text 0x401000, size 0x1ae1bd). */
#define GAME_TEXT_START 0x00401000
#define GAME_TEXT_END   0x005AF1BD

/* IDirect3DDevice7 *lpD3DDev. Found in a Wine +ddraw trace: the game passes this address
 * as the output pointer of IDirect3D7::CreateDevice. */
/* WinMain's call to the processor speed measurement (function 0x4C9470: three rdtsc/Sleep(100)
 * measurements that must agree within 5 MHz, repeated until they do). Found from the stack
 * hangwatch recorded in a stalled start: the main thread sat in Sleep called from 0x4C93F5. */
#define GAME_CPUSPEED_CALL_ADDR 0x401208
#define GAME_LPD3DDEV_ADDR 0x6830C8

/* The renderer's DirectDraw objects. Found by disassembling the function that sets up
 * rendering, next to its error strings ("lpDD->CreateSurface(&SD,&lpdsZ,NULL)" and
 * "lpdsRend->AddAttachedSurface(lpdsZ)"): the globals loaded just before each call. */
#define GAME_LPDD_ADDR     0x6830A8 /* IDirectDraw7 *lpDD */
#define GAME_LPDSREND_ADDR 0x6830CC /* IDirectDrawSurface7 *lpdsRend, the render target */
#define GAME_LPDSZ_ADDR    0x682FA4 /* IDirectDrawSurface7 *lpdsZ, the Z-buffer */
#define GAME_SCREEN_HEIGHT_ADDR 0x683100 /* int, copied into the Z-buffer's dwHeight */
#define GAME_SCREEN_WIDTH_ADDR  0x683128 /* int, copied into the Z-buffer's dwWidth */

/* "call dword [ecx+0x18]; cmp eax, ebx": the CreateSurface call for the Z-buffer. */
#define GAME_ZBUFFER_CREATE_CALL 0x4A9C0E

/* void gfxSetRes(int width, int height, int cdepth, int zdepth, char parseArgs), cdecl.
 * Found as the one function reading the "width", "height", "cdepth", "zdepth" switches;
 * starts with push ebp; mov ebp,esp; sub esp,0x8c (9 bytes). The name is ours. */
#define GAME_SETRES_FN        0x4A8CE0
#define GAME_SETRES_PROLOGUE  9
/* Return address of the gfxSetRes call in the function that starts a game phase (menu or
 * race). That function has an ebp frame and its first argument is "is menu". */
#define GAME_SETRES_RET_BEGINPHASE 0x401BF5
/* char: 1 while the renderer runs windowed. Set by the "-window" switch and by the phase
 * start code; read when surfaces are created and when a frame is presented. */
#define GAME_IN_WINDOW_ADDR   0x6830D0
/* HWND of the game window, passed to MoveWindow and MapWindowPoints. */
#define GAME_HWND_ADDR        0x6830B8

/* "push 0x2000000": the size argument of the call that sets up the game's heap, in the
 * start-up function next to the "checkalloc" switch. Found by searching the code for the
 * 32 MB constant; it occurs once. */
#define GAME_HEAP_SIZE_PUSH 0x4015D7
/* Pointer to the game's heap allocator object, stored right after that call. Fields seen
 * in the allocate function (0x5767A0): +4 base, +8 size (top), +0xC bytes used. */
#define GAME_HEAP_ALLOCATOR_PTR 0x6B46A8

/* State flags of the game's message loop (0x4A9110) and window procedure (0x4A88F0, which
 * logs "gfxWindowProc: WM_ACTIVATEAPP ..."). Bit 2 is set on WM_ACTIVATEAPP(FALSE) and
 * cleared on WM_ACTIVATEAPP(TRUE); while bit 2 or 8 is set and bit 0x10 is not, the loop
 * blocks in GetMessage. Found from the hang stack (0x4A9144) and the decompiled functions.
 * Bit 1 is set on WM_CLOSE. The meaning of bits 8 and 0x10 is not established. */
#define GAME_PUMP_FLAGS_ADDR 0x683114
#define GAME_PUMP_INACTIVE 0x2

/* In BeginPhase, between "Just before loading screen" and "Just after loading screen":
 * "call 0x4AEDC0" (thiscall: image, width, height), which resizes the loading picture
 * to the race resolution the game chose. Found by decompiling BeginPhase. */
#define GAME_LOADSCREEN_SCALE_CALL 0x401C75
#define GAME_IMAGE_SCALE_FN 0x4AEDC0

/* BeginPhase(char is_menu): sets up either the front-end menus (1) or a race (0). Named
 * from its log line "Start of BeginPhase". Starts with push ebp; mov ebp,esp; push -1
 * (5 bytes: 55 8B EC 6A FF). */
#define GAME_BEGINPHASE_FN 0x401AA0
#define GAME_BEGINPHASE_PROLOGUE 5

/* Import slot of DSOUND.dll ordinal 1 (DirectSoundCreate); the exe imports DirectSound
 * by ordinal, so it cannot be found by name. From the import table (objdump -p). */
#define GAME_IAT_DIRECTSOUNDCREATE 0x5B0020
/* DMusicObject::InitPerformance (name from its error strings): creates the DirectMusic
 * performance and calls its Init, returns 1 on success, 0 on failure (thiscall, one
 * argument). The Wine hang at race load and when music is switched on sits inside that
 * Init call (return address 0x5160F1). Starts with 55 8B EC 8B 41 08. */
#define GAME_DMUSIC_INITPERF_FN 0x516050
#define GAME_DMUSIC_INITPERF_PROLOGUE 6

/* ---- music (module music, research 81) ----
 * The game's DirectMusic objects, kept in two globals: the performance (vtable slot 0x10
 * PlaySegment, 0x38 IsPlaying, called through it at 0x5179A0 and 0x517A00) and the game's
 * own loader (a C++ copy of the DirectX SDK's sample loader, vtable 0x5B4D30, made at
 * 0x516220; set by 0x517580). Either is 0 when DirectMusic could not be set up. */
#define GAME_DM_PERFORMANCE 0x6B1594
#define GAME_DM_LOADER 0x6B1598
/* A piece of music (our name "music piece", 0x18 bytes, an array of them per kind in the
 * music object at +0x30 and +0x34): +0 its band (IDirectMusicBand), +4 its segment, +0x10
 * the segment's state. Its methods are thiscall:
 * - play_band (0x5179A0, no argument, returns a bool): band->CreateSegment, then the
 *   performance plays it. Uses the band unchecked: a band that did not load faults at
 *   0x5179B1, the crash at race load with Music ticked. Starts 55 8B EC 51 8B 01.
 * - piece_playing (0x517A00, no argument): performance->IsPlaying, unchecked: research 35's
 *   fault at 0x517A0C. Starts A1 94 15 6B 00 (mov eax, [0x6B1594]).
 * - piece_play (0x517A40, two arguments): checks the segment, not the performance. Starts
 *   55 8B EC 57 8B F9.
 * - load_band (0x5178C0, one argument: the file name): loader->GetObject, then
 *   band->Download into the performance; both unchecked. Starts 55 8B EC 81 EC 50 03 00 00.
 * Found from the error strings each prints ("SegmentWrapper::PlayBand()" and so on) and
 * the stack of the crash (0x5179B1 <- 0x516DC1 <- 0x438C9A <- 0x433F7F). */
#define GAME_MUSIC_PLAY_BAND_FN 0x5179A0
#define GAME_MUSIC_PLAY_BAND_PROLOGUE 6
#define GAME_MUSIC_PLAYING_FN 0x517A00
#define GAME_MUSIC_PLAYING_PROLOGUE 5
#define GAME_MUSIC_PLAY_FN 0x517A40
#define GAME_MUSIC_PLAY_PROLOGUE 6
#define GAME_MUSIC_LOAD_BAND_FN 0x5178C0
#define GAME_MUSIC_LOAD_BAND_PROLOGUE 9
/* The music object's change of piece through the composer (thiscall, three arguments;
 * its error string "IDirectMusicComposer::AutoTransition"): uses the composer at +0x14
 * and the array of pieces at +0x30 unchecked. Starts 55 8B EC 51 53. */
#define GAME_MUSIC_SWITCH_FN 0x516E90
#define GAME_MUSIC_SWITCH_PROLOGUE 5
#define GAME_MUSIC_COMPOSER 0x14
#define GAME_MUSIC_PIECES 0x30
/* The music object's teardown (0x515DF0, thiscall; called through 0x517400 when a phase
 * ends, as on leaving the menu for a race) stops the performance it keeps at +8 without
 * looking, at 0x515E0F: mov eax,[esi+8]; push ebx x3; mov ecx,[eax]; push ebx; push eax;
 * call [ecx+0x14] (13 bytes, ebx is 0 there). Everything after checks. With no
 * performance it faulted at 0x515E15 (reproduced with [music] TestNoPerformance=1). */
/* More methods of the music object (thiscall) that use its performance (+8) or its loader
 * (+0x10) without looking; with no performance the loader is never made either, so each
 * faulted in turn (reproduced with [music] TestNoPerformance=1; names from their strings):
 * - load_motif (0x516970, three arguments): loader->GetObject, faulted at 0x516AEA.
 *   Starts 55 8B EC 81 EC BC 05 00 00.
 * - scale_volume and scale_tempo ("ScaleMasterVolume", "ScaleMasterTempo"; 0x516FB0 and
 *   0x517020, one argument): performance->SetGlobalParam. Both start 55 8B EC 8B 41 08. */
#define GAME_MUSIC_LOAD_MOTIF_FN 0x516970
#define GAME_MUSIC_LOAD_MOTIF_PROLOGUE 9
#define GAME_MUSIC_SCALE_VOLUME_FN 0x516FB0
#define GAME_MUSIC_SCALE_TEMPO_FN 0x517020
#define GAME_MUSIC_SCALE_PROLOGUE 6
#define GAME_MUSIC_LOADER 0x10
#define GAME_MUSIC_TEARDOWN_STOP_ADDR 0x515E0F
#define GAME_MUSIC_TEARDOWN_STOP_LEN 13
#define GAME_MUSIC_PERFORMANCE 0x08
/* The IStream vtable of the game's music file stream (the SDK sample's file stream, made at
 * 0x518A40, opened at 0x518AB0 from the archive's aud\dmusic): slot 13 is Clone, which
 * answers E_NOTIMPL (0x518E40). Wine's DirectMusic needs Clone for every sample of an
 * instrument collection (research 81). */
#define GAME_MUSIC_STREAM_VT 0x5B4D7C
#define GAME_MUSIC_STREAM_CLONE_FN 0x518E40

/* The selected controller type: 0 mouse, 1 keyboard, 2 joystick, 3 game pad, 4 steering
 * wheel (order of the list in Options > Control; the input code at 0x52D610 and 0x52CD50
 * indexes the binding table with it and treats 2 and 4 as the types with an analog
 * throttle). */
#define GAME_CONTROLLER_TYPE_ADDR 0x6B1D14

/* mmInput::SetControllerType (our name; class from its message "mmInput::AttachToPipe()
 * required before mmInput::Init()"): thiscall, one argument, the controller type. Stores
 * it at 0x6B1D14 and sets the input object up for it. Starts with push ebp; mov ebp,esp;
 * push ebx; push esi (55 8B EC 53 56). Found as a writer of 0x6B1D14. */
#define GAME_SET_CONTROLLER_TYPE_FN 0x52C380
#define GAME_SET_CONTROLLER_TYPE_PROLOGUE 5

/* ---- traffic (module traffic, research finding 43) ----
 * The AI map object (the game's "aiMap", named from its "AIMAP.Init" log lines): the
 * address is the `mov ecx, 0x6B2E10` in front of every call of the two look-ups below. */
#define GAME_AIMAP_ADDR 0x6B2E10
/* aiMap look-ups, thiscall(index): return the object or print "Returning a NULL
 * Intersection. Idx: %d" / "Returning a NULL Path for %d." and return 0 when the index is
 * out of range. Found from those strings. The counts they compare against are shorts in
 * the map object (+0x28 intersections, +0x30 roads), the arrays are at +0x24 and +0x2C. */
#define GAME_AIMAP_INTERSECTION_FN 0x534880
#define GAME_AIMAP_ROAD_FN 0x534850
#define GAME_AIMAP_INTERSECTION_COUNT 0x28
#define GAME_AIMAP_ROAD_COUNT 0x30
#define GAME_AIMAP_ROADS 0x2C
/* Intersection: take a car out of its list of cars (list head +0x24, linked through car
 * +4), thiscall(car). The read at 0x54A0D3 is where finding 43 faulted. Decompiled. */
#define GAME_INTERSECTION_REMOVE_CAR_FN 0x54A0D0
/* Road: take a car out of the list of one road section, thiscall(car, section, side);
 * lists at road +0xF4 (side 1) and +0x90 (other side), one entry per cross-section (count:
 * short at road +8), linked through car +4 like the intersection lists. Decompiled; its
 * callers (0x568410 and its siblings) pair it with the look-up 0x534850. */
#define GAME_ROAD_REMOVE_CAR_FN 0x5470B0
#define GAME_ROAD_SECTION_COUNT 0x08
/* Its counterpart: put a car at the head of a road section's list, same arguments.
 * 0x568410 calls it right after writing the car's new place. */
#define GAME_ROAD_ADD_CAR_FN 0x547060
/* A traffic car's place on the map, kept up to date by 0x568410: number (+0xDC), what it
 * numbers (+0xDE: 1 road, 3 intersection), and for a road the section (+0xE2) and side
 * (+0xE4). Read off 0x568410, which removes the car from the old place and adds it to the
 * new one, testing +0xDE before every look-up. */
#define GAME_AICAR_PLACE_INDEX 0xDC
#define GAME_AICAR_PLACE_KIND 0xDE
#define GAME_AICAR_PLACE_SECTION 0xE2
#define GAME_AICAR_PLACE_SIDE 0xE4
#define GAME_PLACE_ROAD 1
#define GAME_PLACE_INTERSECTION 3
/* More of a traffic car, for log lines: its rail state starts at car +0x10 (0x539DD0
 * passes car +0x10 to the rail set-up 0x539750), so the rail's current road (+0x3C) and
 * next road (+0x38) are car +0x4C and +0x48; a road's number is the short at road +10
 * (compared with road numbers in 0x537F30). */
/* The traffic cars themselves (research 78): aiMap's look-up 0x5348B0, thiscall(index)
 * (address first seen in the reference project mm2hook, then decompiled here;
 * prints "Returning a NULL Vehicle. Idx: %d" when out of range), returns
 * index * 0x1A0 + the pointer at aiMap +0x38, the count a short at aiMap +0x40. Where a
 * car is: the traffic car's draw object (class table 0x5B590C, draw 0x552160) returns its
 * matrix from its third virtual function 0x553020 (disassembled): the object holds the car
 * at +0x14, the car a pointer to a 3x4 placement at +0xD8 (position at +0x24). */
#define GAME_AIMAP_VEHICLES 0x38
#define GAME_AIMAP_VEHICLE_COUNT 0x40
#define GAME_AICAR_SIZE 0x1A0
#define GAME_AICAR_MATRIX 0xD8
/* The cars not on the map now: a list from aiMap +0x44 through car +0x90, its length a
 * short at aiMap +0x1CA (0x53A600, decompiled: takes a car out of that list and counts it
 * down, "ERROR: Can't ID Ambient." when it is not there). Seen in a drive (research 78):
 * the list's length matched the short in 16 of 16 looks, and cars in it keep the place
 * and placement they had when taken off. */
#define GAME_AIMAP_FREE 0x44
#define GAME_AIMAP_FREE_COUNT 0x1CA
#define GAME_AICAR_FREE_NEXT 0x90
#define GAME_TRAFFIC_INSTANCE_VT 0x5B590C
#define GAME_TRAFFIC_INSTANCE_CAR 0x14
#define GAME_AICAR_ROAD 0x4C
#define GAME_AICAR_NEXT_ROAD 0x48
#define GAME_AICAR_NEXT_SIDE 0x52 /* rail +0x42: side of the next road, 1 or -1 */
#define GAME_ROAD_ID 0x0A
/* In the function at 0x56DDB0 (a traffic car moving on along its rail; the error string
 * "Unknown aiVehicle::m_nRailType" is in it), where a car at a road's end is taken off the
 * map: "call 0x534880; mov ecx,eax; call 0x54A0D0" with the car and its place number
 * already pushed, and no test of the place kind. Return address 0x56E324 in the finding 43
 * stack. */
#define GAME_AICAR_DESPAWN_LEAVE_CALL 0x56E318
/* The cars on a road, per lane (research 56; decompiled: aiPath::UpdateVehicles 0x543FC0
 * walks them, 0x549060 appends a car, 0x548E70 takes the first off, 0x549540 one from the
 * middle). A road has two sides. Per side: the number of lanes (short), then three arrays
 * with one entry per lane: how many cars (short), the first car, the last car. The cars of
 * a lane are chained through the car itself: next at car +0xA0 + 4 * lane, previous at
 * car +0x90 + 4 * lane. */
#define GAME_ROAD_LANES_A 0x38
#define GAME_ROAD_LANE_COUNTS_A 0x84
#define GAME_ROAD_LANE_FIRST_A 0x88
#define GAME_ROAD_LANE_LAST_A 0x8C
#define GAME_ROAD_LANES_B 0x9C
#define GAME_ROAD_LANE_COUNTS_B 0xE8
#define GAME_ROAD_LANE_FIRST_B 0xEC
#define GAME_ROAD_LANE_LAST_B 0xF0
#define GAME_AICAR_LANE_NEXT 0xA0
#define GAME_AICAR_LANE_PREV 0x90
/* The three lane-list functions above, thiscall(road, car, lane, side), ret 0xC, side 1 the
 * second set of arrays (decompiled): append 0x549060 (starts 55 8B EC 8B 45 10), take the
 * first 0x548E70 (55 8B EC 8B 55 10; hands any other car to 0x549540, and does nothing
 * when the car is first but has no next while the count is above 1), take one from the
 * middle 0x549540 (55 8B EC 8B 45 10; returns in edx:eax; relinks the car before it only
 * when both cars name the same road at +0x4C). And the push onto the list of cars off the
 * map, thiscall(aiMap, car), 0x53A5B0 (55 8B EC 56 8B 75 08): it writes car +0x90 (the
 * free list's link, which is also lane 0's previous pointer) and +4, not the lane chains.
 * Callers from calls.tsv: 0x56DDB0 (a car moving along its rail), 0x56C1B0, 0x547C00,
 * 0x536A30, 0x56B750. Used by [traffic] CheckLanes (research 56). */
#define GAME_LANE_APPEND_FN 0x549060
#define GAME_LANE_TAKE_FIRST_FN 0x548E70
#define GAME_LANE_TAKE_FN 0x549540
#define GAME_LANE_FN_PROLOGUE 6
/* The fifth: put a car into a lane at its place, thiscall(road, car, lane, float distance,
 * side), ret 0x10 (decompiled): walks the count's number of cars to the first one behind
 * the distance (car +0x24) and links the car in before it, or at the end. Like the append,
 * it does not look at whether the car still links on in that lane number. Called by the
 * car placement 0x539DD0, the lane change in 0x56B750, 0x551520 and 0x56EE60. Starts
 * 55 8B EC 8B 45 14. */
#define GAME_LANE_INSERT_FN 0x5491C0
#define GAME_AIMAP_FREE_PUSH_FN 0x53A5B0
#define GAME_AIMAP_FREE_PUSH_PROLOGUE 7
/* A traffic car's rail (at car +0x10) as the lane code uses it: rail +0x2C the lane the
 * car is listed in, +0x2E the lane it goes to, +0x30 its lane now (= car +0x40, which the
 * walk compares), +0x40 the side (car +0x50). Read off 0x56C1B0 and 0x56DDB0. */
#define GAME_AICAR_LANE_LISTED 0x3C
#define GAME_AICAR_LANE_TO 0x3E
#define GAME_AICAR_SIDE 0x50
#define GAME_AICAR_LANE 0x40 /* short: the lane the car is in; aiPath::UpdateVehicles updates a car only where this equals the lane being walked */
/* In aiPath::UpdateVehicles: the two instructions that read a car's next-in-lane pointer
 * (mov edx,[ecx+esi*4+0xA0]; ecx = the car, esi = the lane, edi = the road, the number of
 * cars walked so far at [ebp-0x20] and [ebp-0x2C]), and where each loop goes when a lane
 * is done (inc esi ...). Disassembled; the fault of research 56 is at the second. */
#define GAME_UPDATE_VEHICLES_NEXT_A 0x544021
#define GAME_UPDATE_VEHICLES_LANE_DONE_A 0x544086
#define GAME_UPDATE_VEHICLES_NEXT_B 0x5440C5
#define GAME_UPDATE_VEHICLES_LANE_DONE_B 0x54412A

/* ---- what the game draws when (module scene, research finding 45) ----
 * The function that draws a frame of the city for a list of rooms, thiscall(view, mask,
 * list of (room number, distance) pairs, count), returns with ret 0x10. Found as the
 * common caller of nearly every draw of a frame (scripts/sites.sh), then decompiled.
 * In our map: cityLevel::draw_frame (the class name is in the game's own messages; the
 * rest is ours). The reference project mm2hook has the same address, and the ones below
 * it was compared for (sky, room terrain, quad batch, the classes' draw functions),
 * under its own names: read as a cross-check, names not taken. It starts "push ebp; mov ebp, esp; sub esp, 0x748". */
/* The city's rooms (blocks). From the routine that makes the list of rooms to draw (around
 * 0x445620, disassembled: it walks from room to room and keeps a room when the sphere at
 * +0x0C..+0x18 of its record passes the view test 0x4B19D0) and from the room loop of
 * 0x445820 (0x4459A9..0x4459D2: record = level[+8][room], ambient colour at record +0x1C
 * stored to 0x661974, 3 - detail stored to 0x684D35, the room's geometry object taken
 * from the table at [0x62997C]). The level object is at [0x655D9C] (0x443625); its room
 * count at +0x0C was read at run time (0x494 = 1172 in San Francisco, the table ending
 * there). */
#define GAME_LEVEL_PTR 0x655D9C
#define GAME_LEVEL_ROOMS 0x08
#define GAME_LEVEL_ROOM_COUNT 0x0C
#define GAME_LEVEL_MAX_ROOMS 8192
#define GAME_PAGE_TABLE_PTR 0x62997C
#define GAME_ROOM_SPHERE 0x0C
#define GAME_ROOM_AMBIENT 0x1C
#define GAME_ROOM_AMBIENT_NOW 0x661974
#define GAME_ROOM_DETAIL_NOW 0x684D35
#define GAME_LEVEL_DRAW_FN 0x445820
#define GAME_LEVEL_DRAW_PROLOGUE 9
/* Direct calls inside it, in the order they run, and what they call (each target's
 * arguments read off its "ret N" and the pushes in front of the call):
 * ground and buildings of one room, thiscall(detail, room data), ret 8 */
#define GAME_LEVEL_DRAW_TERRAIN_CALL 0x4459D2
#define GAME_ROOM_TERRAIN_DRAW_FN 0x448330
/* the batch of quads the rooms left, no arguments */
#define GAME_LEVEL_DRAW_TERRAIN_FLUSH_CALL 0x4459E5
#define GAME_QUAD_FLUSH_FN 0x4A5B80
/* What that flush calls when the batch holds anything (count at GAME_QUAD_COUNT): draws the
 * batch, a draw per texture across every block drawn so far, and empties it; cdecl, one byte
 * argument (0: as the flush passes it), no return value (0x4A5B80 disassembled: push 0, call,
 * add esp 4; 0x4A5620 decompiled). Module scene calls it after each block while the renderer
 * casts sun shadows, so that the block's quads are drawn as part of it (research 94). */
#define GAME_QUAD_DRAW_FN 0x4A5620
#define GAME_QUAD_COUNT 0x682B6C
/* transparent effects kept back until now (particles: it reaches asParticles::Cull,
 * 0x4615A0), one stack argument, ret 4; called before the shadows and at the end */
#define GAME_LEVEL_DRAW_EFFECTS1_CALL 0x445D6F
#define GAME_LEVEL_DRAW_EFFECTS2_CALL 0x446217
#define GAME_EFFECTS_DRAW_FN 0x465630
/* objects with see-through parts, put on a list by their draw function (0x442B20 from
 * 0x4415E0) and drawn after the moving objects; thiscall on a list in the caller's frame */
#define GAME_LEVEL_DRAW_LATE_OBJECTS_CALL 0x446096
#define GAME_LATE_OBJECTS_DRAW_FN 0x442B50
/* The weather's particle object (rain), a pointer; when set, cityLevel::draw_frame ends by calling its
 * virtual function +0x04 ("mov eax, [0x62770C] ... call [edx+4]", return address 0x446308;
 * the rain's draws come from there, through asParticles::Cull). */
/* The game's state for the session (what was chosen on the Races page): a pointer to it,
 * and in it the weather: 0 clear, 1 cloudy, 2 foggy, 3 raining. Found in cityLevel::Load
 * (0x443F30), which reads the pointer at its start and creates the rain when the field at
 * +0x58 is 3; the values were then logged in all four weathers. In our map:
 * session_state_ptr. mm2hook has the same address and field (cross-check). */
/* The game's textures: a singly linked list of its texture objects. Found in the object's
 * constructor (0x4AC8E0), which stores the list head from 0x684D38 at +0x28 and makes the
 * new object the head, and its destructor (0x4AC910), which unlinks through +0x28, frees
 * the string at +0x04 and releases the COM object at +0x14 with the message "m_Surface".
 * +0x2C leads to the same texture at lower detail. In our map: gfxTexture::list_head (the
 * class name is in the game's own messages). mm2hook has the same layout (cross-check). */
#define GAME_TEXTURE_LIST 0x684D38
#define GAME_TEXTURE_NAME 0x04
#define GAME_TEXTURE_SURFACE 0x14
#define GAME_TEXTURE_NEXT 0x28
#define GAME_TEXTURE_NEXT_LOD 0x2C
#define GAME_STATE_PTR 0x6276F8
#define GAME_STATE_WEATHER 0x58
/* More of the session state (module racesetup, research 90): the densities as floats 0..1
 * (traffic +0x08, pedestrians +0x0C, police +0x10) and the time of day (0 morning ... 3
 * night) just before the weather. Layout read in mm2hook (its dgStatePack: a cross-check,
 * names not taken); confirmed by dumps of the state on the Races page: police 1.0 -> 0
 * after the slider went down, time 1 -> 3 after two steps to night, weather 0 -> 3. */
#define GAME_STATE_TRAFFIC 0x08
#define GAME_STATE_TIME 0x54
#define GAME_WEATHER_PARTICLES_PTR 0x62770C
/* The sky: thiscall on the object at 0x628728, called from the function that then goes on
 * to the rooms; the first draw of a frame comes from it. */
#define GAME_SKY_DRAW_CALL 0x4454C1
#define GAME_SKY_DRAW_FN 0x464FB0
/* Level, room and object layout as cityLevel::draw_frame walks it: the level's table of rooms
 * (level +8), a room's list of objects (room +4; from the object at room +8 on they are
 * the ones that stand still), linked through object +0x10. */
#define GAME_LEVEL_ROOMS 0x08
#define GAME_ROOM_OBJECTS 0x04
#define GAME_ROOM_STANDING_OBJECTS 0x08
#define GAME_INSTANCE_NEXT 0x10
/* Virtual functions of an object that cityLevel::draw_frame calls: +0x08 visible (returns detail + 1),
 * +0x2C draw(detail), +0x30 its flat shadow, +0x38 its glow. */
#define GAME_INSTANCE_VT_DRAW 0x2C
#define GAME_INSTANCE_VT_SHADOW 0x30
#define GAME_INSTANCE_VT_GLOW 0x38
/* A game instance's model (research 100; our decompile of 0x4632C0, which adds a model: it
 * fills the next 0x20-byte entry of the table at 0x6316D8, keeps the model's name (a string
 * on the game's heap, from 0x4C8180) at 0x651760 + 4 x the count at 0x655764 and returns
 * the count after it): the instance's 16-bit model number at +0xA is that count, so its
 * name is the pointer at GAME_MODEL_NAMES + 4 x (number - 1). The layout of the instance
 * (+6 room, +8 flags, +0xA model) as mm2hook's lvlInstance has it (cross-check only). */
#define GAME_INSTANCE_FLAGS 0x8 /* (16 bits) */
/* Bit 0 of an instance's flags: the prop stands where it was placed (research 101; our
 * decompile of 0x442010, which the collision code calls when a prop that can be knocked over
 * is hit: it takes the instance out of its room, clears this bit and hands the drawing to a
 * moving copy made by 0x442780; a street lamp run over went from 0x02d3 to 0x82d2, its glow
 * no longer drawn; bit 15 is set by 0x469620 on what the player's car touched). mm2hook
 * calls 0x442010 dgBangerInstance::Impact (cross-check). */
#define GAME_INSTANCE_STANDING 0x1
#define GAME_PROP_KNOCKED 0x442010
#define GAME_INSTANCE_MODEL 0xA
#define GAME_MODEL_ADD 0x4632C0
#define GAME_MODEL_NAMES 0x651760
#define GAME_MODEL_COUNT 0x655764
#define GAME_MODEL_MAX 0x1000 /* (the name table's room: 0x651760 to the next known data; a number above it is not read) */
/* Draw functions (the +0x2C slot) of the object classes met so far; which class each is
 * was read off what it draws (module scene logs every class table it meets). */
#define GAME_DRAW_TRAFFIC_CAR_FN 0x552160
#define GAME_DRAW_PLAYER_CAR_FN 0x4CE040
/* The player's car, from its model's draw function 0x4CE040 (decompiled): the model holds
 * a pointer to the car's own object at +0x1C, and draws at the 3x4 placement at +0x1D4 of
 * that object (position in the last three numbers, +0x1F8). GAME_CAR_SEARCH is how much
 * of that object module warp searches for copies of the position; its real size is not known. */
#define GAME_CARMODEL_CAR 0x1C
#define GAME_CAR_PLACEMENT 0x1D4
#define GAME_CAR_SEARCH 0x1000
#define GAME_DRAW_PEDESTRIAN_FN 0x57B5F0   /* sets the world matrix, calls the skeleton draw 0x57B370 with "near" */
#define GAME_DRAW_PROP_FN 0x4415E0         /* props that can be knocked over; puts see-through ones on the late list */
#define GAME_DRAW_TRAFFIC_LIGHT_FN 0x53C960 /* its class sits next to the "REDGLOWDAY" light names (0x53C6F0) */
#define GAME_DRAW_FIXED_FN 0x467420        /* objects that never move */
#define GAME_DRAW_GIZMO_FN 0x579A00        /* moving scenery: next to the "ferry" and "giz_pcar" names */
#define GAME_DRAW_GIZMO_CAR_FN 0x579F30    /* more of it, right after the "giz_pcar%02d_l" loader (0x579BD0); seen in both cities */
/* Not all classes show up in a drive. A scan of the exe's read-only data for class tables
 * with the same shadow and glow functions as the ones met lists 26 tables; of their draw
 * functions these three are not among the above. 0x541680 was then met in a drive (moving,
 * San Francisco); it and 0x543BA0 sit among the rail vehicle code ("Unknown rail type",
 * "SHADOW"/"HLIGHT" loaders at 0x53F7E0 and 0x541A80: the cable cars and subways that
 * aiMap::Init creates). 0x578240 is next to the gizmo code and has not been seen. (Reported, not
 * established here: mm2hook lists it as the bridge's draw function, 0x579A00 as the ferry's.) */
#define GAME_DRAW_RAIL_VEHICLE_A_FN 0x541680
#define GAME_DRAW_RAIL_VEHICLE_B_FN 0x543BA0
#define GAME_DRAW_GIZMO_OTHER_FN 0x578240

/* Object detail by distance. The function at 0x443E50 (thiscall on the level object, one
 * argument 0..3, "ret 4") is a switch that writes four floats: 0x5C6660 (20, 30, 40, 70),
 * 0x5C665C (70, 90, 100, 130), 0x5C6658 (150, 175, 200, 200) and 0x5C571C (200, 250, 300,
 * 300). 0x5C6660, 0x5C665C and 0x5C6658 are read in one function (0x464A8C to 0x464ACE:
 * the choice between an object's versions), 0x5C571C at five places from 0x445DC8 to
 * 0x446163. Found by disassembling 0x443E50 and searching the exe for the four addresses
 * (research 67); the reference project mm2hook calls the function cityLevel::SetObjectDetail
 * and names the values no-draw, very low, low and medium thresholds, which fits. */
#define GAME_LOD_SET_FN 0x443E50
#define GAME_LOD_SET_PROLOGUE 6
#define GAME_LOD_MEDIUM_FROM 0x5C6660   /* full detail up to here */
#define GAME_LOD_LOW_FROM 0x5C665C
#define GAME_LOD_LOWEST_FROM 0x5C6658
#define GAME_LOD_NOTHING_FROM 0x5C571C

/* A car's light bar (research 72; our own decompiles of 0x4CEB90, the tail of the car
 * model's draw, of 0x4D6880, which draws the bar's glows, and of 0x59BA50, which gives a
 * lamp's strength as the camera sees it). The model holds at +0x18 a pointer to the car
 * (another object than the one at +0x1C with the placement); the car holds at +0xC8 a
 * pointer to its light bar, or none. The bar: a byte "has lamps", a byte "switched on",
 * at +4 the number of lamps, at +8 a pointer to the lamps (0x4C bytes each), from +0xC
 * each lamp's place in the car's own frame (three floats). A lamp: at +4 its place in the
 * world as of the last time it was drawn, at +0x10 the direction it points in (it turns),
 * at +0x1C its colour (three floats, 0..1), at +0x30 the exponent of its beam. The glow
 * the game draws is strength / distance squared times cos(angle to the camera) to that
 * exponent, less 0.05. The reference project mm2hook has the same layout under its own
 * names (vehSiren, ltLight). */
#define GAME_CARMODEL_OWNER 0x18
#define GAME_CAR_LIGHTBAR 0xC8
#define GAME_LIGHTBAR_HAS 0x0
#define GAME_LIGHTBAR_ON 0x1
#define GAME_LIGHTBAR_COUNT 0x4
#define GAME_LIGHTBAR_LAMPS 0x8
#define GAME_LIGHTBAR_PLACES 0xC
#define GAME_LAMP_SIZE 0x4C
#define GAME_LAMP_DIRECTION 0x10
#define GAME_LAMP_COLOUR 0x1C
#define GAME_LAMP_EXPONENT 0x30
/* The car's two headlights are lamps of the same kind (research 78; our decompile of
 * 0x4CED50, which the model's draw 0x4CEB90 calls with "siren on"): a pointer at model
 * +0xB0 to two lamps, their places in the car's frame from model +0xB4. With the siren
 * on, each frame the first is turned by [0x5CE820] * [0x5B2D24] (42.41) about the
 * upright and the second by [0x5CE820] * [0x5B2D20] (-42.41), through 0x4C03D0; with it
 * off both point along the car's -z. 0x5CE820 is taken to be the frame's seconds
 * (hypothesis from this use; the value read in play is in the night lights' log line). */
#define GAME_CARMODEL_HEADLAMPS 0xB0
#define GAME_SIREN_TURN_A 0x5B2D24
#define GAME_SIREN_TURN_B 0x5B2D20
#define GAME_FRAME_SECONDS 0x5CE820
#define GAME_LIGHTBAR_MAX 8

/* The game's root object (research 98): a static at 0x661738 (0x4016D0 loads it with "mov ecx,
 * 0x661738" at 0x401720 and calls 0x4A0C60, then 0x4A0C80 with 0 before reloading). Our
 * decompile: 0x4A0C60 returns the byte at +0x48, 0x4A0C80 sets it: the pause flag that stops
 * the simulation while the game goes on drawing (the pause menu sets it). mm2hook calls the
 * class asRoot and the functions IsPaused, SetPause (cross-check only). */
/* The lifting bridges (research 104; London's Thames bridges, San Francisco's too): one object
 * holds the bridges' pieces; its class table 0x5B6004 has in slot +4 the function 0x577FF0, which
 * for each piece (+0x18 how many, +0x20 the array, 0x11C apart, the place at +0x88) picks a
 * version by distance from the camera and draws it through prop_draw 0x4415E0. The game's root
 * list 0x4A1450 calls it after the city's frame, when fog is off again (the trace: fog=0, the
 * draw-site dump of run ldnfog2: the halves' draws under 0x5780BC), and not while the game is
 * paused. Found by those runs; the table by searching the exe for the function's address. */
#define GAME_BRIDGES_VT 0x5B6004
#define GAME_BRIDGES_VT_DRAW 4
#define GAME_BRIDGES_DRAW_FN 0x577FF0
/* The ships on the Thames (research 104): the same pattern, class table 0x5B61F8, slot +4 the
 * function 0x579820 (each ship's place through its own slot +0xC, a version by distance, then
 * prop_draw through 0x579540); fog off as well, but drawn while paused. Found by the draw-site
 * dump of run ldnday (the ships' draws under 0x5798F5) and searching the exe for 0x579820. */
#define GAME_SHIPS_VT 0x5B61F8
#define GAME_SHIPS_DRAW_FN 0x579820
#define GAME_ROOT 0x661738
#define GAME_ROOT_USE 0x401720
#define GAME_ROOT_PAUSED (GAME_ROOT + 0x48)

/* The wheels (research 111: a parked police car's wheels drawn as sheets). A wheel's matrix
 * is at its +0x24 (0x4D34E0, the wheel's update, builds it there; the class table holding
 * 0x4D43C0, which returns "vehWheel", has 0x4D34E0 at 0x5B2DD4). */
/* GAME_CARMODEL_DRAW (our map: vehCarModel::Draw, 0x4CE040, thiscall, one argument: ret 4)
 * draws a car's four wheels with the matrices of the wheels inside the car's physics object:
 * the object at +0x1C of the drawn car, the wheels at +0x4B8, +0x724, +0x990, +0xBFC of it, each
 * wheel's matrix at its +0x24 (Ghidra: it passes +0x4DC, +0x748, +0x9B4, +0xC20 to 0x4CE840,
 * which copies twelve floats into the world matrix). The physics object's class table is
 * 0x5B2C74: its slot +0x2C (0x5B2CA0) holds 0x4CCF10, which returns "vehCarSim", and the
 * constructor 0x4CB660 writes 0x5B2C74 as the object's first word. The wheel's class table is
 * 0x5B2DCC (its +0x2C, 0x5B2DF8, holds 0x4D43C0: "vehWheel"). */
#define GAME_CARMODEL_DRAW 0x4CE040
#define GAME_CARMODEL_SIM 0x1C
#define GAME_CARSIM_WHEEL0 0x4B8   /* the car's physics' four wheels (the draw reads their matrices at +0x24) */
#define GAME_CARSIM_WHEEL1 0x724
#define GAME_CARSIM_WHEEL2 0x990
#define GAME_CARSIM_WHEEL3 0xBFC
#define GAME_CARSIM_VTABLE 0x5B2C74
#define GAME_WHEEL_VTABLE 0x5B2DCC
#define GAME_WHEEL_MATRIX 0x24

#endif
