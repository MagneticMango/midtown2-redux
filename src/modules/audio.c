/* audio: sound goes to the system's default output.
 *
 * The game picks a DirectSound device by its own rating of everything it finds. On a
 * machine with several outputs it can land on one nobody listens to (seen: a 5.1 sink
 * while the default was the stereo one; the owner heard nothing). [audio] DefaultDevice=1
 * makes it open the system default instead. The device shown in Options > Audio is
 * still the game's own choice and no longer says where the sound goes.
 *
 * Tried and dropped: making the DirectMusic set-up (0x516050) fail at once under Wine,
 * to stop the "Play Music" switch from freezing. The game logs the failure and then
 * crashes in its music code (0x517A0C), so that is no workaround. */
#include "../core/mm2fix.h"
#include "../core/game.h"
#include <stdio.h>
#include <string.h>


/* ---- Wine: the MIDI driver unload that never returns ----
 * Any first use of winmm's MIDI functions (here: DirectMusic listing its ports) makes
 * winmm load its low-level driver from mmdevapi.dll. When that driver reports no aux or
 * MIDI devices at all, winmm closes it again, and mmdevapi's DriverProc(DRV_FREE) waits
 * for its MIDI notification thread, which does not end (Wine 11.0, winepulse, no MIDI
 * devices; stack: MMDRV_Install -> CloseDriver -> DRIVER_RemoveFromList -> DriverProc ->
 * wait). The game freezes: at race load with music on, or when music is switched on.
 * winmm finds DriverProc through mmdevapi's export table, so we point that export at a
 * wrapper that answers DRV_FREE itself. One idle thread stays behind. */
static LRESULT (WINAPI *real_DriverProc)(DWORD_PTR, HANDLE, UINT, LPARAM, LPARAM);

static LRESULT WINAPI my_DriverProc(DWORD_PTR id, HANDLE drv, UINT msg, LPARAM p1, LPARAM p2)
{
    if (msg == 0x0006 /* DRV_FREE */) {
        log_printf("audio: Wine: skipped the MIDI driver unload that hangs");
        return 1;
    }
    return real_DriverProc(id, drv, msg, p1, p2);
}

static void wine_midi_unload_fix(void)
{
    HMODULE mod = LoadLibraryA("mmdevapi.dll");
    BYTE *base = (BYTE *)mod;
    IMAGE_NT_HEADERS *nt;
    IMAGE_EXPORT_DIRECTORY *exp;
    DWORD *names, *funcs, i;
    WORD *ords;
    if (!mod) return;
    nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    if (!nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress) return;
    exp = (IMAGE_EXPORT_DIRECTORY *)(base + nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress);
    names = (DWORD *)(base + exp->AddressOfNames);
    funcs = (DWORD *)(base + exp->AddressOfFunctions);
    ords = (WORD *)(base + exp->AddressOfNameOrdinals);
    for (i = 0; i < exp->NumberOfNames; i++) {
        if (strcmp((const char *)(base + names[i]), "DriverProc") == 0) {
            DWORD rva = (DWORD)((BYTE *)my_DriverProc - base); /* 32-bit: wraps to the right address */
            *(void **)&real_DriverProc = base + funcs[ords[i]];
            patch_bytes(&funcs[ords[i]], &rva, sizeof(rva));
            if (GetProcAddress(mod, "DriverProc") == (FARPROC)my_DriverProc)
                log_printf("audio: Wine: guarding the MIDI driver unload");
            else
                log_printf("audio: Wine: could not redirect mmdevapi's DriverProc");
            return;
        }
    }
}

/* ---- Wine: let its DirectMusic synthesizer use the game's sound buffer ----
 * The game gives DirectMusic one of its own DirectSound buffers to play into. Wine's
 * synthesizer needs position notifications on that buffer ("Failed to query
 * IDirectSoundNotify iface") and renders nothing without them; Windows does not need
 * them. Under Wine we add the capability to every secondary buffer the game creates. */
static int g_wine;
static HRESULT (WINAPI *real_DirectSoundCreate)(const GUID *, void **, void *);
static HRESULT (WINAPI *real_CreateSoundBuffer)(void *, const void *, void **, void *);

typedef struct { DWORD size, flags, bytes, reserved; void *format; } ds_buffer_desc; /* start of DSBUFFERDESC */

static HRESULT WINAPI my_CreateSoundBuffer(void *ds, const void *desc, void **out, void *outer)
{
    const ds_buffer_desc *d = desc;
    if (d && d->size >= sizeof(ds_buffer_desc) && d->size <= 64 && !(d->flags & 0x1 /* primary */) && !(d->flags & 0x100)) {
        BYTE copy[64];
        HRESULT hr;
        memcpy(copy, d, d->size);
        ((ds_buffer_desc *)copy)->flags |= 0x100; /* DSBCAPS_CTRLPOSITIONNOTIFY */
        hr = real_CreateSoundBuffer(ds, copy, out, outer);
        if (SUCCEEDED(hr)) return hr;
    }
    return real_CreateSoundBuffer(ds, desc, out, outer);
}

static HRESULT WINAPI my_DirectSoundCreate(const GUID *device, void **out, void *outer)
{
    if (device) log_printf("audio: game asked for a specific sound device, opening the default one instead");
    {
        HRESULT hr = real_DirectSoundCreate(NULL, out, outer);
        if (SUCCEEDED(hr) && g_wine && out && *out) {
            void *prev = patch_vtable(*(void ***)*out, 3 /* IDirectSound::CreateSoundBuffer */, my_CreateSoundBuffer);
            if (prev) *(void **)&real_CreateSoundBuffer = prev;
        }
        return hr;
    }
}

static void init(void)
{
    g_wine = GetProcAddress(GetModuleHandleA("ntdll.dll"), "wine_get_version") != NULL && cfg_int("wine", "SynthBufferFix", 1);
    if (GetProcAddress(GetModuleHandleA("ntdll.dll"), "wine_get_version") && cfg_int("wine", "MidiUnloadFix", 1))
        wine_midi_unload_fix();
    if (cfg_int("audio", "DefaultDevice", 1)) {
        void **slot = (void **)GAME_IAT_DIRECTSOUNDCREATE;
        void *mine = (void *)my_DirectSoundCreate;
        *(void **)&real_DirectSoundCreate = *slot;
        patch_bytes(slot, &mine, sizeof(mine));
    }
}

const mm2_module mod_audio = { "audio", 1, init, NULL };
