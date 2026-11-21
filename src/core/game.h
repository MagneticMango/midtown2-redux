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

#endif
