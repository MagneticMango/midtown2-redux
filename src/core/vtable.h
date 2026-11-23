/* The record of vtable hooks (vtable.c). Plain C: also built for the host by the tests. */
#ifndef MM2FIX_VTABLE_H
#define MM2FIX_VTABLE_H

#define VHOOK_MAX 512
enum { VHOOK_INSTALLED = 1, VHOOK_ALREADY = 0, VHOOK_FULL = -1, VHOOK_FAILED = -2 };

/* Puts `replacement` into `*slot` unless this replacement is already there. What the slot
 * held goes to `*original` (if wanted) BEFORE the slot is changed: another thread may call
 * through the slot the moment it is written, and the replacement then needs its way on.
 * `write` changes the slot (the memory may be read-only); 0 = it could not.
 * Not locked: the caller serialises (core/main.c). */
int vhook_install(void **slot, void *replacement, void **original, int (*write)(void **slot, void *value));
int vhook_count(void);

#endif
