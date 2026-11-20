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

static HRESULT (WINAPI *real_DirectSoundCreate)(const GUID *, void **, void *);

static HRESULT WINAPI my_DirectSoundCreate(const GUID *device, void **out, void *outer)
{
    if (device) log_printf("audio: game asked for a specific sound device, opening the default one instead");
    return real_DirectSoundCreate(NULL, out, outer);
}

static void init(void)
{
    if (cfg_int("audio", "DefaultDevice", 1)) {
        void **slot = (void **)GAME_IAT_DIRECTSOUNDCREATE;
        void *mine = (void *)my_DirectSoundCreate;
        *(void **)&real_DirectSoundCreate = *slot;
        patch_bytes(slot, &mine, sizeof(mine));
    }
}

const mm2_module mod_audio = { "audio", 1, init, NULL };
