/* Part of vkr_vk.c (included by vkr_vk_post.inc, shares its state): the camera effects among
 * the enhanced options (research 87). They run in the enhanced options' chain after the scene
 * was composed and, if that is on, smoothed: depth of field and motion blur each from one
 * picture into the other of a pair (the composed one and a scratch picture of the same
 * shape); the bloom chain (halvings of the picture and back up, bloom.frag), one of whose
 * small levels automatic exposure reads back for the processor's light meter; then the final
 * pass (post.frag, FINAL) lays a share of the bloom over the picture and adds the lens:
 * colour fringes towards the edges, vignette, film grain. Each runs only while its option is
 * on. Values in the frame data: frame_ubo.enh (vkr_vk.c). */
#include "camfx.h"
#include "bloom_frag.h"
#include "bloom_up_frag.h"
#include "mblur_frag.h"
#include "mblur_ms_frag.h"
#include "dof_frag.h"
#include "dof_ms_frag.h"

static VkImage g_scr; static VkDeviceMemory g_scr_mem; static VkImageView g_scr_view; /* the scratch picture */
static VkFramebuffer g_scr_fb; static VkDescriptorSet g_scr_set;
static int g_cam_primed; /* the chain's pictures have been written once (their layout), since they were made */
static int g_vel_ready;  /* the motion target has been written once: the final pass names it (its test view) */
static unsigned g_enh_drawn; /* VKR_ENH_... of the last frame */
unsigned vkr_enhanced_drawn(void) { return g_enh_drawn; }
/* The bloom chain: level i is the picture halved i + 1 times (bd), and on the way back up
 * the sum of it and everything smaller (bu; the smallest level has none). Set i names bd[i]
 * (binding 0) and the level below on the way up (binding 1). */
static VkImage g_bd[CAMFX_LEVELS], g_bu[CAMFX_LEVELS]; static VkDeviceMemory g_bd_mem[CAMFX_LEVELS], g_bu_mem[CAMFX_LEVELS];
static VkImageView g_bd_view[CAMFX_LEVELS], g_bu_view[CAMFX_LEVELS]; static VkFramebuffer g_bd_fb[CAMFX_LEVELS], g_bu_fb[CAMFX_LEVELS];
static VkDescriptorSet g_bd_set[CAMFX_LEVELS];
static int g_nb, g_bw[CAMFX_LEVELS], g_bh[CAMFX_LEVELS];
static VkPipeline g_bdown_pipe, g_bup_pipe, g_mblur_pipe, g_dof_pipe;

static int cam_shaders(void)
{
    VkShaderModuleCreateInfo m = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
    int ms = g_samples != VK_SAMPLE_COUNT_1_BIT; /* (the shaders that read the scene's depth: its first sample) */
    m.codeSize = ms ? sizeof(mblur_ms_frag) : sizeof(mblur_frag); m.pCode = ms ? mblur_ms_frag : mblur_frag;
    CHECK(vkCreateShaderModule(g_dev, &m, NULL, &g_mblur_fs));
    m.codeSize = ms ? sizeof(dof_ms_frag) : sizeof(dof_frag); m.pCode = ms ? dof_ms_frag : dof_frag;
    CHECK(vkCreateShaderModule(g_dev, &m, NULL, &g_dof_fs));
    m.codeSize = sizeof(bloom_frag); m.pCode = bloom_frag;
    CHECK(vkCreateShaderModule(g_dev, &m, NULL, &g_bdown_fs));
    m.codeSize = sizeof(bloom_up_frag); m.pCode = bloom_up_frag;
    CHECK(vkCreateShaderModule(g_dev, &m, NULL, &g_bup_fs));
    return 1;
}

static float cam_meter_read(int slot, float strength); /* (automatic exposure, below) */

/* What the camera effects need of the chain this frame. */
static int cam_wanted(const vkr_frame *f)
{
    return f->lens > 0.0f || f->bloom > 0.0f || f->auto_exposure > 0.0f || f->dof > 0.0f || (f->motion_blur > 0.0f && f->motion && g_motion_drawn);
}

/* One picture of the bloom chain and its pass. */
static int cam_level(VkImage *img, VkDeviceMemory *mem, VkImageView *view, VkFramebuffer *fb, int w, int h)
{
    VkFramebufferCreateInfo fi = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = g_refl_pass, .attachmentCount = 1,
        .pAttachments = view, .width = (uint32_t)w, .height = (uint32_t)h, .layers = 1 };
    if (!make_image(img, mem, view, (uint32_t)w, (uint32_t)h, 1, VK_SAMPLE_COUNT_1_BIT, HDR_FORMAT,
                    VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, VK_IMAGE_ASPECT_COLOR_BIT)) return 0;
    CHECK(vkCreateFramebuffer(g_dev, &fi, NULL, fb));
    return 1;
}

/* The pictures that go with the window's size (from enh_images, before the chain's own
 * pictures, whose sets name the bloom's result). */
static int cam_images(void)
{
    VkDescriptorSetAllocateInfo dai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = g_pool, .descriptorSetCount = 1, .pSetLayouts = &g_set1_layout };
    int i;
    g_cam_primed = 0; g_vel_ready = 0;
    g_nb = camfx_levels((int)g_extent.width, (int)g_extent.height, g_bw, g_bh);
    for (i = 0; i < g_nb; i++)
        if (!cam_level(&g_bd[i], &g_bd_mem[i], &g_bd_view[i], &g_bd_fb[i], g_bw[i], g_bh[i]) ||
            (i < g_nb - 1 && !cam_level(&g_bu[i], &g_bu_mem[i], &g_bu_view[i], &g_bu_fb[i], g_bw[i], g_bh[i]))) return 0;
    for (i = 0; i < g_nb; i++) {
        VkDescriptorImageInfo ii[2] = { { g_env_sampler, g_bd_view[i], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL },
                                        { g_env_sampler, i + 1 < g_nb - 1 ? g_bu_view[i + 1] : g_bd_view[g_nb - 1], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL } };
        VkWriteDescriptorSet wr = { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstBinding = 0, .descriptorCount = 2,
            .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = ii };
        if (!g_bd_set[i]) CHECK(vkAllocateDescriptorSets(g_dev, &dai, &g_bd_set[i]));
        wr.dstSet = g_bd_set[i];
        vkUpdateDescriptorSets(g_dev, 1, &wr, 0, NULL);
    }
    g_bloom_view = g_nb >= 2 ? g_bu_view[0] : VK_NULL_HANDLE; /* (fewer than two levels: no bloom) */
    return enh_picture(&g_scr, &g_scr_mem, &g_scr_view, &g_scr_fb, &g_scr_set);
}
static void cam_destroy_images(void)
{
    int i;
    if (g_scr_fb) vkDestroyFramebuffer(g_dev, g_scr_fb, NULL);
    if (g_scr_view) { vkDestroyImageView(g_dev, g_scr_view, NULL); vkDestroyImage(g_dev, g_scr, NULL); vkFreeMemory(g_dev, g_scr_mem, NULL); }
    g_scr_fb = VK_NULL_HANDLE; g_scr_view = VK_NULL_HANDLE;
    for (i = 0; i < CAMFX_LEVELS; i++) {
        if (g_bd_fb[i]) vkDestroyFramebuffer(g_dev, g_bd_fb[i], NULL);
        if (g_bd_view[i]) { vkDestroyImageView(g_dev, g_bd_view[i], NULL); vkDestroyImage(g_dev, g_bd[i], NULL); vkFreeMemory(g_dev, g_bd_mem[i], NULL); }
        if (g_bu_fb[i]) vkDestroyFramebuffer(g_dev, g_bu_fb[i], NULL);
        if (g_bu_view[i]) { vkDestroyImageView(g_dev, g_bu_view[i], NULL); vkDestroyImage(g_dev, g_bu[i], NULL); vkFreeMemory(g_dev, g_bu_mem[i], NULL); }
        g_bd_fb[i] = g_bu_fb[i] = VK_NULL_HANDLE; g_bd_view[i] = g_bu_view[i] = VK_NULL_HANDLE;
    }
    g_nb = 0; g_bloom_view = VK_NULL_HANDLE;
}

/* The camera effects' values in the road view's frame data (from enh_ubo). */
static void cam_ubo(frame_ubo *u, const vkr_frame *f, int road_view, int modern)
{
    memset(u->enh, 0, sizeof(u->enh));
    u->enh[2][0] = 1.0f; /* automatic exposure's factor: none */
    if (!modern || !road_view) return;
    u->enh[2][0] = cam_meter_read(g_slot, f->auto_exposure); /* (the reading asked for two frames ago, once a frame) */
    if (f->motion_blur > 0.0f && f->motion) {
        u->enh[0][0] = f->motion_blur;     /* the shutter: the share of the frame's time it is open */
        u->enh[0][1] = 0.04f;              /* the longest blur: 4 % of the picture's width */
        u->enh[0][2] = (float)(g_serial & 0xFFFFFu);
    }
    if (f->dof > 0.0f) {
        u->enh[4][0] = 0.006f * (float)g_extent.width * f->dof; /* the largest blur's radius in pixels (far away): 0.6 % of the width at 100 % */
        u->enh[4][1] = 3.0f; u->enh[4][2] = 40.0f;               /* the focus (the car) is kept within 3 and 40 m */
        u->enh[4][3] = 4.0f;                                      /* sharp out to four times that: the street around the car */
    }
    if (f->bloom > 0.0f && g_nb >= 2) {
        u->enh[1][0] = 0.05f * f->bloom;   /* the bloom's share of the picture */
        u->enh[1][1] = 1.0f / (float)g_nb; /* (the way up sums the levels) */
    }
    if (f->lens > 0.0f) {
        u->enh[3][0] = 0.2f * f->lens;     /* vignette: the corners get this much less light (in linear light, before the tone curve) */
        u->enh[3][1] = 0.0025f * f->lens;  /* colour fringes: red this much larger than green, blue this much smaller, about the picture's centre */
        u->enh[3][2] = 0.022f * f->lens;   /* film grain: its largest step in display values, at mid grey */
        u->enh[3][3] = (float)(g_serial & 0xFFFFFu);
    }
}

/* An empty pass: the picture is in the layout the passes that name it expect, without being drawn. */
static void cam_touch(VkCommandBuffer cmd, VkRenderPass pass, VkFramebuffer fb, uint32_t w, uint32_t h)
{
    VkRenderPassBeginInfo rb = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = pass, .framebuffer = fb, .renderArea = { { 0, 0 }, { w, h } } };
    vkCmdBeginRenderPass(cmd, &rb, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdEndRenderPass(cmd);
}

/* Before the chain's first pass: every picture a shader of the chain names must have been
 * written once, also when its effect is off (the final pass names the bloom and the motion
 * vectors whatever is on). The motion target only when it was not drawn this frame (an empty
 * pass leaves its contents undefined). */
static void cam_prime(VkCommandBuffer cmd)
{
    if (!g_cam_primed) {
        int i;
        cam_touch(cmd, g_refl_pass, g_scr_fb, g_extent.width, g_extent.height);
        for (i = 0; i < g_nb; i++) {
            cam_touch(cmd, g_refl_pass, g_bd_fb[i], (uint32_t)g_bw[i], (uint32_t)g_bh[i]);
            if (g_bu_fb[i]) cam_touch(cmd, g_refl_pass, g_bu_fb[i], (uint32_t)g_bw[i], (uint32_t)g_bh[i]);
        }
        g_cam_primed = 1;
    }
    if (g_motion_drawn) g_vel_ready = 1;
    else if (!g_vel_ready && g_vel_fb) { cam_touch(cmd, g_ao_pass, g_vel_fb, g_extent.width, g_extent.height); g_vel_ready = 1; }
}

/* One pass over a whole picture: the road view's frame data (set 0), `set` as set 1, a step's
 * values pushed when given. */
static void cam_pass(VkCommandBuffer cmd, VkFramebuffer fb, int w, int h, VkPipeline pipe, VkDescriptorSet set, int slot, uint32_t view, const float *step)
{
    VkRenderPassBeginInfo rb = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = g_refl_pass, .framebuffer = fb, .renderArea = { { 0, 0 }, { (uint32_t)w, (uint32_t)h } } };
    VkViewport vp = { 0, 0, (float)w, (float)h, 0.0f, 1.0f };
    VkRect2D sc = { { 0, 0 }, { (uint32_t)w, (uint32_t)h } };
    uint32_t offs[2] = { view * UBO_STRIDE, VKR_MAX_PASSES * UBO_STRIDE };
    vkCmdBeginRenderPass(cmd, &rb, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdSetViewport(cmd, 0, 1, &vp); vkCmdSetScissor(cmd, 0, 1, &sc);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_layout, 0, 1, &g_set0[slot], 2, offs);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_layout, 1, 1, &set, 0, NULL);
    if (step) { vkCmdPushConstants(cmd, g_layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 16, step); g_last_valid = 0; }
    vkCmdDraw(cmd, 3, 1, 0, 0);
    vkCmdEndRenderPass(cmd);
}

/* The bloom chain from the picture named by `set`: halvings down to level `last`, and with
 * `up` back up to level 0 (the final pass reads its result through binding 1 of every
 * picture's set). */
static void cam_bloom(VkCommandBuffer cmd, VkDescriptorSet set, int slot, uint32_t view, int last, int up)
{
    int i;
    for (i = 0; i <= last; i++) {
        float step[4] = { 1.0f / (float)g_bw[i], 1.0f / (float)g_bh[i], i == 0 ? 1.0f : 0.0f, 0.0f };
        cam_pass(cmd, g_bd_fb[i], g_bw[i], g_bh[i], g_bdown_pipe, i ? g_bd_set[i - 1] : set, slot, view, step);
    }
    for (i = g_nb - 2; up && i >= 0; i--) {
        float step[4] = { 1.0f / (float)g_bw[i], 1.0f / (float)g_bh[i], 0.0f, 0.0f };
        cam_pass(cmd, g_bu_fb[i], g_bw[i], g_bh[i], g_bup_pipe, g_bd_set[i], slot, view, step);
    }
}

/* Automatic exposure: a small level of the bloom chain is copied into a buffer the
 * processor reads once the frame's slot comes round again (two frames later); the light
 * meter, the eye's adaptation and the exposure are plain logic (camfx.h). The target is the
 * meter's reading at the Golden Gate mark by day with the kit's settings (research 87), so
 * that there the picture stays as bright as with the fixed exposure. */
#define EXP_TARGET (-3.6f) /* (bench `exposure-1280`: -3.62 to -3.64 standing at the mark, also at the cruise start) */
#define EXP_TAU 1.0f /* seconds: the eye's time constant */
static buffer g_meter_buf[SLOTS]; static int g_meter_w[SLOTS], g_meter_h[SLOTS], g_meter_pending[SLOTS];
static float g_exp_measured = CAMFX_LOG_FLOOR, g_exp_adapted, g_exp_factor = 1.0f; static int g_exp_valid; static LARGE_INTEGER g_exp_last; static uint32_t g_exp_serial;
void vkr_exposure_info(float *measured, float *adapted, float *factor) { *measured = g_exp_measured; *adapted = g_exp_adapted; *factor = g_exp_factor; }

/* the reading the frame in this slot asked for two frames ago, into the eye's state (once a frame) */
static float cam_meter_read(int slot, float strength)
{
    LARGE_INTEGER now;
    if (g_exp_serial == g_serial) return g_exp_factor;
    g_exp_serial = g_serial;
    if (!(strength > 0.0f)) { g_exp_valid = 0; g_exp_factor = 1.0f; g_meter_pending[0] = g_meter_pending[1] = 0; return 1.0f; }
    QueryPerformanceCounter(&now);
    if (!g_exp_valid) { g_exp_adapted = EXP_TARGET; g_exp_valid = 1; g_exp_last = now; } /* (starts at the fixed exposure and moves from there) */
    if (g_meter_pending[slot] && g_meter_buf[slot].map) {
        float dt = g_tfreq > 0.0 ? (float)((double)(now.QuadPart - g_exp_last.QuadPart) / g_tfreq) : 0.0f;
        g_exp_measured = camfx_meter((const uint16_t *)g_meter_buf[slot].map, g_meter_w[slot], g_meter_h[slot]);
        g_exp_adapted = camfx_adapt(g_exp_adapted, g_exp_measured, dt, EXP_TAU);
        g_exp_last = now;
        g_meter_pending[slot] = 0;
    }
    g_exp_factor = camfx_exposure(g_exp_adapted, EXP_TARGET, strength);
    return g_exp_factor;
}

/* The buffer the meter's level is copied into: in memory the processor reads through its
 * cache where the device has such (the first visible, coherent kind can be the graphics
 * card's own memory across the bus: reading the 9.6 kB from there took 0.6 ms a frame,
 * bench `exposure-1280`). */
static int cam_meter_buffer(buffer *b, VkDeviceSize size)
{
    VkBufferCreateInfo bi = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = size, .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT };
    VkMemoryAllocateInfo ai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    VkMemoryPropertyFlags want = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    VkMemoryRequirements req;
    uint32_t i, type = 0xFFFFFFFFu;
    if (b->buf && b->size >= size) return 1;
    free_buffer(b);
    CHECK(vkCreateBuffer(g_dev, &bi, NULL, &b->buf));
    vkGetBufferMemoryRequirements(g_dev, b->buf, &req);
    for (i = 0; i < g_memprops.memoryTypeCount && type == 0xFFFFFFFFu; i++)
        if ((req.memoryTypeBits & (1u << i)) && (g_memprops.memoryTypes[i].propertyFlags & want) == want) type = i;
    if (type == 0xFFFFFFFFu) type = memory_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT); /* (slow to read, but right) */
    ai.allocationSize = (req.size + 0xFFFF) & ~(VkDeviceSize)0xFFFF; ai.memoryTypeIndex = type; /* (whole pages, as make_buffer) */
    CHECK(vkAllocateMemory(g_dev, &ai, NULL, &b->mem));
    CHECK(vkBindBufferMemory(g_dev, b->buf, b->mem, 0));
    CHECK(vkMapMemory(g_dev, b->mem, 0, size, 0, &b->map));
    b->size = size;
    return 1;
}

/* After the bloom chain's halvings: level `level` copied for the processor. */
static void cam_meter_copy(VkCommandBuffer cmd, int slot, int level)
{
    VkImageMemoryBarrier b = { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = g_bd[level],
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    VkBufferImageCopy region = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { (uint32_t)g_bw[level], (uint32_t)g_bh[level], 1 } };
    VkBufferMemoryBarrier hb = { .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .offset = 0, .size = VK_WHOLE_SIZE };
    if (!cam_meter_buffer(&g_meter_buf[slot], (VkDeviceSize)g_bw[level] * (VkDeviceSize)g_bh[level] * 8)) return;
    hb.buffer = g_meter_buf[slot].buf;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b);
    vkCmdCopyImageToBuffer(cmd, g_bd[level], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, g_meter_buf[slot].buf, 1, &region);
    b.srcAccessMask = 0; b.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL; b.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_HOST_BIT, 0, 0, NULL, 1, &hb, 1, &b);
    g_meter_w[slot] = g_bw[level]; g_meter_h[slot] = g_bh[level]; g_meter_pending[slot] = 1;
}

/* After the scene was composed (and smoothed): the camera effects' passes, each from the
 * picture named by `set` into the other of the pair. Returns set 1 for the final pass. */
static VkDescriptorSet cam_chain(VkCommandBuffer cmd, const vkr_frame *f, int slot, uint32_t view, VkDescriptorSet set)
{
    int W = (int)g_extent.width, H = (int)g_extent.height;
    if (f->dof > 0.0f && (g_dof_pipe || make_cover_pipeline(8, &g_dof_pipe))) {
        int to_scr = set != g_scr_set;
        cam_pass(cmd, to_scr ? g_scr_fb : g_comp_fb, W, H, g_dof_pipe, set, slot, view, NULL);
        set = to_scr ? g_scr_set : g_comp_set;
        g_enh_drawn |= VKR_ENH_DOF;
    }
    if (f->motion_blur > 0.0f && f->motion && g_motion_drawn && (g_mblur_pipe || make_cover_pipeline(9, &g_mblur_pipe))) {
        int to_scr = set != g_scr_set;
        cam_pass(cmd, to_scr ? g_scr_fb : g_comp_fb, W, H, g_mblur_pipe, set, slot, view, NULL);
        set = to_scr ? g_scr_set : g_comp_set;
        g_enh_drawn |= VKR_ENH_MOTION_BLUR;
    }
    if (f->bloom > 0.0f && g_nb >= 2 && (g_bdown_pipe || make_cover_pipeline(10, &g_bdown_pipe)) && (g_bup_pipe || make_cover_pipeline(11, &g_bup_pipe))) {
        cam_bloom(cmd, set, slot, view, g_nb - 1, 1);
        g_enh_drawn |= VKR_ENH_BLOOM;
    }
    if (f->auto_exposure > 0.0f && g_nb >= 2 && (g_bdown_pipe || make_cover_pipeline(10, &g_bdown_pipe))) {
        int level = camfx_meter_level(g_bw, g_nb);
        if (!(g_enh_drawn & VKR_ENH_BLOOM)) cam_bloom(cmd, set, slot, view, level, 0); /* (the halvings down to the meter's level only) */
        cam_meter_copy(cmd, slot, level);
        g_enh_drawn |= VKR_ENH_EXPOSURE;
    }
    if (f->lens > 0.0f) g_enh_drawn |= VKR_ENH_LENS;
    return set;
}
