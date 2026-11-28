/* Part of vkr_vk.c (included by vkr_vk_frame.inc, shares its state): the enhanced options'
 * passes after the scene (research 84 on). Each is drawn only while its option is on; with
 * all of them off a frame is drawn exactly as before. So far: motion vectors, how far each
 * pixel moved on the picture since the last frame (the camera's motion from the scene's
 * depth, then the objects that moved drawn over it); temporal smoothing (research 86): the
 * scene composed with its occlusion and reflections into a picture of its own, smoothed
 * with the last frames' into one of two pictures used in turn, and the final pass
 * (exposure, tone curve) from there. The camera effects (research 87) follow in the same
 * chain: vkr_vk_post2.inc. */

#include "sky.h" /* the sky (research 88) */
#include "fog.h" /* the distance fog reshaped (research 95) */
#include "volume.h"
#include "flare.h" /* the lens flare (research 97) */
#include "material.h" /* the physical materials (research 89) */
_Static_assert(MAT_SLOTS == 3, "frame_ubo.mat holds MAT_SLOTS rows");
#define VEL_FORMAT VK_FORMAT_R16G16_SFLOAT /* the ambient occlusion's format: its pass serves for this target too */
static VkImage g_vel; static VkDeviceMemory g_vel_mem; /* (g_vel_view: vkr_vk.c) */
static VkFramebuffer g_vel_fb;
static VkShaderModule g_mobj_vs, g_mobj_fs; /* (g_mcam_fs: vkr_vk.c) */
static VkPipeline g_mcam_pipe, g_mobj_pipe;
static int g_motion_drawn; /* the last frame had motion vectors */
static VkImage g_comp, g_taa_img[2]; static VkDeviceMemory g_comp_mem, g_taa_mem[2]; static VkImageView g_comp_view; /* (g_taa_view: vkr_vk.c) */
static VkFramebuffer g_comp_fb, g_taa_fb[2];
static VkDescriptorSet g_comp_set, g_taa_set[2]; /* set 1 for the pass that reads that picture */
static VkPipeline g_compose_pipe, g_taa_pipe, g_final_pipe;
static int g_taa_ready[2], g_taa_frames; /* the image has been written once; frames of history behind the next frame */
static int g_taa_drawn;
int vkr_taa_drawn(void) { return g_taa_drawn; }
int vkr_motion_drawn(void) { return g_motion_drawn; }
static float g_sky_info[4]; /* the road view's sky and fog in the last frame: the sky's share, the sun's (sky.h); the fog's strength, its low share (fog.h) */
void vkr_sky_info(float *sky, float *sun, float *fog, float *low) { *sky = g_sky_info[0]; *sun = g_sky_info[1]; *fog = g_sky_info[2]; *low = g_sky_info[3]; }
static float g_vol_info[4]; /* the road view's volumetric light in the last frame (volume.h): the sun's factor, the lights', the fog's end */
void vkr_volume_info(float *sun, float *lights, float *fog_end, float *far_) { *sun = g_vol_info[0]; *lights = g_vol_info[1]; *fog_end = g_vol_info[2]; *far_ = g_vol_info[3]; }
static float g_flare_info[4]; /* the road view's lens flare in the last frame (flare.h): strength, the sun's place */
void vkr_flare_info(float *strength, float *u, float *v) { *strength = g_flare_info[0]; *u = g_flare_info[1]; *v = g_flare_info[2]; }
static float g_mat_info[5]; /* the road view's materials in the last frame (material.h): strength, the sun's share, its light */
void vkr_material_info(float m[5]) { memcpy(m, g_mat_info, sizeof(g_mat_info)); }
typedef struct { float world[16], prev[16]; } motion_push;
_Static_assert(sizeof(motion_push) <= sizeof(draw_push), "the motion pass's block must fit the layout's push range");

static int cam_shaders(void); /* (vkr_vk_post2.inc) */
static int enh_shaders(void)
{
    VkShaderModuleCreateInfo m = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
    int ms = g_samples != VK_SAMPLE_COUNT_1_BIT;
    m.codeSize = ms ? sizeof(motion_cam_ms_frag) : sizeof(motion_cam_frag); m.pCode = ms ? motion_cam_ms_frag : motion_cam_frag;
    CHECK(vkCreateShaderModule(g_dev, &m, NULL, &g_mcam_fs));
    m.codeSize = ms ? sizeof(motion_ms_frag) : sizeof(motion_frag); m.pCode = ms ? motion_ms_frag : motion_frag;
    CHECK(vkCreateShaderModule(g_dev, &m, NULL, &g_mobj_fs));
    m.codeSize = sizeof(motion_vert); m.pCode = motion_vert;
    CHECK(vkCreateShaderModule(g_dev, &m, NULL, &g_mobj_vs));
    m.codeSize = ms ? sizeof(post_compose_ms_frag) : sizeof(post_compose_frag); m.pCode = ms ? post_compose_ms_frag : post_compose_frag; /* (volumetric light reads the depth) */
    CHECK(vkCreateShaderModule(g_dev, &m, NULL, &g_compose_fs));
    m.codeSize = ms ? sizeof(post_final_ms_frag) : sizeof(post_final_frag); m.pCode = ms ? post_final_ms_frag : post_final_frag; /* (the lens flare reads the depth) */
    CHECK(vkCreateShaderModule(g_dev, &m, NULL, &g_final_fs));
    m.codeSize = sizeof(taa_frag); m.pCode = taa_frag;
    CHECK(vkCreateShaderModule(g_dev, &m, NULL, &g_taa_fs));
    return cam_shaders();
}

/* A picture of the scene's format and size, a pass to draw into it (the reflection pass's
 * shape), and set 1 naming it for the pass after: binding 0 the picture, binding 1 the bloom
 * (vkr_vk_post2.inc; the picture itself while there is none), both through the linear
 * sampler (the camera effects read between pixels; the others fetch whole pixels). */
static VkImageView g_bloom_view;
static int enh_picture(VkImage *img, VkDeviceMemory *mem, VkImageView *view, VkFramebuffer *fb, VkDescriptorSet *set)
{
    VkFramebufferCreateInfo fi = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = g_refl_pass, .attachmentCount = 1,
        .pAttachments = view, .width = g_extent.width, .height = g_extent.height, .layers = 1 };
    VkDescriptorSetAllocateInfo dai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = g_pool, .descriptorSetCount = 1, .pSetLayouts = &g_set1_layout };
    VkDescriptorImageInfo ii[2] = { { g_env_sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL }, { g_env_sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL } };
    VkWriteDescriptorSet wr = { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstBinding = 0, .descriptorCount = 2,
        .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = ii };
    if (!make_image(img, mem, view, g_extent.width, g_extent.height, 1, VK_SAMPLE_COUNT_1_BIT, HDR_FORMAT,
                    VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT)) return 0;
    CHECK(vkCreateFramebuffer(g_dev, &fi, NULL, fb));
    if (!*set) CHECK(vkAllocateDescriptorSets(g_dev, &dai, set));
    ii[0].imageView = *view;
    ii[1].imageView = g_bloom_view ? g_bloom_view : *view;
    wr.dstSet = *set;
    vkUpdateDescriptorSets(g_dev, 1, &wr, 0, NULL);
    return 1;
}

#include "vkr_vk_post2.inc" /* the camera effects (research 87) */

/* the images that go with the window's size (from make_swapchain, after the ambient occlusion's) */
static int enh_images(void)
{
    VkFramebufferCreateInfo fi = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = g_ao_pass, .attachmentCount = 1,
        .pAttachments = &g_vel_view, .width = g_extent.width, .height = g_extent.height, .layers = 1 };
    if (!g_ao_pass) return 1;
    if (!make_image(&g_vel, &g_vel_mem, &g_vel_view, g_extent.width, g_extent.height, 1, VK_SAMPLE_COUNT_1_BIT, VEL_FORMAT,
                    VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT)) return 0;
    CHECK(vkCreateFramebuffer(g_dev, &fi, NULL, &g_vel_fb));
    if (g_refl_pass && (!cam_images() || !enh_picture(&g_comp, &g_comp_mem, &g_comp_view, &g_comp_fb, &g_comp_set) ||
                        !enh_picture(&g_taa_img[0], &g_taa_mem[0], &g_taa_view[0], &g_taa_fb[0], &g_taa_set[0]) ||
                        !enh_picture(&g_taa_img[1], &g_taa_mem[1], &g_taa_view[1], &g_taa_fb[1], &g_taa_set[1]))) return 0;
    g_taa_ready[0] = g_taa_ready[1] = 0; g_taa_frames = 0;
    return 1;
}
static void enh_destroy_images(void)
{
    if (g_vel_fb) vkDestroyFramebuffer(g_dev, g_vel_fb, NULL);
    if (g_vel_view) { vkDestroyImageView(g_dev, g_vel_view, NULL); vkDestroyImage(g_dev, g_vel, NULL); vkFreeMemory(g_dev, g_vel_mem, NULL); }
    g_vel_fb = VK_NULL_HANDLE; g_vel_view = VK_NULL_HANDLE;
    if (g_comp_fb) vkDestroyFramebuffer(g_dev, g_comp_fb, NULL);
    if (g_comp_view) { vkDestroyImageView(g_dev, g_comp_view, NULL); vkDestroyImage(g_dev, g_comp, NULL); vkFreeMemory(g_dev, g_comp_mem, NULL); }
    g_comp_fb = VK_NULL_HANDLE; g_comp_view = VK_NULL_HANDLE;
    cam_destroy_images();
    {
        int k;
        for (k = 0; k < 2; k++) {
            if (g_taa_fb[k]) vkDestroyFramebuffer(g_dev, g_taa_fb[k], NULL);
            if (g_taa_view[k]) { vkDestroyImageView(g_dev, g_taa_view[k], NULL); vkDestroyImage(g_dev, g_taa_img[k], NULL); vkFreeMemory(g_dev, g_taa_mem[k], NULL); }
            g_taa_fb[k] = VK_NULL_HANDLE; g_taa_view[k] = VK_NULL_HANDLE;
        }
    }
}

/* The halves of a pixel the road view's camera is shifted by in frame n: the Halton
 * points of bases 2 and 3 (eight of them, then again). */
static float halton(unsigned n, unsigned base) { float f = 1.0f, r = 0.0f; for (; n; n /= base) { f /= (float)base; r += f * (float)(n % base); } return r; }

/* The enhanced options' values in one view's frame data (from vkr_render's loop over the views). */
static void enh_ubo(frame_ubo *u, const vkr_frame *f, const vkr_pass *p, int road_view, int modern)
{
    int taa = modern && road_view && f->taa > 0.0f && f->motion && g_taa_fb[0];
    if (f->motion && p->prev_valid) { mul4(p->prev_view, p->prev_proj, u->prevviewproj); u->motion[0] = 1.0f; }
    else { memcpy(u->prevviewproj, u->viewproj, 64); u->motion[0] = 0.0f; }
    u->motion[1] = f->motion_show ? 1.0f : 0.0f;
    u->motion[2] = u->motion[3] = 0.0f;
    if (taa) {
        /* shifted by a fraction of a pixel in clip space: x' = x + jx w (row vectors: the first two columns gain jx, jy times the fourth) */
        unsigned n = g_serial % 8u + 1u;
        float jx = (halton(n, 2) - 0.5f) * 2.0f / ((float)g_extent.width * (p->w > 0.0f ? p->w : 1.0f));
        float jy = (halton(n, 3) - 0.5f) * 2.0f / ((float)g_extent.height * (p->h > 0.0f ? p->h : 1.0f));
        int r;
        for (r = 0; r < 4; r++) { u->viewproj[r * 4] += jx * u->viewproj[r * 4 + 3]; u->viewproj[r * 4 + 1] += jy * u->viewproj[r * 4 + 3]; }
        u->motion[2] = jx; u->motion[3] = jy;
    }
    u->taa[0] = 0.9f * (f->taa < 1.0f ? f->taa : 1.0f);
    u->taa[1] = taa ? f->taa_sharpen * 0.6f : 0.0f;
    u->taa[2] = taa && g_taa_frames > 0 && p->prev_valid ? 1.0f : 0.0f;
    cam_ubo(u, f, road_view, modern);
    /* the sky (research 88): in every view but one looking straight down (the map) */
    if (modern && fabsf(p->view[6]) < 0.95f) sky_values(f->sky, f->sun_travel, f->sun_color, f->weather, u->fogcolor, &u->enh[5]);
    /* the fog reshaped (research 95): every view (the map's fog is the game's as well) */
    fog_values(modern ? f->fog : 0.0f, f->fog_low, f->weather, u->enh[3]);
    /* volumetric light (research 96): the road view only, in fog and rain */
    vol_values(modern && road_view ? f->volumetric : 0.0f, f->weather, p->fog_end, u->sun[3], u->cam[3], f->sun_travel, f->sun_color, u->enh[4]);
    vol_far(u->enh[4][1] > 0.0f ? f->volumetric_reach : 1.0f, p->fog_end, u->enh[13]); /* how far the lights' glows show (research 102) */
    if (road_view) { g_vol_info[0] = u->enh[4][0]; g_vol_info[1] = u->enh[4][1]; g_vol_info[2] = p->fog_end; g_vol_info[3] = u->enh[13][0]; }
    /* the lens flare (research 97): the road view only; where the sun is on its picture */
    flare_values(modern && road_view ? f->flare : 0.0f, f->sun_travel, f->sun_color, f->weather, u->viewproj, u->vp, u->enh[12]);
    if (road_view) memcpy(g_flare_info, u->enh[12], sizeof(g_flare_info));
    if (road_view) { g_sky_info[0] = u->enh[5][3]; g_sky_info[1] = u->enh[10][2]; g_sky_info[2] = u->enh[3][0]; g_sky_info[3] = u->enh[3][1]; }
    /* the physical materials (research 89): the road view only (not the map; the probe's views turn them off) */
    mat_values(modern && road_view ? f->materials : 0.0f, f->sun_travel, f->sun_color, f->weather, u->mat);
    if (road_view) { g_mat_info[0] = u->mat[0][0]; g_mat_info[1] = u->mat[0][1]; memcpy(&g_mat_info[2], u->mat[1], 12); }
}

/* After the motion pass: the scene composed, smoothed, then the camera effects
 * (vkr_vk_post2.inc). Returns set 1 for the final pass (the picture to show), or
 * VK_NULL_HANDLE when no enhanced option needs this chain: then the final pass is drawn as
 * before, from the scene. */
static VkDescriptorSet enh_chain(VkCommandBuffer cmd, const vkr_frame *f, int slot, uint32_t view)
{
    VkRenderPassBeginInfo rb = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = g_refl_pass, .renderArea = { { 0, 0 }, g_extent } };
    VkViewport vp = { 0, 0, (float)g_extent.width, (float)g_extent.height, 0.0f, 1.0f };
    VkRect2D sc = { { 0, 0 }, g_extent };
    uint32_t offs[2] = { view * UBO_STRIDE, VKR_MAX_PASSES * UBO_STRIDE };
    int other = slot ^ 1, taa = f->taa > 0.0f && f->motion && g_motion_drawn;
    g_taa_drawn = 0; g_enh_drawn = 0;
    if (!(taa || cam_wanted(f) || f->motion_show || (f->volumetric > 0.0f && (f->weather == 2 || f->weather == 3))) || !g_comp_fb || /* (the motion vectors' test view is shown by the chain's final pass; volumetric light, in fog and rain, is added in the compose pass) */
        !(g_compose_pipe || make_cover_pipeline(5, &g_compose_pipe)) || !(g_taa_pipe || make_cover_pipeline(6, &g_taa_pipe)) ||
        !(g_final_pipe || make_cover_pipeline(7, &g_final_pipe))) { g_taa_frames = 0; return VK_NULL_HANDLE; }
    cam_prime(cmd);
    if (taa && !g_taa_ready[other]) { /* the history the pass reads must have been written once (its layout), even when it is not used */
        rb.framebuffer = g_taa_fb[other];
        vkCmdBeginRenderPass(cmd, &rb, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdEndRenderPass(cmd);
        g_taa_ready[other] = 1;
    }
    /* the scene with its occlusion and reflections, in linear light */
    rb.framebuffer = g_comp_fb;
    vkCmdBeginRenderPass(cmd, &rb, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdSetViewport(cmd, 0, 1, &vp); vkCmdSetScissor(cmd, 0, 1, &sc);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_compose_pipe);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_layout, 0, 1, &g_set0[slot], 2, offs);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_layout, 1, 1, &g_hdr_set, 0, NULL);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    vkCmdEndRenderPass(cmd);
    if (!taa) { g_taa_frames = 0; return cam_chain(cmd, f, slot, view, g_comp_set); } /* straight to the camera effects */
    /* smoothed with the last frames' picture into this slot's picture */
    rb.framebuffer = g_taa_fb[slot];
    vkCmdBeginRenderPass(cmd, &rb, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdSetViewport(cmd, 0, 1, &vp); vkCmdSetScissor(cmd, 0, 1, &sc);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_taa_pipe);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_layout, 0, 1, &g_set0[slot], 2, offs);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_layout, 1, 1, &g_comp_set, 0, NULL);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    vkCmdEndRenderPass(cmd);
    g_taa_ready[slot] = 1;
    g_taa_frames++;
    g_taa_drawn = 1;
    return cam_chain(cmd, f, slot, view, g_taa_set[slot]);
}

/* The objects' pipeline: positions only, both sides, no depth attachment (the depth test is
 * made by hand against the scene's depth), into the motion target. */
static int make_motion_pipeline(void)
{
    VkPipelineShaderStageCreateInfo stages[2] = {
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = g_mobj_vs, .pName = "main" },
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = g_mobj_fs, .pName = "main" } };
    VkVertexInputBindingDescription bind = { 0, sizeof(vkr_vertex), VK_VERTEX_INPUT_RATE_VERTEX };
    VkVertexInputAttributeDescription attr = { 0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(vkr_vertex, pos) };
    VkPipelineVertexInputStateCreateInfo vin = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
        .vertexBindingDescriptionCount = 1, .pVertexBindingDescriptions = &bind, .vertexAttributeDescriptionCount = 1, .pVertexAttributeDescriptions = &attr };
    VkPipelineInputAssemblyStateCreateInfo ia = { .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
    VkPipelineViewportStateCreateInfo vp = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1 };
    VkPipelineRasterizationStateCreateInfo rs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE, .lineWidth = 1.0f };
    VkPipelineMultisampleStateCreateInfo ms = { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT };
    VkPipelineDepthStencilStateCreateInfo ds = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
    VkPipelineColorBlendAttachmentState att = { .colorWriteMask = 0x3 };
    VkPipelineColorBlendStateCreateInfo cb = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &att };
    VkDynamicState dyn[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dy = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = 2, .pDynamicStates = dyn };
    VkGraphicsPipelineCreateInfo pi = { .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .stageCount = 2, .pStages = stages,
        .pVertexInputState = &vin, .pInputAssemblyState = &ia, .pViewportState = &vp, .pRasterizationState = &rs, .pMultisampleState = &ms,
        .pDepthStencilState = &ds, .pColorBlendState = &cb, .pDynamicState = &dy, .layout = g_layout, .renderPass = g_ao_pass };
    CHECK(vkCreateGraphicsPipelines(g_dev, VK_NULL_HANDLE, 1, &pi, NULL, &g_mobj_pipe));
    return 1;
}

/* The motion pass, after the scene. The set bound is the probe's (g_set0_env): it names the
 * scene's depth but not the motion target, which is drawn into here. */
static void enh_motion(VkCommandBuffer cmd, const vkr_frame *f, int slot, uint32_t view, const float *view_ubo_cam)
{
    VkRenderPassBeginInfo rb = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = g_ao_pass, .framebuffer = g_vel_fb, .renderArea = { { 0, 0 }, g_extent } };
    VkViewport vp = { 0, 0, (float)g_extent.width, (float)g_extent.height, 0.0f, 1.0f };
    VkRect2D sc = { { 0, 0 }, g_extent };
    uint32_t offs[2] = { view * UBO_STRIDE, VKR_MAX_PASSES * UBO_STRIDE }, i;
    VkDeviceSize zero = 0;
    (void)view_ubo_cam;
    g_motion_drawn = 0;
    if (!f->motion || !g_vel_fb || !(g_mcam_pipe || make_cover_pipeline(4, &g_mcam_pipe))) return;
    g_vel_ready = 1;
    vkCmdBeginRenderPass(cmd, &rb, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdSetViewport(cmd, 0, 1, &vp);
    vkCmdSetScissor(cmd, 0, 1, &sc);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_mcam_pipe);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_layout, 0, 1, &g_set0_env[slot], 2, offs);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    if (f->nprev_worlds && view < f->npasses && f->passes[view].prev_valid && (g_mobj_pipe || make_motion_pipeline())) {
        /* the road view's rectangle, its picture upside down as the scene's (y up in clip space) */
        const vkr_pass *p = &f->passes[view];
        float W = (float)g_extent.width, H = (float)g_extent.height;
        VkViewport rv = { p->x * W, (p->y + p->h) * H, p->w * W, -p->h * H, 0.0f, 1.0f };
        vkCmdSetViewport(cmd, 0, 1, &rv);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_mobj_pipe);
        vkCmdBindVertexBuffers(cmd, 0, 1, &g_vb[slot].buf, &zero);
        vkCmdBindIndexBuffer(cmd, g_ib[slot].buf, 0, VK_INDEX_TYPE_UINT32);
        for (i = 0; i < f->ndraws; i++) {
            const vkr_draw *d = &f->draws[i];
            motion_push push;
            static const float ident[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
            /* a person drawn with its vertices already in the world (near ones, animated): its motion
             * cannot be followed; marked as not known, so that nothing is taken from earlier frames there */
            int unknown = !d->prev && d->kind == VKR_KIND_PEDESTRIAN && !memcmp(d->world, ident, 64);
            if ((!d->prev && !unknown) || d->prev > f->nprev_worlds || d->pass != view || !d->index_count || (d->flags & VKR_LINES)) continue;
            memcpy(push.world, d->world, 64);
            memcpy(push.prev, unknown ? d->world : f->prev_worlds[d->prev - 1], 64);
            if (unknown) push.prev[15] = -1.0f; /* (motion.vert: not known) */
            push.prev[3] = d->depth_min; push.prev[7] = d->depth_max > d->depth_min ? d->depth_max : 1.0f; /* (read and cleared by motion.vert) */
            vkCmdPushConstants(cmd, g_layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
            vkCmdDrawIndexed(cmd, d->index_count, 1, d->first_index, 0, 0);
        }
        g_last_valid = 0; /* (another block in the push range: the next draw's is sent again) */
    }
    vkCmdEndRenderPass(cmd);
    g_motion_drawn = 1;
}
