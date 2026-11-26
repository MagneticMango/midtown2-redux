/* The plain part of module music's experimental stream clone (research 81, [music]
 * TestClone): a cursor of its own over one buffer that holds a whole music file of the
 * game. No Windows or COM here, so that tests/host/test_musicstream.c checks it anywhere.
 *
 * Why a clone at all: Wine's DirectMusic keeps an IStream::Clone of the file at every
 * sample of an instrument collection and reads the sample from it later. The game's own
 * file stream answers Clone with E_NOTIMPL, so under Wine every collection, and every band
 * that names one, fails to load. */
#ifndef MM2FIX_MUSICSTREAM_H
#define MM2FIX_MUSICSTREAM_H

#include <stdint.h>
#include <string.h>

enum { MUSIC_SEEK_SET = 0, MUSIC_SEEK_CUR = 1, MUSIC_SEEK_END = 2 }; /* as STREAM_SEEK_... */

/* Move `*pos` as IStream::Seek does: beyond the end is allowed, before the start is not.
 * Returns 1, or 0 (and leaves `*pos` alone) for a place before the start or an unknown
 * origin. */
static inline int clone_seek(uint64_t *pos, uint32_t size, int64_t move, int origin)
{
    int64_t base;
    if (origin == MUSIC_SEEK_SET) base = 0;
    else if (origin == MUSIC_SEEK_CUR) base = (int64_t)*pos;
    else if (origin == MUSIC_SEEK_END) base = size;
    else return 0;
    if (base + move < 0) return 0;
    *pos = (uint64_t)(base + move);
    return 1;
}

/* Copy up to `n` bytes from `*pos` on; returns how many (fewer at the end, none beyond
 * it) and moves `*pos` past them. */
static inline uint32_t clone_read(const unsigned char *data, uint32_t size, uint64_t *pos, void *dst, uint32_t n)
{
    uint32_t left;
    if (*pos >= size) return 0;
    left = size - (uint32_t)*pos;
    if (n > left) n = left;
    memcpy(dst, data + *pos, n);
    *pos += n;
    return n;
}

#endif
