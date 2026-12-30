#pragma once

#ifdef HAUZER_HAS_OPENXR

#include "vr_shaders.h"
#include "vr_stereo_math.h"

#include <algorithm>
#include <cstring>
#include <vector>

#include <vulkan/vulkan.h>
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

namespace hauzer::xr {

// Full dual-eye stereoscopic Vulkan 3D projection renderer for OpenXR.
// Renders the curved 640x480 upscaled game portal inside a 3D gothic mansion
// sanctuary with real-time 6DoF dynamic lantern lighting and depth testing.
class VrVulkanStereo {
public:
    static constexpr uint32_t kGameW = 640;
    static constexpr uint32_t kGameH = 480;

    bool init(XrInstance instance, XrSystemId system_id, XrSession session,
              VkPhysicalDevice phys, VkDevice device, uint32_t queue_family,
              VkFormat color_fmt) {
        phys_ = phys;
        device_ = device;
        color_fmt_ = color_fmt;

        // 1. Query stereo view configuration recommended sizes.
        uint32_t view_count = 0;
        if (XR_FAILED(xrEnumerateViewConfigurationViews(instance, system_id,
                XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, &view_count, nullptr)) ||
            view_count < 2) {
            return false;
        }
        std::vector<XrViewConfigurationView> vcfg(view_count, {XR_TYPE_VIEW_CONFIGURATION_VIEW});
        if (XR_FAILED(xrEnumerateViewConfigurationViews(instance, system_id,
                XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, view_count, &view_count, vcfg.data()))) {
            return false;
        }
        // Cap eye resolution at 1440x1440 for crisp 72/90 Hz Quest 3 performance.
        eye_w_ = std::min(vcfg[0].recommendedImageRectWidth, 1440u);
        eye_h_ = std::min(vcfg[0].recommendedImageRectHeight, 1440u);

        // 2. Create per-eye OpenXR color swapchains.
        for (int e = 0; e < 2; ++e) {
            XrSwapchainCreateInfo swci{XR_TYPE_SWAPCHAIN_CREATE_INFO};
            swci.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
            swci.format = static_cast<int64_t>(color_fmt_);
            swci.sampleCount = 1;
            swci.width = eye_w_;
            swci.height = eye_h_;
            swci.faceCount = 1;
            swci.arraySize = 1;
            swci.mipCount = 1;
            if (XR_FAILED(xrCreateSwapchain(session, &swci, &eye_swapchains_[e]))) {
                destroy();
                return false;
            }
            uint32_t n = 0;
            xrEnumerateSwapchainImages(eye_swapchains_[e], 0, &n, nullptr);
            eye_images_[e].assign(n, {XR_TYPE_SWAPCHAIN_IMAGE_VULKAN_KHR});
            xrEnumerateSwapchainImages(eye_swapchains_[e], n, &n,
                reinterpret_cast<XrSwapchainImageBaseHeader*>(eye_images_[e].data()));
        }

        // 3. Create shared depth image (VK_FORMAT_D32_SFLOAT).
        if (!create_image(eye_w_, eye_h_, VK_FORMAT_D32_SFLOAT,
                          VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
                          VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                          depth_img_, depth_mem_) ||
            !create_image_view(depth_img_, VK_FORMAT_D32_SFLOAT, VK_IMAGE_ASPECT_DEPTH_BIT, depth_view_)) {
            destroy();
            return false;
        }

        // 4. Create 640x480 sampled game texture.
        if (!create_image(kGameW, kGameH, color_fmt_,
                          VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                          VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                          game_img_, game_mem_) ||
            !create_image_view(game_img_, color_fmt_, VK_IMAGE_ASPECT_COLOR_BIT, game_view_)) {
            destroy();
            return false;
        }

        VkSamplerCreateInfo sci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        sci.magFilter = VK_FILTER_LINEAR;
        sci.minFilter = VK_FILTER_LINEAR;
        sci.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sci.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        if (vkCreateSampler(device_, &sci, nullptr, &game_sampler_) != VK_SUCCESS) {
            destroy();
            return false;
        }

        // 5. Create RenderPass.
        VkAttachmentDescription atts[2]{};
        atts[0].format = color_fmt_;
        atts[0].samples = VK_SAMPLE_COUNT_1_BIT;
        atts[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        atts[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        atts[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        atts[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        atts[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        atts[0].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

        atts[1].format = VK_FORMAT_D32_SFLOAT;
        atts[1].samples = VK_SAMPLE_COUNT_1_BIT;
        atts[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        atts[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        atts[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        atts[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        atts[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        atts[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

        VkAttachmentReference color_ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkAttachmentReference depth_ref{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription subpass{};
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &color_ref;
        subpass.pDepthStencilAttachment = &depth_ref;

        VkRenderPassCreateInfo rpci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        rpci.attachmentCount = 2;
        rpci.pAttachments = atts;
        rpci.subpassCount = 1;
        rpci.pSubpasses = &subpass;
        if (vkCreateRenderPass(device_, &rpci, nullptr, &render_pass_) != VK_SUCCESS) {
            destroy();
            return false;
        }

        // 6. Create per-eye image views and framebuffers.
        for (int e = 0; e < 2; ++e) {
            eye_views_[e].resize(eye_images_[e].size(), VK_NULL_HANDLE);
            eye_fbs_[e].resize(eye_images_[e].size(), VK_NULL_HANDLE);
            for (size_t i = 0; i < eye_images_[e].size(); ++i) {
                if (!create_image_view(eye_images_[e][i].image, color_fmt_,
                                       VK_IMAGE_ASPECT_COLOR_BIT, eye_views_[e][i])) {
                    destroy();
                    return false;
                }
                VkImageView fb_atts[2] = {eye_views_[e][i], depth_view_};
                VkFramebufferCreateInfo fbci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
                fbci.renderPass = render_pass_;
                fbci.attachmentCount = 2;
                fbci.pAttachments = fb_atts;
                fbci.width = eye_w_;
                fbci.height = eye_h_;
                fbci.layers = 1;
                if (vkCreateFramebuffer(device_, &fbci, nullptr, &eye_fbs_[e][i]) != VK_SUCCESS) {
                    destroy();
                    return false;
                }
            }
        }

        // 7. Descriptors (binding 0 = combined image sampler for game texture).
        VkDescriptorSetLayoutBinding dslb{};
        dslb.binding = 0;
        dslb.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        dslb.descriptorCount = 1;
        dslb.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        VkDescriptorSetLayoutCreateInfo dslci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        dslci.bindingCount = 1;
        dslci.pBindings = &dslb;
        if (vkCreateDescriptorSetLayout(device_, &dslci, nullptr, &desc_layout_) != VK_SUCCESS) {
            destroy();
            return false;
        }

        VkDescriptorPoolSize dps{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1};
        VkDescriptorPoolCreateInfo dpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        dpci.maxSets = 1;
        dpci.poolSizeCount = 1;
        dpci.pPoolSizes = &dps;
        if (vkCreateDescriptorPool(device_, &dpci, nullptr, &desc_pool_) != VK_SUCCESS) {
            destroy();
            return false;
        }

        VkDescriptorSetAllocateInfo dsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        dsai.descriptorPool = desc_pool_;
        dsai.descriptorSetCount = 1;
        dsai.pSetLayouts = &desc_layout_;
        if (vkAllocateDescriptorSets(device_, &dsai, &desc_set_) != VK_SUCCESS) {
            destroy();
            return false;
        }

        VkDescriptorImageInfo dii{};
        dii.sampler = game_sampler_;
        dii.imageView = game_view_;
        dii.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        VkWriteDescriptorSet wds{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        wds.dstSet = desc_set_;
        wds.dstBinding = 0;
        wds.descriptorCount = 1;
        wds.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        wds.pImageInfo = &dii;
        vkUpdateDescriptorSets(device_, 1, &wds, 0, nullptr);

        // 8. Pipeline layout + Graphics pipeline from embedded SPIR-V.
        VkPushConstantRange pcr{};
        pcr.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        pcr.offset = 0;
        pcr.size = sizeof(VrPushConstants);

        VkPipelineLayoutCreateInfo plci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        plci.setLayoutCount = 1;
        plci.pSetLayouts = &desc_layout_;
        plci.pushConstantRangeCount = 1;
        plci.pPushConstantRanges = &pcr;
        if (vkCreatePipelineLayout(device_, &plci, nullptr, &pipe_layout_) != VK_SUCCESS) {
            destroy();
            return false;
        }

        VkShaderModule vert_mod = VK_NULL_HANDLE;
        VkShaderModule frag_mod = VK_NULL_HANDLE;
        VkShaderModuleCreateInfo vsm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        vsm.codeSize = sizeof(shaders::kVrSceneVertSpv);
        vsm.pCode = shaders::kVrSceneVertSpv;
        VkShaderModuleCreateInfo fsm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        fsm.codeSize = sizeof(shaders::kVrSceneFragSpv);
        fsm.pCode = shaders::kVrSceneFragSpv;
        if (vkCreateShaderModule(device_, &vsm, nullptr, &vert_mod) != VK_SUCCESS ||
            vkCreateShaderModule(device_, &fsm, nullptr, &frag_mod) != VK_SUCCESS) {
            if (vert_mod) vkDestroyShaderModule(device_, vert_mod, nullptr);
            if (frag_mod) vkDestroyShaderModule(device_, frag_mod, nullptr);
            destroy();
            return false;
        }

        VkPipelineShaderStageCreateInfo stages[2]{};
        stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = vert_mod;
        stages[0].pName = "main";
        stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = frag_mod;
        stages[1].pName = "main";

        VkVertexInputBindingDescription bind{0, sizeof(VrVertex), VK_VERTEX_INPUT_RATE_VERTEX};
        VkVertexInputAttributeDescription attr[4]{
            {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(VrVertex, pos)},
            {1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(VrVertex, normal)},
            {2, 0, VK_FORMAT_R32G32_SFLOAT,    offsetof(VrVertex, uv)},
            {3, 0, VK_FORMAT_R32_SFLOAT,       offsetof(VrVertex, material)},
        };
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vi.vertexBindingDescriptionCount = 1;
        vi.pVertexBindingDescriptions = &bind;
        vi.vertexAttributeDescriptionCount = 4;
        vi.pVertexAttributeDescriptions = attr;

        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

        VkViewport vp{0.0f, 0.0f, static_cast<float>(eye_w_), static_cast<float>(eye_h_), 0.0f, 1.0f};
        VkRect2D sc{{0, 0}, {eye_w_, eye_h_}};
        VkPipelineViewportStateCreateInfo vps{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vps.viewportCount = 1;
        vps.pViewports = &vp;
        vps.scissorCount = 1;
        vps.pScissors = &sc;

        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL;
        rs.cullMode = VK_CULL_MODE_NONE;
        rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        rs.lineWidth = 1.0f;

        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.depthTestEnable = VK_TRUE;
        ds.depthWriteEnable = VK_TRUE;
        ds.depthCompareOp = VK_COMPARE_OP_LESS;

        VkPipelineColorBlendAttachmentState cba{};
        cba.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                             VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = 1;
        cb.pAttachments = &cba;

        VkGraphicsPipelineCreateInfo gpci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        gpci.stageCount = 2;
        gpci.pStages = stages;
        gpci.pVertexInputState = &vi;
        gpci.pInputAssemblyState = &ia;
        gpci.pViewportState = &vps;
        gpci.pRasterizationState = &rs;
        gpci.pMultisampleState = &ms;
        gpci.pDepthStencilState = &ds;
        gpci.pColorBlendState = &cb;
        gpci.layout = pipe_layout_;
        gpci.renderPass = render_pass_;
        VkResult pres = vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &gpci, nullptr, &pipeline_);
        vkDestroyShaderModule(device_, vert_mod, nullptr);
        vkDestroyShaderModule(device_, frag_mod, nullptr);
        if (pres != VK_SUCCESS) {
            destroy();
            return false;
        }

        // 9. Allocate dynamic host-visible vertex & index buffers (supports both the
        // gothic sanctuary portal and live 3D room polygon streams up to 8,192 verts).
        constexpr size_t kMaxVerts = 8192;
        constexpr size_t kMaxIndices = 16384;
        if (!create_host_buffer(kMaxVerts * sizeof(VrVertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                                vert_buf_, vert_mem_, &vert_mapped_) ||
            !create_host_buffer(kMaxIndices * sizeof(uint16_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                                idx_buf_, idx_mem_, &idx_mapped_)) {
            destroy();
            return false;
        }
        std::vector<VrVertex> init_v;
        std::vector<uint16_t> init_i;
        build_vr_scene_mesh({0.0f, 0.0f, 0.0f}, 0.0f, init_v, init_i);
        ready_ = true;
        update_mesh(init_v, init_i);

        (void)queue_family;
        return true;
    }

    void update_mesh(const std::vector<VrVertex>& v, const std::vector<uint16_t>& i) {
        if (!ready_ || !vert_mapped_ || !idx_mapped_ || v.empty() || i.empty()) return;
        if (v.size() > 8192 || i.size() > 16384) return;
        std::memcpy(vert_mapped_, v.data(), v.size() * sizeof(VrVertex));
        std::memcpy(idx_mapped_, i.data(), i.size() * sizeof(uint16_t));
        index_count_ = static_cast<uint32_t>(i.size());
    }

    void rebuild_mesh(const Vec3& center, float yaw_rad) {
        if (!ready_) return;
        std::vector<VrVertex> v;
        std::vector<uint16_t> i;
        build_vr_scene_mesh(center, yaw_rad, v, i);
        update_mesh(v, i);
    }

    bool upload_game_texture(VkBuffer staging_buf, VkCommandBuffer cmd, VkFence fence, VkQueue queue) {
        if (!ready_) return false;
        vkResetCommandBuffer(cmd, 0);
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vkBeginCommandBuffer(cmd, &bi);

        VkImageMemoryBarrier to_dst{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        to_dst.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        to_dst.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        to_dst.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_dst.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_dst.image = game_img_;
        to_dst.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        to_dst.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             0, 0, nullptr, 0, nullptr, 1, &to_dst);

        VkBufferImageCopy region{};
        region.bufferRowLength = kGameW;
        region.bufferImageHeight = kGameH;
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageExtent = {kGameW, kGameH, 1};
        vkCmdCopyBufferToImage(cmd, staging_buf, game_img_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

        VkImageMemoryBarrier to_read{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        to_read.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        to_read.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        to_read.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_read.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_read.image = game_img_;
        to_read.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        to_read.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        to_read.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                             0, 0, nullptr, 0, nullptr, 1, &to_read);

        vkEndCommandBuffer(cmd);
        vkResetFences(device_, 1, &fence);
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &cmd;
        vkQueueSubmit(queue, 1, &si, fence);
        vkWaitForFences(device_, 1, &fence, VK_TRUE, UINT64_MAX);
        return true;
    }

    bool render_stereo_frame(XrSession session, XrSpace local_space, XrTime predicted_time,
                             const Vec3& head_pos, bool dynamic_lighting, float elapsed_sec,
                             VkCommandBuffer cmd, VkFence fence, VkQueue queue,
                             XrCompositionLayerProjectionView out_views[2],
                             XrCompositionLayerProjection& out_layer) {
        if (!ready_) return false;

        XrViewLocateInfo vli{XR_TYPE_VIEW_LOCATE_INFO};
        vli.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
        vli.displayTime = predicted_time;
        vli.space = local_space;
        XrViewState vs{XR_TYPE_VIEW_STATE};
        XrView xr_views[2] = {{XR_TYPE_VIEW}, {XR_TYPE_VIEW}};
        uint32_t count = 0;
        if (XR_FAILED(xrLocateViews(session, &vli, &vs, 2, &count, xr_views)) || count < 2) {
            return false;
        }

        for (int e = 0; e < 2; ++e) {
            uint32_t img_idx = 0;
            XrSwapchainImageAcquireInfo acq{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
            if (XR_FAILED(xrAcquireSwapchainImage(eye_swapchains_[e], &acq, &img_idx))) return false;
            XrSwapchainImageWaitInfo wi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
            wi.timeout = XR_INFINITE_DURATION;
            if (XR_FAILED(xrWaitSwapchainImage(eye_swapchains_[e], &wi))) {
                XrSwapchainImageReleaseInfo rel{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
                xrReleaseSwapchainImage(eye_swapchains_[e], &rel);
                return false;
            }

            Pose eye_pose{
                {xr_views[e].pose.orientation.x, xr_views[e].pose.orientation.y,
                 xr_views[e].pose.orientation.z, xr_views[e].pose.orientation.w},
                {xr_views[e].pose.position.x, xr_views[e].pose.position.y,
                 xr_views[e].pose.position.z},
            };
            Mat4 proj = make_vulkan_fov_projection(xr_views[e].fov.angleLeft, xr_views[e].fov.angleRight,
                                                   xr_views[e].fov.angleUp, xr_views[e].fov.angleDown);
            Mat4 view = make_view_matrix(eye_pose);

            VrPushConstants pc{};
            pc.mvp = mat4_mul(proj, view);
            pc.light_pos_and_intensity[0] = head_pos.x;
            pc.light_pos_and_intensity[1] = head_pos.y + 0.25f;
            pc.light_pos_and_intensity[2] = head_pos.z;
            pc.light_pos_and_intensity[3] = dynamic_lighting ? 1.0f : 0.0f;
            pc.time_and_params[0] = elapsed_sec;
            pc.time_and_params[1] = 0.2f;

            vkResetCommandBuffer(cmd, 0);
            VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
            bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
            vkBeginCommandBuffer(cmd, &bi);

            VkClearValue clears[2]{};
            clears[0].color = {{0.015f, 0.014f, 0.022f, 1.0f}};
            clears[1].depthStencil = {1.0f, 0};

            VkRenderPassBeginInfo rpbi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
            rpbi.renderPass = render_pass_;
            rpbi.framebuffer = eye_fbs_[e][img_idx];
            rpbi.renderArea = {{0, 0}, {eye_w_, eye_h_}};
            rpbi.clearValueCount = 2;
            rpbi.pClearValues = clears;
            vkCmdBeginRenderPass(cmd, &rpbi, VK_SUBPASS_CONTENTS_INLINE);

            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_layout_,
                                    0, 1, &desc_set_, 0, nullptr);
            vkCmdPushConstants(cmd, pipe_layout_,
                               VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                               0, sizeof(VrPushConstants), &pc);
            VkDeviceSize off = 0;
            vkCmdBindVertexBuffers(cmd, 0, 1, &vert_buf_, &off);
            vkCmdBindIndexBuffer(cmd, idx_buf_, 0, VK_INDEX_TYPE_UINT16);
            vkCmdDrawIndexed(cmd, index_count_, 1, 0, 0, 0);

            vkCmdEndRenderPass(cmd);
            vkEndCommandBuffer(cmd);

            vkResetFences(device_, 1, &fence);
            VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
            si.commandBufferCount = 1;
            si.pCommandBuffers = &cmd;
            vkQueueSubmit(queue, 1, &si, fence);
            vkWaitForFences(device_, 1, &fence, VK_TRUE, UINT64_MAX);

            XrSwapchainImageReleaseInfo rel{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
            xrReleaseSwapchainImage(eye_swapchains_[e], &rel);

            out_views[e] = {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW};
            out_views[e].pose = xr_views[e].pose;
            out_views[e].fov = xr_views[e].fov;
            out_views[e].subImage.swapchain = eye_swapchains_[e];
            out_views[e].subImage.imageRect = {{0, 0}, {static_cast<int32_t>(eye_w_),
                                                        static_cast<int32_t>(eye_h_)}};
            out_views[e].subImage.imageArrayIndex = 0;
        }

        out_layer = {XR_TYPE_COMPOSITION_LAYER_PROJECTION};
        out_layer.space = local_space;
        out_layer.viewCount = 2;
        out_layer.views = out_views;
        return true;
    }

    bool ready() const { return ready_; }
    uint32_t eye_width() const { return eye_w_; }
    uint32_t eye_height() const { return eye_h_; }

    void destroy() {
        if (device_ != VK_NULL_HANDLE) {
            vkDeviceWaitIdle(device_);
            for (int e = 0; e < 2; ++e) {
                for (auto fb : eye_fbs_[e]) if (fb) vkDestroyFramebuffer(device_, fb, nullptr);
                for (auto iv : eye_views_[e]) if (iv) vkDestroyImageView(device_, iv, nullptr);
                eye_fbs_[e].clear();
                eye_views_[e].clear();
                if (eye_swapchains_[e] != XR_NULL_HANDLE) {
                    xrDestroySwapchain(eye_swapchains_[e]);
                    eye_swapchains_[e] = XR_NULL_HANDLE;
                }
            }
            if (pipeline_) vkDestroyPipeline(device_, pipeline_, nullptr);
            if (pipe_layout_) vkDestroyPipelineLayout(device_, pipe_layout_, nullptr);
            if (desc_pool_) vkDestroyDescriptorPool(device_, desc_pool_, nullptr);
            if (desc_layout_) vkDestroyDescriptorSetLayout(device_, desc_layout_, nullptr);
            if (render_pass_) vkDestroyRenderPass(device_, render_pass_, nullptr);
            if (game_sampler_) vkDestroySampler(device_, game_sampler_, nullptr);
            if (game_view_) vkDestroyImageView(device_, game_view_, nullptr);
            if (game_img_) vkDestroyImage(device_, game_img_, nullptr);
            if (game_mem_) vkFreeMemory(device_, game_mem_, nullptr);
            if (depth_view_) vkDestroyImageView(device_, depth_view_, nullptr);
            if (depth_img_) vkDestroyImage(device_, depth_img_, nullptr);
            if (depth_mem_) vkFreeMemory(device_, depth_mem_, nullptr);
            if (vert_mapped_ && vert_mem_) vkUnmapMemory(device_, vert_mem_);
            if (idx_mapped_ && idx_mem_) vkUnmapMemory(device_, idx_mem_);
            if (vert_buf_) vkDestroyBuffer(device_, vert_buf_, nullptr);
            if (vert_mem_) vkFreeMemory(device_, vert_mem_, nullptr);
            if (idx_buf_) vkDestroyBuffer(device_, idx_buf_, nullptr);
            if (idx_mem_) vkFreeMemory(device_, idx_mem_, nullptr);
        }
        pipeline_ = VK_NULL_HANDLE;
        pipe_layout_ = VK_NULL_HANDLE;
        desc_pool_ = VK_NULL_HANDLE;
        desc_layout_ = VK_NULL_HANDLE;
        render_pass_ = VK_NULL_HANDLE;
        game_sampler_ = VK_NULL_HANDLE;
        game_view_ = VK_NULL_HANDLE;
        game_img_ = VK_NULL_HANDLE;
        game_mem_ = VK_NULL_HANDLE;
        depth_view_ = VK_NULL_HANDLE;
        depth_img_ = VK_NULL_HANDLE;
        depth_mem_ = VK_NULL_HANDLE;
        vert_buf_ = VK_NULL_HANDLE;
        vert_mem_ = VK_NULL_HANDLE;
        vert_mapped_ = nullptr;
        idx_buf_ = VK_NULL_HANDLE;
        idx_mem_ = VK_NULL_HANDLE;
        idx_mapped_ = nullptr;
        ready_ = false;
    }

private:
    uint32_t find_mem(uint32_t bits, VkMemoryPropertyFlags props) const {
        VkPhysicalDeviceMemoryProperties mp{};
        vkGetPhysicalDeviceMemoryProperties(phys_, &mp);
        for (uint32_t i = 0; i < mp.memoryTypeCount; ++i) {
            if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & props) == props) return i;
        }
        return UINT32_MAX;
    }

    bool create_image(uint32_t w, uint32_t h, VkFormat fmt, VkImageUsageFlags usage,
                      VkMemoryPropertyFlags props, VkImage& img, VkDeviceMemory& mem) {
        VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ici.imageType = VK_IMAGE_TYPE_2D;
        ici.format = fmt;
        ici.extent = {w, h, 1};
        ici.mipLevels = 1;
        ici.arrayLayers = 1;
        ici.samples = VK_SAMPLE_COUNT_1_BIT;
        ici.tiling = VK_IMAGE_TILING_OPTIMAL;
        ici.usage = usage;
        ici.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        if (vkCreateImage(device_, &ici, nullptr, &img) != VK_SUCCESS) return false;
        VkMemoryRequirements mr{};
        vkGetImageMemoryRequirements(device_, img, &mr);
        uint32_t idx = find_mem(mr.memoryTypeBits, props);
        if (idx == UINT32_MAX) return false;
        VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        mai.allocationSize = mr.size;
        mai.memoryTypeIndex = idx;
        if (vkAllocateMemory(device_, &mai, nullptr, &mem) != VK_SUCCESS) return false;
        vkBindImageMemory(device_, img, mem, 0);
        return true;
    }

    bool create_image_view(VkImage img, VkFormat fmt, VkImageAspectFlags aspect, VkImageView& view) {
        VkImageViewCreateInfo ivci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        ivci.image = img;
        ivci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        ivci.format = fmt;
        ivci.subresourceRange = {aspect, 0, 1, 0, 1};
        return vkCreateImageView(device_, &ivci, nullptr, &view) == VK_SUCCESS;
    }

    bool create_host_buffer(VkDeviceSize sz, VkBufferUsageFlags usage,
                            VkBuffer& buf, VkDeviceMemory& mem, void** mapped) {
        VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bci.size = sz;
        bci.usage = usage;
        bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        if (vkCreateBuffer(device_, &bci, nullptr, &buf) != VK_SUCCESS) return false;
        VkMemoryRequirements mr{};
        vkGetBufferMemoryRequirements(device_, buf, &mr);
        uint32_t idx = find_mem(mr.memoryTypeBits,
                                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        if (idx == UINT32_MAX) return false;
        VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        mai.allocationSize = mr.size;
        mai.memoryTypeIndex = idx;
        if (vkAllocateMemory(device_, &mai, nullptr, &mem) != VK_SUCCESS) return false;
        vkBindBufferMemory(device_, buf, mem, 0);
        vkMapMemory(device_, mem, 0, sz, 0, mapped);
        return true;
    }

    VkPhysicalDevice phys_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    VkFormat color_fmt_ = VK_FORMAT_R8G8B8A8_SRGB;
    uint32_t eye_w_ = 0, eye_h_ = 0;

    XrSwapchain eye_swapchains_[2] = {XR_NULL_HANDLE, XR_NULL_HANDLE};
    std::vector<XrSwapchainImageVulkanKHR> eye_images_[2];
    std::vector<VkImageView> eye_views_[2];
    std::vector<VkFramebuffer> eye_fbs_[2];

    VkImage depth_img_ = VK_NULL_HANDLE;
    VkDeviceMemory depth_mem_ = VK_NULL_HANDLE;
    VkImageView depth_view_ = VK_NULL_HANDLE;

    VkImage game_img_ = VK_NULL_HANDLE;
    VkDeviceMemory game_mem_ = VK_NULL_HANDLE;
    VkImageView game_view_ = VK_NULL_HANDLE;
    VkSampler game_sampler_ = VK_NULL_HANDLE;

    VkRenderPass render_pass_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout desc_layout_ = VK_NULL_HANDLE;
    VkDescriptorPool desc_pool_ = VK_NULL_HANDLE;
    VkDescriptorSet desc_set_ = VK_NULL_HANDLE;
    VkPipelineLayout pipe_layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;

    VkBuffer vert_buf_ = VK_NULL_HANDLE;
    VkDeviceMemory vert_mem_ = VK_NULL_HANDLE;
    void* vert_mapped_ = nullptr;
    VkBuffer idx_buf_ = VK_NULL_HANDLE;
    VkDeviceMemory idx_mem_ = VK_NULL_HANDLE;
    void* idx_mapped_ = nullptr;
    uint32_t index_count_ = 0;
    bool ready_ = false;
};

}  // namespace hauzer::xr

#endif  // HAUZER_HAS_OPENXR
