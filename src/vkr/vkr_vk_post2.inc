/* Part of vkr_vk.c (included by vkr_vk_post.inc, shares its state): the camera effects among
 * the enhanced options (research 87). They run in the enhanced options' chain after the scene
 * was composed and, if that is on, smoothed: depth of field and motion blur each from one
 * picture into the other of a pair (the composed one and a scratch picture of the same
 * shape), then the final pass (post.frag, FINAL) with the lens: colour fringes towards the
 * edges, vignette, film grain. Each runs only while its option is on. Values in the frame
 * data: frame_ubo.enh (vkr_vk.c). */
#include "camfx.h"

static VkImage g_scr; static VkDeviceMemory g_scr_mem; static VkImageView g_scr_view; /* the scratch picture */
static VkFramebuffer g_scr_fb; static VkDescriptorSet g_scr_set;
static int g_cam_primed; /* the chain's pictures have been written once (their layout), since they were made */
static int g_vel_ready;  /* the motion target has been written once: the final pass names it (its test view) */
static unsigned g_enh_drawn; /* VKR_ENH_... of the last frame */
unsigned vkr_enhanced_drawn(void) { return g_enh_drawn; }

static int cam_shaders(void)
{
    return 1;
}

/* What the camera effects need of the chain this frame. */
static int cam_wanted(const vkr_frame *f)
{
    return f->lens > 0.0f;
}

/* The pictures that go with the window's size (from enh_images, before the chain's own pictures). */
static int cam_images(void)
{
    g_cam_primed = 0; g_vel_ready = 0;
    return enh_picture(&g_scr, &g_scr_mem, &g_scr_view, &g_scr_fb, &g_scr_set);
}
static void cam_destroy_images(void)
{
    if (g_scr_fb) vkDestroyFramebuffer(g_dev, g_scr_fb, NULL);
    if (g_scr_view) { vkDestroyImageView(g_dev, g_scr_view, NULL); vkDestroyImage(g_dev, g_scr, NULL); vkFreeMemory(g_dev, g_scr_mem, NULL); }
    g_scr_fb = VK_NULL_HANDLE; g_scr_view = VK_NULL_HANDLE;
}

/* The camera effects' values in the road view's frame data (from enh_ubo). */
static void cam_ubo(frame_ubo *u, const vkr_frame *f, int road_view, int modern)
{
    memset(u->enh, 0, sizeof(u->enh));
    u->enh[2][0] = 1.0f; /* automatic exposure's factor: none */
    if (!modern || !road_view) return;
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
        cam_touch(cmd, g_refl_pass, g_scr_fb, g_extent.width, g_extent.height);
        g_cam_primed = 1;
    }
    if (g_motion_drawn) g_vel_ready = 1;
    else if (!g_vel_ready && g_vel_fb) { cam_touch(cmd, g_ao_pass, g_vel_fb, g_extent.width, g_extent.height); g_vel_ready = 1; }
}

/* After the scene was composed (and smoothed): the camera effects' passes, each from the
 * picture named by `set` into the other of the pair. Returns set 1 for the final pass. */
static VkDescriptorSet cam_chain(VkCommandBuffer cmd, const vkr_frame *f, int slot, uint32_t view, VkDescriptorSet set)
{
    (void)cmd; (void)slot; (void)view;
    if (f->lens > 0.0f) g_enh_drawn |= VKR_ENH_LENS;
    return set;
}
