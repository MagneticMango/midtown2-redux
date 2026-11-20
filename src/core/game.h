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

#endif
