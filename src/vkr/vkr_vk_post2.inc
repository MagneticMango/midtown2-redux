/* Part of vkr_vk.c (included by vkr_vk_post.inc, shares its state): the camera effects among
 * the enhanced options (research 87). They run in the enhanced options' chain after the scene
 * was composed and, if that is on, smoothed: depth of field and motion blur each from one
 * picture into the other of a pair (the composed one and a scratch picture of the same
 * shape); the bloom chain (halvings of the picture and back up, bloom.frag); then the final
 * pass (post.frag, FINAL) lays a share of the bloom over the picture and adds the lens:
 * colour fringes towards the edges, vignette, film grain. Each runs only while its option is
 * on. Values in the frame data: frame_ubo.enh (vkr_vk.c). */
#include "camfx.h"
#include "bloom_frag.h"
#include "bloom_up_frag.h"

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
static VkPipeline g_bdown_pipe, g_bup_pipe;

static int cam_shaders(void)
{
    VkShaderModuleCreateInfo m = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
    m.codeSize = sizeof(bloom_frag); m.pCode = bloom_frag;
    CHECK(vkCreateShaderModule(g_dev, &m, NULL, &g_bdown_fs));
    m.codeSize = sizeof(bloom_up_frag); m.pCode = bloom_up_frag;
    CHECK(vkCreateShaderModule(g_dev, &m, NULL, &g_bup_fs));
    return 1;
}

/* What the camera effects need of the chain this frame. */
static int cam_wanted(const vkr_frame *f)
{
    return f->lens > 0.0f || f->bloom > 0.0f;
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

/* After the scene was composed (and smoothed): the camera effects' passes, each from the
 * picture named by `set` into the other of the pair. Returns set 1 for the final pass. */
static VkDescriptorSet cam_chain(VkCommandBuffer cmd, const vkr_frame *f, int slot, uint32_t view, VkDescriptorSet set)
{
    if (f->bloom > 0.0f && g_nb >= 2 && (g_bdown_pipe || make_cover_pipeline(10, &g_bdown_pipe)) && (g_bup_pipe || make_cover_pipeline(11, &g_bup_pipe))) {
        cam_bloom(cmd, set, slot, view, g_nb - 1, 1);
        g_enh_drawn |= VKR_ENH_BLOOM;
    }
    if (f->lens > 0.0f) g_enh_drawn |= VKR_ENH_LENS;
    return set;
}
