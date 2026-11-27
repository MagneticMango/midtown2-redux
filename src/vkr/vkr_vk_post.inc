/* Part of vkr_vk.c (included there, shares its state): the enhanced options' passes after
 * the scene (research 84 on). Each is drawn only while its option is on; with all of them
 * off a frame is drawn exactly as before. So far: motion vectors, how far each pixel moved
 * on the picture since the last frame (the camera's motion from the scene's depth, then
 * the objects that moved drawn over it). */

#define VEL_FORMAT VK_FORMAT_R16G16_SFLOAT /* the ambient occlusion's format: its pass serves for this target too */
static VkImage g_vel; static VkDeviceMemory g_vel_mem; /* (g_vel_view: vkr_vk.c) */
static VkFramebuffer g_vel_fb;
static VkShaderModule g_mobj_vs, g_mobj_fs; /* (g_mcam_fs: vkr_vk.c) */
static VkPipeline g_mcam_pipe, g_mobj_pipe;
static int g_motion_drawn; /* the last frame had motion vectors */
int vkr_motion_drawn(void) { return g_motion_drawn; }
typedef struct { float world[16], prev[16]; } motion_push;
_Static_assert(sizeof(motion_push) <= sizeof(draw_push), "the motion pass's block must fit the layout's push range");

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
    return 1;
}

/* the images that go with the window's size (from make_swapchain, after the ambient occlusion's) */
static int enh_images(void)
{
    VkFramebufferCreateInfo fi = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = g_ao_pass, .attachmentCount = 1,
        .pAttachments = &g_vel_view, .width = g_extent.width, .height = g_extent.height, .layers = 1 };
    if (!g_ao_pass) return 1;
    if (!make_image(&g_vel, &g_vel_mem, &g_vel_view, g_extent.width, g_extent.height, 1, VK_SAMPLE_COUNT_1_BIT, VEL_FORMAT,
                    VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT)) return 0;
    CHECK(vkCreateFramebuffer(g_dev, &fi, NULL, &g_vel_fb));
    return 1;
}
static void enh_destroy_images(void)
{
    if (g_vel_fb) vkDestroyFramebuffer(g_dev, g_vel_fb, NULL);
    if (g_vel_view) { vkDestroyImageView(g_dev, g_vel_view, NULL); vkDestroyImage(g_dev, g_vel, NULL); vkFreeMemory(g_dev, g_vel_mem, NULL); }
    g_vel_fb = VK_NULL_HANDLE; g_vel_view = VK_NULL_HANDLE;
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
            if (!d->prev || d->prev > f->nprev_worlds || d->pass != view || !d->index_count || (d->flags & VKR_LINES)) continue;
            memcpy(push.world, d->world, 64);
            memcpy(push.prev, f->prev_worlds[d->prev - 1], 64);
            push.prev[3] = d->depth_min; push.prev[7] = d->depth_max > d->depth_min ? d->depth_max : 1.0f; /* (read and cleared by motion.vert) */
            vkCmdPushConstants(cmd, g_layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
            vkCmdDrawIndexed(cmd, d->index_count, 1, d->first_index, 0, 0);
        }
        g_last_valid = 0; /* (another block in the push range: the next draw's is sent again) */
    }
    vkCmdEndRenderPass(cmd);
    g_motion_drawn = 1;
}
