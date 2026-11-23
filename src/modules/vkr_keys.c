/* vkr_keys: while the settings menu (F9) is open, the keys it is worked with do not reach
 * the game (research 64: the arrows chose a line and drove the car at the same time).
 *
 * The game reads the keyboard through DirectInput as a table of 256 keys
 * (IDirectInputDevice::GetDeviceState with a buffer of 256 bytes). Our replacement lets
 * the real call fill the table and then has the menu take its keys out (menu_take_keys),
 * only while the game has the keyboard. The menu itself reads its keys from Windows
 * directly, so it still sees them. */
#include "../core/mm2fix.h"
#include "vkr_menu.h"
#include <dinput.h>
#include <stddef.h>
#include <string.h>

static HRESULT (WINAPI *real_DirectInputCreateA)(HINSTANCE, DWORD, IDirectInputA **, IUnknown *);
static HRESULT (WINAPI *real_CreateDevice)(IDirectInputA *, REFGUID, IDirectInputDeviceA **, IUnknown *);
static HRESULT (WINAPI *real_GetDeviceState)(IDirectInputDeviceA *, DWORD, void *);

static HRESULT WINAPI my_GetDeviceState(IDirectInputDeviceA *dev, DWORD size, void *data)
{
    static LONG said, said_taken;
    HRESULT hr = real_GetDeviceState(dev, size, data);
    if (size != 256 || !data || FAILED(hr)) return hr; /* (mouse and joystick states have other sizes) */
    if (!InterlockedExchange(&said, 1)) log_printf("vkr: keys: the game reads the keyboard as a table through DirectInput; the menu's keys are kept from it while the menu is open");
    if (menu_open() && game_has_focus() && menu_take_keys(data, size) && !InterlockedExchange(&said_taken, 1))
        log_printf("vkr: keys: a key of the menu was held back from the game");
    return hr;
}

static HRESULT WINAPI my_CreateDevice(IDirectInputA *di, REFGUID guid, IDirectInputDeviceA **out, IUnknown *outer)
{
    HRESULT hr = real_CreateDevice(di, guid, out, outer);
    /* the system keyboard only: another kind of device may have a vtable of its own, and one
     * "original" serves one vtable */
    static const GUID keyboard = { 0x6F1D2B61, 0xD5A0, 0x11CF, { 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } };
    if (SUCCEEDED(hr) && out && *out && guid && memcmp(guid, &keyboard, sizeof(GUID)) == 0)
        hook_vtable(com_vtable(*out), (int)(offsetof(IDirectInputDeviceAVtbl, GetDeviceState) / sizeof(void *)), my_GetDeviceState, &real_GetDeviceState);
    return hr;
}

static HRESULT WINAPI my_DirectInputCreateA(HINSTANCE inst, DWORD version, IDirectInputA **out, IUnknown *outer)
{
    HRESULT hr = real_DirectInputCreateA(inst, version, out, outer);
    if (SUCCEEDED(hr) && out && *out)
        hook_vtable(com_vtable(*out), (int)(offsetof(IDirectInputAVtbl, CreateDevice) / sizeof(void *)), my_CreateDevice, &real_CreateDevice);
    return hr;
}

void vkr_keys_init(void)
{
    if (!cfg_int("vkr", "MenuTakesKeys", 1)) { log_printf("vkr: keys: the menu's keys also reach the game (MenuTakesKeys=0)"); return; }
    *(void **)&real_DirectInputCreateA = patch_import("DINPUT.dll", "DirectInputCreateA", my_DirectInputCreateA);
    if (!real_DirectInputCreateA) log_printf("vkr: keys: DirectInputCreateA import not found: the menu's keys also reach the game");
}
