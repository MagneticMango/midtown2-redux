/* Part of vkr_vk.c (included there, shares its state): textures, their memory, and what
 * the graphics card may still use. (Their uploads, flush_uploads, stay in vkr_vk.c: the
 * parts keep the functions in their old order, so the DLL is the same as before the split.) */

/* Things the GPU may still be using. Each frame slot has a list, emptied when the slot comes
 * round again and its previous frame has finished; by then every frame that could refer
 * to the things has finished too. What is retired between frames waits in the extra list
 * WAITING and joins the next frame's slot. */
#define WAITING SLOTS
static texture *g_garbage[SLOTS + 1]; static int g_ngarbage[SLOTS + 1], g_cap_garbage[SLOTS + 1];
/* Texture contents waiting to be copied to their images; done at the start of the next
 * frame's commands, through that frame slot's staging buffer. */
typedef struct { uint8_t *pixels; VkDeviceSize total; VkImage img; uint32_t mips; int fresh; VkBufferImageCopy regions[16]; } upload;
static upload *g_uploads; static int g_nuploads, g_cap_uploads;
static buffer g_up_stage[SLOTS];

static void retire(int s, const texture *tex)
{
    if (g_ngarbage[s] == g_cap_garbage[s]) {
        int n = g_cap_garbage[s] ? g_cap_garbage[s] * 2 : 64;
        texture *q = realloc(g_garbage[s], (size_t)n * sizeof(*q));
        if (!q) return; /* leak rather than free something in use */
        g_garbage[s] = q; g_cap_garbage[s] = n;
    }
    g_garbage[s][g_ngarbage[s]++] = *tex;
}

/* Called for a slot once its fence has been waited for. */
static void collect_garbage(int s)
{
    int i;
    for (i = 0; i < g_ngarbage[s]; i++) {
        texture *t = &g_garbage[s][i];
        vkFreeDescriptorSets(g_dev, g_pool, 4, t->set);
        vkDestroyImageView(g_dev, t->view, NULL);
        vkDestroyImage(g_dev, t->img, NULL);
        if (t->mem) vkFreeMemory(g_dev, t->mem, NULL);
        else if (t->shared) texmem_give(&g_texmem, &t->piece); /* its piece of a shared block: free for the next texture */
    }
    g_ngarbage[s] = 0;
}

/* Never waits for the GPU and, for a texture of unchanged size, creates nothing: the new
 * pixels are copied into the existing image with the next frame's commands. Frames
 * already on their way still see the old pixels, because the copy comes after them. */
uint32_t vkr_texture_set(uint32_t handle, int w, int h, const uint8_t *rgba)
{
    texture *slot;
    upload *u;
    uint32_t mips = 1, level, i;
    uint8_t *dst;
    VkDeviceSize total = 0, off = 0;
    int lw, lh;
    if (!g_started || w <= 0 || h <= 0) return 0;
    if (!handle) {
        for (handle = 1; handle < MAX_TEXTURES && g_tex[handle].used; handle++) {}
        if (handle == MAX_TEXTURES) { static int said; if (said < 5) { said++; LOG("vkr: all %d texture slots taken: a new texture is drawn white", MAX_TEXTURES); } return 0; }
    }
    if (g_nuploads == g_cap_uploads) {
        int n = g_cap_uploads ? g_cap_uploads * 2 : 64;
        upload *q = realloc(g_uploads, (size_t)n * sizeof(*q));
        if (!q) return 0;
        g_uploads = q; g_cap_uploads = n;
    }
    u = &g_uploads[g_nuploads];
    memset(u, 0, sizeof(*u));
    for (lw = w, lh = h; lw > 1 || lh > 1; lw = lw > 1 ? lw / 2 : 1, lh = lh > 1 ? lh / 2 : 1) mips++;
    if (mips > 16) mips = 16;
    for (level = 0, lw = w, lh = h; level < mips; level++, lw = lw > 1 ? lw / 2 : 1, lh = lh > 1 ? lh / 2 : 1) total += (VkDeviceSize)lw * lh * 4;
    dst = malloc((size_t)total);
    if (!dst) return 0;
    memcpy(dst, rgba, (size_t)w * h * 4);
    /* smaller levels: average 2x2 blocks of the level above */
    for (level = 0, lw = w, lh = h; level < mips; level++) {
        int nw = lw > 1 ? lw / 2 : 1, nh = lh > 1 ? lh / 2 : 1, x, y, c;
        const uint8_t *src = dst + off;
        u->regions[level] = (VkBufferImageCopy){ .bufferOffset = off, .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1 }, .imageExtent = { lw, lh, 1 } };
        off += (VkDeviceSize)lw * lh * 4;
        if (level + 1 < mips) {
            uint8_t *out = dst + off;
            for (y = 0; y < nh; y++)
                for (x = 0; x < nw; x++) {
                    int x0 = x * lw / nw, y0 = y * lh / nh, x1 = x0 + (lw > 1), y1 = y0 + (lh > 1);
                    for (c = 0; c < 4; c++)
                        out[(y * nw + x) * 4 + c] = (uint8_t)((src[(y0 * lw + x0) * 4 + c] + src[(y0 * lw + x1) * 4 + c] +
                                                              src[(y1 * lw + x0) * 4 + c] + src[(y1 * lw + x1) * 4 + c] + 2) / 4);
                }
        }
        lw = nw; lh = nh;
    }
    slot = &g_tex[handle];
    if (!slot->used || slot->w != w || slot->h != h) {
        texture t;
        VkDescriptorSetAllocateInfo dai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = g_pool, .descriptorSetCount = 4 };
        VkDescriptorSetLayout layouts[4] = { g_set1_layout, g_set1_layout, g_set1_layout, g_set1_layout };
        memset(&t, 0, sizeof(t));
        dai.pSetLayouts = layouts;
        if (g_test_refuse && w == 64 && h == 64) { g_img_fail = "refused on purpose (TestRefuse)"; g_img_res = 0; }
        if ((g_test_refuse && w == 64 && h == 64) || !make_image_in(&t.img, NULL, &t.view, w, h, mips, VK_SAMPLE_COUNT_1_BIT, VK_FORMAT_R8G8B8A8_UNORM,
                           VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT, &t.piece)) {
            static int said;
            if (said < 20) { said++; LOG("vkr: could not create a texture (%dx%d, %u levels): %s (result %d); texture memory %u blocks, %u KB reserved, %u KB in use; it is drawn white", w, h, mips, g_img_fail, g_img_res,
                (unsigned)g_texmem.nblocks, (unsigned)(g_texmem.reserved >> 10), (unsigned)(g_texmem.in_use >> 10)); }
            free(dst);
            return 0;
        }
        t.shared = 1;
        if (vkAllocateDescriptorSets(g_dev, &dai, t.set) != VK_SUCCESS) { /* (the image and its piece of memory go back) */
            { static int said; if (said < 20) { said++; LOG("vkr: no descriptor sets for a texture (%dx%d): it is drawn white", w, h); } }
            vkDestroyImageView(g_dev, t.view, NULL); vkDestroyImage(g_dev, t.img, NULL); texmem_give(&g_texmem, &t.piece);
            free(dst);
            return 0;
        }
        for (i = 0; i < 4; i++) {
            VkDescriptorImageInfo ii = { g_samplers[i], t.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
            VkWriteDescriptorSet wr = { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = t.set[i], .dstBinding = 0,
                .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii };
            vkUpdateDescriptorSets(g_dev, 1, &wr, 0, NULL);
            if (g_neutral) { /* until told otherwise: no detail */
                VkDescriptorImageInfo ni = { g_samplers[i], g_tex[g_neutral].view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
                VkWriteDescriptorSet wn = { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = t.set[i], .dstBinding = 1,
                    .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ni };
                vkUpdateDescriptorSets(g_dev, 1, &wn, 0, NULL);
            }
        }
        t.used = 1; t.w = w; t.h = h; t.born = g_serial;
        if (slot->used) retire(WAITING, slot); /* other size: the old image may still be on its way to the screen */
        *slot = t;
        u->fresh = 1;
    }
    u->pixels = dst;
    u->total = total;
    u->img = slot->img;
    u->mips = mips;
    g_nuploads++;
    return handle;
}

static void write_maps(texture *t, const texture *maps)
{
    int i;
    for (i = 0; i < 4; i++) {
        VkDescriptorImageInfo ni = { g_samplers[i], maps->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
        VkWriteDescriptorSet wn = { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = t->set[i], .dstBinding = 1,
            .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ni };
        vkUpdateDescriptorSets(g_dev, 1, &wn, 0, NULL);
    }
}

int vkr_texture_maps(uint32_t handle, uint32_t maps)
{
    if (!g_started || handle == 0 || handle >= MAX_TEXTURES || !g_tex[handle].used) return 0;
    if (!maps) maps = g_neutral;
    if (maps >= MAX_TEXTURES || !g_tex[maps].used) return 0;
    if (g_tex[handle].born != g_serial) return 0; /* a frame on its way to the screen may be using its sets: they are left alone */
    write_maps(&g_tex[handle], &g_tex[maps]);
    return 1;
}

void vkr_texture_free(uint32_t handle)
{
    if (!g_started || handle == 0 || handle >= MAX_TEXTURES || !g_tex[handle].used) return;
    retire(WAITING, &g_tex[handle]);
    memset(&g_tex[handle], 0, sizeof(g_tex[handle]));
}
