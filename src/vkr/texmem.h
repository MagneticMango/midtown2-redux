/* Bookkeeping for the textures' graphics memory: pieces of large shared blocks, taken
 * and given back. Plain C, no Vulkan: the backend allocates the blocks themselves and
 * binds images at the places this hands out (tests/host/test_texmem.c). */
#ifndef VKR_TEXMEM_H
#define VKR_TEXMEM_H
#include <stdint.h>

#define TEXMEM_BLOCKS 256
typedef struct { int block; uint64_t off, size; } texmem_piece;
typedef struct { uint64_t off, size; } texmem_range;
typedef struct {
    struct { uint64_t size; uint32_t type; texmem_range *free; int nfree, cap; } block[TEXMEM_BLOCKS];
    int nblocks;
    uint64_t reserved, in_use;
} texmem;

/* A piece of `size` at a multiple of `align` out of a block whose memory type is among `type_bits`. 0: none has room. */
int texmem_take(texmem *m, uint64_t size, uint64_t align, uint32_t type_bits, texmem_piece *out);
/* A new, empty block of `size` and memory type `type`: its number, or -1 (table full, no memory). */
int texmem_add_block(texmem *m, uint64_t size, uint32_t type);
/* Gives a piece back; neighbouring free pieces grow together. */
void texmem_give(texmem *m, const texmem_piece *p);

#endif
