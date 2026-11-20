/* mm2fix: fixes for Midtown Madness 2 (build 3393), loaded into the game process.
 *
 * The core gives modules a log, a config file, memory patch helpers and a few known game
 * addresses. Every fix or diagnostic is a module: one file in src/modules, one entry in
 * the table in core/main.c, one switch in mm2fix.ini. */
#ifndef MM2FIX_H
#define MM2FIX_H

#include <windows.h>

/* ---- log: mm2fix.log next to the game exe ---- */
void log_open(void);
void log_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* ---- config: mm2fix.ini next to the game exe, [section] key=value ---- */
int cfg_int(const char *section, const char *key, int fallback);
const char *game_dir(void); /* with trailing backslash */

/* ---- patching the game's memory ---- */
BOOL patch_bytes(void *addr, const void *bytes, size_t len);
/* Replace an import of the game exe; returns the previous function or NULL. */
void *patch_import(const char *dll, const char *func, void *replacement);
/* Replace one slot of a COM vtable; returns the previous function. */
void *patch_vtable(void **vtable, int index, void *replacement);

/* Describe an address as "module+offset" for logs. */
const char *describe_addr(const void *addr, char *buf, size_t len);

/* ---- modules ---- */
typedef struct mm2_module {
    const char *name;        /* also the [section] name in mm2fix.ini */
    int enabled_by_default;
    void (*init)(void);      /* called once at load, before the game's entry point */
    void (*tick)(void);      /* optional: called from the watcher thread every 50 ms */
} mm2_module;

extern const mm2_module mod_crashlog, mod_gamelog, mod_d3dtrace, mod_zbuffer;

#endif
