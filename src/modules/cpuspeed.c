/* cpuspeed: the game's processor speed measurement can loop forever at start.
 *
 * Before anything else WinMain calls a function (0x4C9470) that measures the processor's
 * clock rate: time-stamp counter ticks across Sleep(100), divided by timeGetTime
 * milliseconds. It repeats until three measurements in a row agree within 5 MHz. With a
 * millisecond clock one measurement is only good to about 1 %, which is 30 MHz or more on
 * a processor of today, so agreement is a matter of luck and never comes while the
 * machine is busy: no window, the log ends after "VTUNE 3.0 not detected" (research
 * findings 20 and 44).
 *
 * The call is replaced by one measurement against the high-resolution counter. */
#include "../core/mm2fix.h"
#include "../core/game.h"

static unsigned long long tsc(void)
{
    unsigned int lo, hi;
    __asm__ volatile ("rdtsc" : "=a"(lo), "=d"(hi));
    return ((unsigned long long)hi << 32) | lo;
}

static int __cdecl measure_mhz(void)
{
    LARGE_INTEGER f, t0, t1;
    unsigned long long c0, c1;
    double us;
    int mhz;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t0); c0 = tsc();
    Sleep(50);
    QueryPerformanceCounter(&t1); c1 = tsc();
    us = (double)(t1.QuadPart - t0.QuadPart) * 1e6 / (double)f.QuadPart;
    mhz = us > 0 ? (int)((double)(c1 - c0) / us + 0.5) : 1000;
    log_printf("cpuspeed: %d MHz, measured once", mhz);
    return mhz;
}

static void init(void)
{
    BYTE *site = (BYTE *)GAME_CPUSPEED_CALL_ADDR;
    static const BYTE expect[5] = { 0xE8, 0x63, 0x82, 0x0C, 0x00 }; /* call 0x4C9470 */
    BYTE call[5] = { 0xE8 };
    LONG rel = (LONG)((BYTE *)measure_mhz - (site + 5));
    if (memcmp(site, expect, sizeof(expect))) { log_printf("cpuspeed: unexpected bytes at %p, not patched", site); return; }
    memcpy(call + 1, &rel, 4);
    if (patch_bytes(site, call, sizeof(call))) log_printf("cpuspeed: measurement at %p replaced", site);
}

const mm2_module mod_cpuspeed = { "cpuspeed", 1, init, NULL };
