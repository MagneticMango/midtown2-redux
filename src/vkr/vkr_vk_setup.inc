/* Part of vkr_vk.c (included there, shares its state): the swapchain and the images that
 * go with the window's size, the pipelines, the shadow map, the reflection probe's map and
 * the 2D layer's image. */

/* Point every frame slot's descriptors at the images the passes after the scene read: the
 * scene's depth and the ambient occlusion. Called when those images are (re)made. */
static void write_scene_views(void)
{
    int i;
    if (!g_set0[0] || !g_hdr_depth_view || !g_hdr_view) return;
    for (i = 0; i < SLOTS; i++) {
        VkDescriptorImageInfo di = { g_ov_sampler, g_hdr_depth_view, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL };
        VkDescriptorImageInfo ai = { g_ov_sampler, g_ao_view ? g_ao_view : g_hdr_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL }; /* without the pass: any image, it is not read */
        VkDescriptorImageInfo ri = { g_ov_sampler, g_refl_view ? g_refl_view : g_hdr_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
        VkDescriptorImageInfo vi = { g_ov_sampler, g_vel_view ? g_vel_view : g_hdr_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
        VkWriteDescriptorSet wv = { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_set0[i], .dstBinding = 8, .descriptorCount = 1,
              .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &vi };
        VkWriteDescriptorSet wr[3] = {
            { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_set0[i], .dstBinding = 3, .descriptorCount = 1,
              .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &di },
            { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_set0[i], .dstBinding = 4, .descriptorCount = 1,
              .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ai },
            { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_set0[i], .dstBinding = 5, .descriptorCount = 1,
              .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ri } };
        vkUpdateDescriptorSets(g_dev, 3, wr, 0, NULL);
        vkUpdateDescriptorSets(g_dev, 1, &wv, 0, NULL);
        wr[0].dstSet = wr[1].dstSet = wr[2].dstSet = g_set0_env[i];
        vkUpdateDescriptorSets(g_dev, 3, wr, 0, NULL);
        /* the probe's set does not name the motion target: the motion pass draws into it with that set bound */
        vi.imageView = g_hdr_view; wv.dstSet = g_set0_env[i];
        vkUpdateDescriptorSets(g_dev, 1, &wv, 0, NULL);
        {   /* the last frame's smoothed picture: the frame in slot i draws into image i and reads the other (research 86) */
            VkDescriptorImageInfo hi = { g_env_sampler, g_taa_view[i ^ 1] ? g_taa_view[i ^ 1] : g_hdr_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
            VkWriteDescriptorSet wh = { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_set0[i], .dstBinding = 9, .descriptorCount = 1,
                  .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &hi };
            vkUpdateDescriptorSets(g_dev, 1, &wh, 0, NULL);
            hi.imageView = g_hdr_view; wh.dstSet = g_set0_env[i];
            vkUpdateDescriptorSets(g_dev, 1, &wh, 0, NULL);
        }
    }
}

static void destroy_swapchain_parts(void)
{
    uint32_t i;
    if (g_low_fb) { vkDestroyFramebuffer(g_dev, g_low_fb, NULL); g_low_fb = VK_NULL_HANDLE; }
    if (g_low_view) { vkDestroyImageView(g_dev, g_low_view, NULL); vkDestroyImage(g_dev, g_low, NULL); vkFreeMemory(g_dev, g_low_mem, NULL); g_low_view = VK_NULL_HANDLE; }
    for (i = 0; i < g_nimages; i++) {
        if (g_fbs[i]) vkDestroyFramebuffer(g_dev, g_fbs[i], NULL);
        if (g_views[i]) vkDestroyImageView(g_dev, g_views[i], NULL);
        g_fbs[i] = VK_NULL_HANDLE; g_views[i] = VK_NULL_HANDLE;
    }
    if (g_depth_view) { vkDestroyImageView(g_dev, g_depth_view, NULL); vkDestroyImage(g_dev, g_depth, NULL); vkFreeMemory(g_dev, g_depth_mem, NULL); }
    if (g_msaa_view) { vkDestroyImageView(g_dev, g_msaa_view, NULL); vkDestroyImage(g_dev, g_msaa, NULL); vkFreeMemory(g_dev, g_msaa_mem, NULL); }
    if (g_hdr_fb) vkDestroyFramebuffer(g_dev, g_hdr_fb, NULL);
    if (g_ao_fb) vkDestroyFramebuffer(g_dev, g_ao_fb, NULL);
    if (g_refl_fb) vkDestroyFramebuffer(g_dev, g_refl_fb, NULL);
    if (g_refl_view) { vkDestroyImageView(g_dev, g_refl_view, NULL); vkDestroyImage(g_dev, g_refl, NULL); vkFreeMemory(g_dev, g_refl_mem, NULL); }
    g_refl_fb = VK_NULL_HANDLE; g_refl_view = VK_NULL_HANDLE;
    if (g_ao_view) { vkDestroyImageView(g_dev, g_ao_view, NULL); vkDestroyImage(g_dev, g_ao, NULL); vkFreeMemory(g_dev, g_ao_mem, NULL); }
    if (g_hdr_depth_view) { vkDestroyImageView(g_dev, g_hdr_depth_view, NULL); vkDestroyImage(g_dev, g_hdr_depth, NULL); vkFreeMemory(g_dev, g_hdr_depth_mem, NULL); }
    g_ao_fb = VK_NULL_HANDLE; g_ao_view = VK_NULL_HANDLE; g_hdr_depth_view = VK_NULL_HANDLE;
    enh_destroy_images();
    if (g_hdr_view) { vkDestroyImageView(g_dev, g_hdr_view, NULL); vkDestroyImage(g_dev, g_hdr, NULL); vkFreeMemory(g_dev, g_hdr_mem, NULL); }
    if (g_hdr_ms_view) { vkDestroyImageView(g_dev, g_hdr_ms_view, NULL); vkDestroyImage(g_dev, g_hdr_ms, NULL); vkFreeMemory(g_dev, g_hdr_ms_mem, NULL); }
    g_hdr_fb = VK_NULL_HANDLE; g_hdr_view = VK_NULL_HANDLE; g_hdr_ms_view = VK_NULL_HANDLE;
    g_depth_view = VK_NULL_HANDLE;
    g_msaa_view = VK_NULL_HANDLE;
    g_nimages = 0;
}

static int make_swapchain(uint32_t w, uint32_t h)
{
    VkSurfaceCapabilitiesKHR caps;
    VkSwapchainKHR old = g_swap;
    VkSwapchainCreateInfoKHR si = { .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
    uint32_t i;
    vkDeviceWaitIdle(g_dev);
    destroy_swapchain_parts();
    CHECK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(g_phys, g_surface, &caps));
    g_swap_extent = caps.currentExtent;
    if (g_swap_extent.width == 0xFFFFFFFFu) { g_swap_extent.width = w; g_swap_extent.height = h; }
    if (g_swap_extent.width == 0 || g_swap_extent.height == 0) return 0;
    g_extent = g_swap_extent;
    g_low_on = g_pass_low && g_want_w >= 320 && g_want_h >= 240 && (g_copy_always || g_want_w != g_swap_extent.width || g_want_h != g_swap_extent.height) &&
               g_want_w <= 8192 && g_want_h <= 8192 && (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    if (g_low_on) { g_extent.width = g_want_w; g_extent.height = g_want_h; }
    si.surface = g_surface;
    si.minImageCount = caps.minImageCount + 1;
    if (caps.maxImageCount && si.minImageCount > caps.maxImageCount) si.minImageCount = caps.maxImageCount;
    if (si.minImageCount > 8) si.minImageCount = 8;
    si.imageFormat = g_sfmt.format;
    si.imageColorSpace = g_sfmt.colorSpace;
    si.imageExtent = g_swap_extent;
    si.imageArrayLayers = 1;
    si.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | (g_low_on ? VK_IMAGE_USAGE_TRANSFER_DST_BIT : 0);
    si.preTransform = caps.currentTransform;
    si.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    si.presentMode = g_pmode;
    si.clipped = VK_TRUE;
    si.oldSwapchain = old;
    CHECK(vkCreateSwapchainKHR(g_dev, &si, NULL, &g_swap));
    if (old) vkDestroySwapchainKHR(g_dev, old, NULL);
    g_nimages = 8;
    CHECK(vkGetSwapchainImagesKHR(g_dev, g_swap, &g_nimages, g_images));
    if (!make_image(&g_depth, &g_depth_mem, &g_depth_view, g_extent.width, g_extent.height, 1, g_samples, g_dfmt,
                    VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_IMAGE_ASPECT_DEPTH_BIT)) return 0;
    if (g_samples != VK_SAMPLE_COUNT_1_BIT &&
        !make_image(&g_msaa, &g_msaa_mem, &g_msaa_view, g_extent.width, g_extent.height, 1, g_samples, g_sfmt.format,
                    VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, VK_IMAGE_ASPECT_COLOR_BIT)) return 0;
    for (i = 0; i < g_nimages; i++) {
        VkImageViewCreateInfo vi = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = g_images[i],
            .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = g_sfmt.format, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
        VkImageView att[3];
        VkFramebufferCreateInfo fi = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = g_pass,
            .attachmentCount = g_samples != VK_SAMPLE_COUNT_1_BIT ? 3 : 2,
            .pAttachments = att, .width = g_extent.width, .height = g_extent.height, .layers = 1 };
        if (g_low_on) continue; /* nothing is drawn into the swapchain's images directly */
        CHECK(vkCreateImageView(g_dev, &vi, NULL, &g_views[i]));
        if (g_samples != VK_SAMPLE_COUNT_1_BIT) { att[0] = g_msaa_view; att[1] = g_depth_view; att[2] = g_views[i]; }
        else { att[0] = g_views[i]; att[1] = g_depth_view; }
        CHECK(vkCreateFramebuffer(g_dev, &fi, NULL, &g_fbs[i]));
    }
    if (g_low_on) {
        VkImageView att[3];
        VkFramebufferCreateInfo fi = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = g_pass_low,
            .attachmentCount = g_samples != VK_SAMPLE_COUNT_1_BIT ? 3 : 2, .pAttachments = att, .width = g_extent.width, .height = g_extent.height, .layers = 1 };
        if (!make_image(&g_low, &g_low_mem, &g_low_view, g_extent.width, g_extent.height, 1, VK_SAMPLE_COUNT_1_BIT, g_sfmt.format,
                        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, VK_IMAGE_ASPECT_COLOR_BIT)) return 0;
        if (g_samples != VK_SAMPLE_COUNT_1_BIT) { att[0] = g_msaa_view; att[1] = g_depth_view; att[2] = g_low_view; }
        else { att[0] = g_low_view; att[1] = g_depth_view; }
        CHECK(vkCreateFramebuffer(g_dev, &fi, NULL, &g_low_fb));
    }
    if (g_hdr_pass) { /* the modern mode's target; without it that mode is simply not offered */
        int msaa = g_samples != VK_SAMPLE_COUNT_1_BIT;
        VkImageView att[3];
        VkFramebufferCreateInfo fi = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = g_hdr_pass, .attachmentCount = msaa ? 3 : 2,
            .pAttachments = att, .width = g_extent.width, .height = g_extent.height, .layers = 1 };
        VkDescriptorSetAllocateInfo dai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = g_pool, .descriptorSetCount = 1, .pSetLayouts = &g_set1_layout };
        VkDescriptorImageInfo ii = { g_ov_sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
        VkWriteDescriptorSet wr = { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstBinding = 0, .descriptorCount = 1,
            .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii };
        if (!make_image(&g_hdr, &g_hdr_mem, &g_hdr_view, g_extent.width, g_extent.height, 1, VK_SAMPLE_COUNT_1_BIT, HDR_FORMAT,
                        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT)) return 0;
        if (msaa && !make_image(&g_hdr_ms, &g_hdr_ms_mem, &g_hdr_ms_view, g_extent.width, g_extent.height, 1, g_samples, HDR_FORMAT,
                                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, VK_IMAGE_ASPECT_COLOR_BIT)) return 0;
        /* its own depth image: kept after the scene and read by the ambient occlusion pass */
        if (!make_image(&g_hdr_depth, &g_hdr_depth_mem, &g_hdr_depth_view, g_extent.width, g_extent.height, 1, g_samples, g_dfmt,
                        VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_DEPTH_BIT)) return 0;
        if (msaa) { att[0] = g_hdr_ms_view; att[1] = g_hdr_depth_view; att[2] = g_hdr_view; }
        else { att[0] = g_hdr_view; att[1] = g_hdr_depth_view; }
        CHECK(vkCreateFramebuffer(g_dev, &fi, NULL, &g_hdr_fb));
        if (g_ao_pass) {
            VkFramebufferCreateInfo af = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = g_ao_pass, .attachmentCount = 1,
                .pAttachments = &g_ao_view, .width = g_extent.width, .height = g_extent.height, .layers = 1 };
            if (!make_image(&g_ao, &g_ao_mem, &g_ao_view, g_extent.width, g_extent.height, 1, VK_SAMPLE_COUNT_1_BIT, AO_FORMAT,
                            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT)) return 0;
            CHECK(vkCreateFramebuffer(g_dev, &af, NULL, &g_ao_fb));
        }
        if (g_refl_pass) {
            VkFramebufferCreateInfo rf = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = g_refl_pass, .attachmentCount = 1,
                .pAttachments = &g_refl_view, .width = g_extent.width, .height = g_extent.height, .layers = 1 };
            if (!make_image(&g_refl, &g_refl_mem, &g_refl_view, g_extent.width, g_extent.height, 1, VK_SAMPLE_COUNT_1_BIT, HDR_FORMAT,
                            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT)) return 0;
            CHECK(vkCreateFramebuffer(g_dev, &rf, NULL, &g_refl_fb));
        }
        if (!enh_images()) return 0;
        write_scene_views();
        if (!g_hdr_set) CHECK(vkAllocateDescriptorSets(g_dev, &dai, &g_hdr_set));
        ii.imageView = g_hdr_view;
        wr.dstSet = g_hdr_set;
        vkUpdateDescriptorSets(g_dev, 1, &wr, 0, NULL);
    }
    if (g_low_on) LOG("vkr: swapchain %ux%u, %u images; the picture is worked out at %ux%u and %s", g_swap_extent.width, g_swap_extent.height, g_nimages, g_extent.width, g_extent.height,
                      g_extent.width == g_swap_extent.width && g_extent.height == g_swap_extent.height ? "copied into the window's image (CopyToWindow=1)" :
                      g_extent.width > g_swap_extent.width || g_extent.height > g_swap_extent.height ? "made smaller into the window" : "stretched");
    else LOG("vkr: swapchain %ux%u, %u images", g_extent.width, g_extent.height, g_nimages);
    LOG("vkr: window surface: asked %ux%u, the surface says %ux%u (least %ux%u, most %ux%u), %u to %u images, transform %u, alpha modes %x, uses %x",
        w, h, caps.currentExtent.width, caps.currentExtent.height, caps.minImageExtent.width, caps.minImageExtent.height, caps.maxImageExtent.width, caps.maxImageExtent.height,
        caps.minImageCount, caps.maxImageCount, (unsigned)caps.currentTransform, (unsigned)caps.supportedCompositeAlpha, (unsigned)caps.supportedUsageFlags);
    return 1;
}

/* modern: 0 the original look, 1 the modern scene, 2 the modern shaders for the sky map (no depth, one sample) */
static int make_pipeline(int key, VkPipeline *out, int modern)
{
    int blend = key % 3, no_ztest = (key / 3) & 1, no_zwrite = (key / 6) & 1, cull = (key / 12) % 3, lines = key / 36;
    VkPipelineShaderStageCreateInfo stages[2] = {
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = modern ? g_mvs : g_vs, .pName = "main" },
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = modern ? g_mfs : g_fs, .pName = "main" } };
    VkVertexInputBindingDescription bind = { 0, sizeof(vkr_vertex), VK_VERTEX_INPUT_RATE_VERTEX };
    VkVertexInputAttributeDescription attrs[4] = {
        { 0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(vkr_vertex, pos) }, { 1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(vkr_vertex, normal) },
        { 2, 0, VK_FORMAT_B8G8R8A8_UNORM, offsetof(vkr_vertex, bgra) }, { 3, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(vkr_vertex, uv) } };
    VkPipelineVertexInputStateCreateInfo vin = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
        .vertexBindingDescriptionCount = 1, .pVertexBindingDescriptions = &bind, .vertexAttributeDescriptionCount = 4, .pVertexAttributeDescriptions = attrs };
    VkPipelineInputAssemblyStateCreateInfo ia = { .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = lines ? VK_PRIMITIVE_TOPOLOGY_LINE_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
    VkPipelineViewportStateCreateInfo vp = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1 };
    /* The viewport is flipped (negative height), so what is clockwise on screen is
     * clockwise for Vulkan too. Front = counter-clockwise; cull back drops clockwise. */
    VkPipelineRasterizationStateCreateInfo rs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode = VK_POLYGON_MODE_FILL, .frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE, .lineWidth = 1.0f,
        .cullMode = cull == 1 ? VK_CULL_MODE_BACK_BIT : cull == 2 ? VK_CULL_MODE_FRONT_BIT : VK_CULL_MODE_NONE,
        .depthBiasEnable = VK_TRUE /* amount set per draw, zero for most */ };
    VkPipelineMultisampleStateCreateInfo ms = { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = modern == 2 ? VK_SAMPLE_COUNT_1_BIT : g_samples };
    VkPipelineDepthStencilStateCreateInfo ds = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
        .depthTestEnable = !no_ztest, .depthWriteEnable = !no_ztest && !no_zwrite, .depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL };
    VkPipelineColorBlendAttachmentState att = { .colorWriteMask = 0xF, .blendEnable = blend != 0,
        .srcColorBlendFactor = blend == 1 ? VK_BLEND_FACTOR_SRC_ALPHA : VK_BLEND_FACTOR_ONE,
        .dstColorBlendFactor = blend == 1 ? VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA : VK_BLEND_FACTOR_ONE, .colorBlendOp = VK_BLEND_OP_ADD,
        .srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE, .dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO, .alphaBlendOp = VK_BLEND_OP_ADD };
    VkPipelineColorBlendStateCreateInfo cb = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &att };
    VkDynamicState dyn[3] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_DEPTH_BIAS };
    VkPipelineDynamicStateCreateInfo dy = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = 3, .pDynamicStates = dyn };
    VkGraphicsPipelineCreateInfo pi = { .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .stageCount = 2, .pStages = stages,
        .pVertexInputState = &vin, .pInputAssemblyState = &ia, .pViewportState = &vp, .pRasterizationState = &rs, .pMultisampleState = &ms,
        .pDepthStencilState = &ds, .pColorBlendState = &cb, .pDynamicState = &dy, .layout = g_layout, .renderPass = modern == 2 ? g_env_pass : modern ? g_hdr_pass : g_pass };
    if (modern && blend == 1 && g_dual_blend) { /* the shader hands over what to add and, per channel, how much to cover */
        att.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
        att.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC1_COLOR;
    }
    if (modern) {
        /* The modern target's alpha says how mirror-like each pixel is (for the reflection
         * pass). A blended layer lays its own value over what is behind by its amount; where
         * that cannot be told apart from the colour's amount, and for added light, alpha stays. */
        if (blend == 1 && g_dual_blend) { att.srcAlphaBlendFactor = VK_BLEND_FACTOR_SRC1_ALPHA; att.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA; }
        else if (blend != 0) { att.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO; att.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE; }
    }
    CHECK(vkCreateGraphicsPipelines(g_dev, VK_NULL_HANDLE, 1, &pi, NULL, out));
    return 1;
}

static int make_shadow_pipeline(void)
{
    VkPipelineShaderStageCreateInfo stages[2] = {
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = g_shadow_vs, .pName = "main" },
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = g_shadow_fs, .pName = "main" } };
    VkVertexInputBindingDescription bind = { 0, sizeof(vkr_vertex), VK_VERTEX_INPUT_RATE_VERTEX };
    VkVertexInputAttributeDescription attrs[2] = {
        { 0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(vkr_vertex, pos) }, { 3, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(vkr_vertex, uv) } };
    VkPipelineVertexInputStateCreateInfo vin = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
        .vertexBindingDescriptionCount = 1, .pVertexBindingDescriptions = &bind, .vertexAttributeDescriptionCount = 2, .pVertexAttributeDescriptions = attrs };
    VkPipelineInputAssemblyStateCreateInfo ia = { .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
    VkPipelineViewportStateCreateInfo vp = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1 };
    /* Both sides cast (the city's walls are single sheets). The bias pushes what is drawn a
     * little away from the sun, more on surfaces the light only grazes. */
    VkPipelineRasterizationStateCreateInfo rs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE, .lineWidth = 1.0f,
        .depthBiasEnable = VK_TRUE, .depthBiasConstantFactor = 1.5f, .depthBiasSlopeFactor = 2.0f };
    VkPipelineMultisampleStateCreateInfo ms = { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT };
    VkPipelineDepthStencilStateCreateInfo ds = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
        .depthTestEnable = VK_TRUE, .depthWriteEnable = VK_TRUE, .depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL };
    VkPipelineColorBlendStateCreateInfo cb = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    VkDynamicState dyn[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dy = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = 2, .pDynamicStates = dyn };
    VkGraphicsPipelineCreateInfo pi = { .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .stageCount = 2, .pStages = stages,
        .pVertexInputState = &vin, .pInputAssemblyState = &ia, .pViewportState = &vp, .pRasterizationState = &rs, .pMultisampleState = &ms,
        .pDepthStencilState = &ds, .pColorBlendState = &cb, .pDynamicState = &dy, .layout = g_layout, .renderPass = g_shadow_pass };
    CHECK(vkCreateGraphicsPipelines(g_dev, VK_NULL_HANDLE, 1, &pi, NULL, &g_shadow_pipe));
    return 1;
}

/* The shadow map: its image, pass and sampler. Made once; the size does not depend on the window. */
static int make_shadow_map(void)
{
    VkAttachmentDescription att = { .format = g_dfmt, .samples = VK_SAMPLE_COUNT_1_BIT, .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED, .finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL };
    VkAttachmentReference dref = { 0, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };
    VkSubpassDescription sub = { .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS, .pDepthStencilAttachment = &dref };
    VkSubpassDependency deps[2] = {
        { .srcSubpass = VK_SUBPASS_EXTERNAL, .dstSubpass = 0, .srcStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, .srcAccessMask = VK_ACCESS_SHADER_READ_BIT,
          .dstStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT, .dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT },
        { .srcSubpass = 0, .dstSubpass = VK_SUBPASS_EXTERNAL, .srcStageMask = VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT, .srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
          .dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT } };
    VkRenderPassCreateInfo rp = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .attachmentCount = 1, .pAttachments = &att,
        .subpassCount = 1, .pSubpasses = &sub, .dependencyCount = 2, .pDependencies = deps };
    VkFramebufferCreateInfo fi = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .attachmentCount = 1, .pAttachments = &g_shadow_view,
        .width = SHADOW_SIZE, .height = SHADOW_SIZE, .layers = 1 };
    VkFormatProperties fp;
    VkSamplerCreateInfo sc = { .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = VK_FILTER_NEAREST, .minFilter = VK_FILTER_NEAREST,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER, .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER, .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
        .borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE, .compareEnable = VK_TRUE, .compareOp = VK_COMPARE_OP_LESS_OR_EQUAL };
    vkGetPhysicalDeviceFormatProperties(g_phys, g_dfmt, &fp);
    if (fp.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) sc.magFilter = sc.minFilter = VK_FILTER_LINEAR; /* smooths each comparison */
    CHECK(vkCreateRenderPass(g_dev, &rp, NULL, &g_shadow_pass));
    if (!make_image(&g_shadow_img, &g_shadow_mem, &g_shadow_view, SHADOW_SIZE, SHADOW_SIZE, 1, VK_SAMPLE_COUNT_1_BIT, g_dfmt,
                    VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_DEPTH_BIT)) return 0;
    fi.renderPass = g_shadow_pass;
    CHECK(vkCreateFramebuffer(g_dev, &fi, NULL, &g_shadow_fb));
    CHECK(vkCreateSampler(g_dev, &sc, NULL, &g_shadow_sampler));
    return 1;
}

/* The sky map: its image, pass and sampler. Made once. */
static int make_env_map(void)
{
    VkAttachmentDescription att = { .format = HDR_FORMAT, .samples = VK_SAMPLE_COUNT_1_BIT, .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED, .finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkAttachmentDescription atts[2];
    VkAttachmentReference ref = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL }, zref = { 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };
    VkSubpassDescription sub = { .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS, .colorAttachmentCount = 1, .pColorAttachments = &ref, .pDepthStencilAttachment = &zref };
    VkImageView views[2];
    VkSubpassDependency deps[2] = {
        { .srcSubpass = VK_SUBPASS_EXTERNAL, .dstSubpass = 0, .srcStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
          .srcAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
          .dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
          .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT },
        { .srcSubpass = 0, .dstSubpass = VK_SUBPASS_EXTERNAL, .srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
          .dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT } };
    VkRenderPassCreateInfo rp = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .attachmentCount = 2, .pAttachments = atts,
        .subpassCount = 1, .pSubpasses = &sub, .dependencyCount = 2, .pDependencies = deps };
    VkFramebufferCreateInfo fi = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .attachmentCount = 2, .pAttachments = views,
        .width = ENV_FACE * 3, .height = ENV_FACE * 2, .layers = 1 };
    VkSamplerCreateInfo sc = { .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = VK_FILTER_LINEAR, .minFilter = VK_FILTER_LINEAR,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE };
    atts[0] = att;
    atts[1] = (VkAttachmentDescription){ .format = g_dfmt, .samples = VK_SAMPLE_COUNT_1_BIT, .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED, .finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };
    CHECK(vkCreateRenderPass(g_dev, &rp, NULL, &g_env_pass));
    atts[0].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD; atts[0].initialLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    atts[1].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    CHECK(vkCreateRenderPass(g_dev, &rp, NULL, &g_env_pass_keep));
    if (!make_image(&g_env_z, &g_env_z_mem, &g_env_z_view, ENV_FACE * 3, ENV_FACE * 2, 1, VK_SAMPLE_COUNT_1_BIT, g_dfmt,
                    VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_IMAGE_ASPECT_DEPTH_BIT)) return 0;
    if (!make_image(&g_env, &g_env_mem, &g_env_view, ENV_FACE * 3, ENV_FACE * 2, 1, VK_SAMPLE_COUNT_1_BIT, HDR_FORMAT,
                    VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT)) return 0;
    fi.renderPass = g_env_pass;
    views[0] = g_env_view; views[1] = g_env_z_view;
    CHECK(vkCreateFramebuffer(g_dev, &fi, NULL, &g_env_fb));
    CHECK(vkCreateSampler(g_dev, &sc, NULL, &g_env_sampler));
    return 1;
}

/* A pipeline that covers the picture without vertex data, in the window's pass: the 2D
 * layer's bands (post = 0) or the modern mode's last step (post = 1). */
/* post: 0 the 2D layer, 1 the final pass, 2 the ambient occlusion pass, 3 the reflection pass; the enhanced options'
 * (vkr_vk_post.inc): 4 the camera's motion, 5 the scene composed, 6 temporal smoothing, 7 their final pass;
 * (vkr_vk_post2.inc) 8 motion blur, 9 the bloom chain's halving, 10 its way back up.
 * The window's pass (with its samples): 0, 1, 7; the occlusion pass's shape: 2, 4; all others the reflection pass's. */
static int make_cover_pipeline(int post, VkPipeline *out)
{
    VkShaderModule fs[11] = { g_ov_fs, g_post_fs, g_ao_fs, g_refl_fs, g_mcam_fs, g_compose_fs, g_taa_fs, g_final_fs, g_mblur_fs, g_bdown_fs, g_bup_fs };
    int window = post == 0 || post == 1 || post == 7;
    VkPipelineShaderStageCreateInfo stages[2] = {
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = post ? g_post_vs : g_ov_vs, .pName = "main" },
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = post >= 0 && post < 11 ? fs[post] : VK_NULL_HANDLE, .pName = "main" } };
    VkPipelineVertexInputStateCreateInfo vin = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo ia = { .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = post ? VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP };
    VkPipelineViewportStateCreateInfo vp = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1 };
    VkPipelineRasterizationStateCreateInfo rs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE, .lineWidth = 1.0f };
    VkPipelineMultisampleStateCreateInfo ms = { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = window ? g_samples : VK_SAMPLE_COUNT_1_BIT };
    VkPipelineDepthStencilStateCreateInfo ds = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
    VkPipelineColorBlendAttachmentState att = { .colorWriteMask = 0xF };
    VkPipelineColorBlendStateCreateInfo cb = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &att };
    VkDynamicState dyn[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dy = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = 2, .pDynamicStates = dyn };
    VkGraphicsPipelineCreateInfo pi = { .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .stageCount = 2, .pStages = stages,
        .pVertexInputState = &vin, .pInputAssemblyState = &ia, .pViewportState = &vp, .pRasterizationState = &rs, .pMultisampleState = &ms,
        .pDepthStencilState = &ds, .pColorBlendState = &cb, .pDynamicState = &dy, .layout = g_layout, .renderPass = window ? g_pass : post == 2 || post == 4 ? g_ao_pass : g_refl_pass };
    if (post == 4) att.colorWriteMask = 0x3;
    if (!stages[1].module) return 0;
    CHECK(vkCreateGraphicsPipelines(g_dev, VK_NULL_HANDLE, 1, &pi, NULL, out));
    return 1;
}

/* The 2D layer's image, in the picture's size. */
static int fit_overlay(int w, int h)
{
    VkDescriptorSetAllocateInfo dai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = g_pool, .descriptorSetCount = 1, .pSetLayouts = &g_set1_layout };
    VkDescriptorImageInfo ii = { g_ov_sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkWriteDescriptorSet wr = { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstBinding = 0, .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii };
    if (g_ov_view && g_ov_w == w && g_ov_h == h) return 1;
    vkDeviceWaitIdle(g_dev);
    if (g_ov_view) { vkDestroyImageView(g_dev, g_ov_view, NULL); vkDestroyImage(g_dev, g_ov_img, NULL); vkFreeMemory(g_dev, g_ov_mem, NULL); g_ov_view = VK_NULL_HANDLE; }
    if (!make_image(&g_ov_img, &g_ov_mem, &g_ov_view, (uint32_t)w, (uint32_t)h, 1, VK_SAMPLE_COUNT_1_BIT, VK_FORMAT_R8G8B8A8_UNORM,
                    VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT)) return 0;
    if (!g_ov_set) CHECK(vkAllocateDescriptorSets(g_dev, &dai, &g_ov_set));
    ii.imageView = g_ov_view;
    wr.dstSet = g_ov_set;
    vkUpdateDescriptorSets(g_dev, 1, &wr, 0, NULL);
    g_ov_w = w; g_ov_h = h; g_ov_ready = 0;
    return 1;
}

static int pipeline_key(uint32_t flags)
{
    int blend = (flags & VKR_BLEND_ADD) ? 2 : (flags & VKR_BLEND_ALPHA) ? 1 : 0;
    int cull = (flags & VKR_CULL_CW) ? 1 : (flags & VKR_CULL_CCW) ? 2 : 0;
    return blend + 3 * ((flags & VKR_NO_ZTEST) ? 1 : 0) + 6 * ((flags & VKR_NO_ZWRITE) ? 1 : 0) + 12 * cull + 36 * ((flags & VKR_LINES) ? 1 : 0);
}
