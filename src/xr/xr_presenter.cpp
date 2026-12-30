#include "xr_presenter.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#ifdef HAUZER_HAS_OPENXR
#ifdef __ANDROID__
#define XR_USE_PLATFORM_ANDROID
#include <jni.h>
#include <android/log.h>
#define XR_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "DoctorHauzerXR", __VA_ARGS__)
#define XR_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "DoctorHauzerXR", __VA_ARGS__)
#else
#define XR_LOGI(...) do { std::fprintf(stdout, "[XR] " __VA_ARGS__); std::fprintf(stdout, "\n"); } while (0)
#define XR_LOGE(...) do { std::fprintf(stderr, "[XR] " __VA_ARGS__); std::fprintf(stderr, "\n"); } while (0)
#endif
#define XR_USE_GRAPHICS_API_VULKAN
#include <vulkan/vulkan.h>
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include "vr_vulkan_stereo.h"
#endif

namespace hauzer::xr {

#ifdef HAUZER_HAS_OPENXR
namespace {

std::vector<std::string> split_ws(const std::string& s) {
    std::vector<std::string> out;
    std::istringstream iss(s);
    std::string tok;
    while (iss >> tok) out.push_back(tok);
    return out;
}

uint32_t find_memory_type(VkPhysicalDevice phys, uint32_t type_filter, VkMemoryPropertyFlags props) {
    VkPhysicalDeviceMemoryProperties mem{};
    vkGetPhysicalDeviceMemoryProperties(phys, &mem);
    for (uint32_t i = 0; i < mem.memoryTypeCount; ++i) {
        if ((type_filter & (1u << i)) && (mem.memoryTypes[i].propertyFlags & props) == props) {
            return i;
        }
    }
    return UINT32_MAX;
}

}  // namespace
#endif

struct XrPresenter::Impl {
#ifdef HAUZER_HAS_OPENXR
    static constexpr uint32_t kTexWidth = 640;
    static constexpr uint32_t kTexHeight = 480;

    XrInstance instance = XR_NULL_HANDLE;
    XrSystemId system_id = XR_NULL_SYSTEM_ID;
    XrSession session = XR_NULL_HANDLE;
    XrSpace local_space = XR_NULL_HANDLE;
    XrSpace view_space = XR_NULL_HANDLE;
    XrSwapchain quad_swapchain = XR_NULL_HANDLE;
    std::vector<XrSwapchainImageVulkanKHR> swapchain_images;
    bool has_cylinder_layer = false;
    ImmersiveCylinder cylinder{};
    HeadLookTracker head_look{};
    bool auto_recentered = false;
    VrVulkanStereo stereo{};
    float elapsed_sec = 0.0f;

    XrActionSet action_set = XR_NULL_HANDLE;
    XrAction act_move = XR_NULL_HANDLE;
    XrAction act_a = XR_NULL_HANDLE;
    XrAction act_b = XR_NULL_HANDLE;
    XrAction act_x = XR_NULL_HANDLE;
    XrAction act_y = XR_NULL_HANDLE;
    XrAction act_l = XR_NULL_HANDLE;
    XrAction act_r = XR_NULL_HANDLE;
    XrAction act_menu = XR_NULL_HANDLE;
    XrAction act_lgrip = XR_NULL_HANDLE;
    XrAction act_rgrip = XR_NULL_HANDLE;
    XrAction act_l3 = XR_NULL_HANDLE;
    XrAction act_r3 = XR_NULL_HANDLE;
    XrSessionState session_state = XR_SESSION_STATE_UNKNOWN;
    bool session_running = false;
    bool quad_uploaded = false;

    VkInstance vk_instance = VK_NULL_HANDLE;
    VkPhysicalDevice vk_phys = VK_NULL_HANDLE;
    VkDevice vk_device = VK_NULL_HANDLE;
    VkQueue vk_queue = VK_NULL_HANDLE;
    uint32_t vk_queue_family = 0;
    VkCommandPool vk_cmd_pool = VK_NULL_HANDLE;
    VkCommandBuffer vk_cmd_buf = VK_NULL_HANDLE;
    VkFence vk_fence = VK_NULL_HANDLE;
    VkBuffer staging_buf = VK_NULL_HANDLE;
    VkDeviceMemory staging_mem = VK_NULL_HANDLE;
    void* staging_mapped = nullptr;

    bool init_vulkan_and_session() {
        PFN_xrGetVulkanGraphicsRequirementsKHR pfnReqs = nullptr;
        PFN_xrGetVulkanInstanceExtensionsKHR pfnInstExt = nullptr;
        PFN_xrGetVulkanDeviceExtensionsKHR pfnDevExt = nullptr;
        PFN_xrGetVulkanGraphicsDeviceKHR pfnPhys = nullptr;
        xrGetInstanceProcAddr(instance, "xrGetVulkanGraphicsRequirementsKHR",
                              reinterpret_cast<PFN_xrVoidFunction*>(&pfnReqs));
        xrGetInstanceProcAddr(instance, "xrGetVulkanInstanceExtensionsKHR",
                              reinterpret_cast<PFN_xrVoidFunction*>(&pfnInstExt));
        xrGetInstanceProcAddr(instance, "xrGetVulkanDeviceExtensionsKHR",
                              reinterpret_cast<PFN_xrVoidFunction*>(&pfnDevExt));
        xrGetInstanceProcAddr(instance, "xrGetVulkanGraphicsDeviceKHR",
                              reinterpret_cast<PFN_xrVoidFunction*>(&pfnPhys));
        if (!pfnReqs || !pfnInstExt || !pfnDevExt || !pfnPhys) {
            XR_LOGE("Missing XR_KHR_vulkan_enable function pointers");
            return false;
        }

        XrGraphicsRequirementsVulkanKHR reqs{XR_TYPE_GRAPHICS_REQUIREMENTS_VULKAN_KHR};
        if (XR_FAILED(pfnReqs(instance, system_id, &reqs))) {
            XR_LOGE("xrGetVulkanGraphicsRequirementsKHR failed");
            return false;
        }

        uint32_t inst_ext_len = 0;
        pfnInstExt(instance, system_id, 0, &inst_ext_len, nullptr);
        std::string inst_ext_str;
        if (inst_ext_len > 0) {
            inst_ext_str.resize(inst_ext_len, '\0');
            pfnInstExt(instance, system_id, inst_ext_len, &inst_ext_len, inst_ext_str.data());
        }
        auto inst_exts = split_ws(inst_ext_str);
        std::vector<const char*> inst_ext_ptrs;
        for (const auto& e : inst_exts) inst_ext_ptrs.push_back(e.c_str());

        VkApplicationInfo app_info{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app_info.pApplicationName = "DoctorHauzerVR";
        app_info.applicationVersion = 1;
        app_info.pEngineName = "DoctorHauzerXR";
        app_info.engineVersion = 1;
        app_info.apiVersion = VK_API_VERSION_1_1;

        VkInstanceCreateInfo vki{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        vki.pApplicationInfo = &app_info;
        vki.enabledExtensionCount = static_cast<uint32_t>(inst_ext_ptrs.size());
        vki.ppEnabledExtensionNames = inst_ext_ptrs.data();
        if (vkCreateInstance(&vki, nullptr, &vk_instance) != VK_SUCCESS) {
            XR_LOGE("vkCreateInstance failed");
            return false;
        }

        if (XR_FAILED(pfnPhys(instance, system_id, vk_instance, &vk_phys))) {
            XR_LOGE("xrGetVulkanGraphicsDeviceKHR failed");
            return false;
        }

        uint32_t qcount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(vk_phys, &qcount, nullptr);
        std::vector<VkQueueFamilyProperties> qprops(qcount);
        vkGetPhysicalDeviceQueueFamilyProperties(vk_phys, &qcount, qprops.data());
        vk_queue_family = UINT32_MAX;
        for (uint32_t i = 0; i < qcount; ++i) {
            if (qprops[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) {
                vk_queue_family = i;
                break;
            }
        }
        if (vk_queue_family == UINT32_MAX) {
            XR_LOGE("No Vulkan graphics queue family found");
            return false;
        }

        uint32_t dev_ext_len = 0;
        pfnDevExt(instance, system_id, 0, &dev_ext_len, nullptr);
        std::string dev_ext_str;
        if (dev_ext_len > 0) {
            dev_ext_str.resize(dev_ext_len, '\0');
            pfnDevExt(instance, system_id, dev_ext_len, &dev_ext_len, dev_ext_str.data());
        }
        auto dev_exts = split_ws(dev_ext_str);
        std::vector<const char*> dev_ext_ptrs;
        for (const auto& e : dev_exts) dev_ext_ptrs.push_back(e.c_str());

        float qprio = 1.0f;
        VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        qci.queueFamilyIndex = vk_queue_family;
        qci.queueCount = 1;
        qci.pQueuePriorities = &qprio;

        VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        dci.queueCreateInfoCount = 1;
        dci.pQueueCreateInfos = &qci;
        dci.enabledExtensionCount = static_cast<uint32_t>(dev_ext_ptrs.size());
        dci.ppEnabledExtensionNames = dev_ext_ptrs.data();
        if (vkCreateDevice(vk_phys, &dci, nullptr, &vk_device) != VK_SUCCESS) {
            XR_LOGE("vkCreateDevice failed");
            return false;
        }
        vkGetDeviceQueue(vk_device, vk_queue_family, 0, &vk_queue);

        VkCommandPoolCreateInfo cpci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        cpci.queueFamilyIndex = vk_queue_family;
        if (vkCreateCommandPool(vk_device, &cpci, nullptr, &vk_cmd_pool) != VK_SUCCESS) return false;

        VkCommandBufferAllocateInfo cbai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        cbai.commandPool = vk_cmd_pool;
        cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cbai.commandBufferCount = 1;
        if (vkAllocateCommandBuffers(vk_device, &cbai, &vk_cmd_buf) != VK_SUCCESS) return false;

        VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        if (vkCreateFence(vk_device, &fci, nullptr, &vk_fence) != VK_SUCCESS) return false;

        // Host-visible staging buffer for 320x240 RGBA8888 guest frames.
        VkDeviceSize buf_size = static_cast<VkDeviceSize>(kTexWidth) * kTexHeight * 4;
        VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bci.size = buf_size;
        bci.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        if (vkCreateBuffer(vk_device, &bci, nullptr, &staging_buf) != VK_SUCCESS) return false;

        VkMemoryRequirements mr{};
        vkGetBufferMemoryRequirements(vk_device, staging_buf, &mr);
        uint32_t mem_idx = find_memory_type(vk_phys, mr.memoryTypeBits,
                                            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                            VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        if (mem_idx == UINT32_MAX) return false;

        VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        mai.allocationSize = mr.size;
        mai.memoryTypeIndex = mem_idx;
        if (vkAllocateMemory(vk_device, &mai, nullptr, &staging_mem) != VK_SUCCESS) return false;
        if (vkBindBufferMemory(vk_device, staging_buf, staging_mem, 0) != VK_SUCCESS) return false;
        if (vkMapMemory(vk_device, staging_mem, 0, buf_size, 0, &staging_mapped) != VK_SUCCESS) return false;

        XrGraphicsBindingVulkanKHR binding{XR_TYPE_GRAPHICS_BINDING_VULKAN_KHR};
        binding.instance = vk_instance;
        binding.physicalDevice = vk_phys;
        binding.device = vk_device;
        binding.queueFamilyIndex = vk_queue_family;
        binding.queueIndex = 0;

        XrSessionCreateInfo sci{XR_TYPE_SESSION_CREATE_INFO};
        sci.next = &binding;
        sci.systemId = system_id;
        XrResult res = xrCreateSession(instance, &sci, &session);
        if (XR_FAILED(res)) {
            XR_LOGE("xrCreateSession failed (%d)", static_cast<int>(res));
            return false;
        }

        if (action_set != XR_NULL_HANDLE) {
            XrSessionActionSetsAttachInfo attach{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
            attach.countActionSets = 1;
            attach.actionSets = &action_set;
            xrAttachSessionActionSets(session, &attach);
        }

        XrReferenceSpaceCreateInfo rsci{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
        rsci.poseInReferenceSpace = {{0, 0, 0, 1}, {0, 0, 0}};
        rsci.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
        if (XR_FAILED(xrCreateReferenceSpace(session, &rsci, &local_space))) return false;
        rsci.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
        if (XR_FAILED(xrCreateReferenceSpace(session, &rsci, &view_space))) return false;

        // Pick RGBA8 SRGB or UNORM swapchain format for the virtual screen quad.
        uint32_t fmt_count = 0;
        xrEnumerateSwapchainFormats(session, 0, &fmt_count, nullptr);
        std::vector<int64_t> fmts(fmt_count);
        if (fmt_count > 0) {
            xrEnumerateSwapchainFormats(session, fmt_count, &fmt_count, fmts.data());
        }
        int64_t chosen_fmt = VK_FORMAT_R8G8B8A8_SRGB;
        bool found_srgb = false, found_unorm = false;
        for (int64_t f : fmts) {
            if (f == VK_FORMAT_R8G8B8A8_SRGB) found_srgb = true;
            if (f == VK_FORMAT_R8G8B8A8_UNORM) found_unorm = true;
        }
        if (!found_srgb && found_unorm) chosen_fmt = VK_FORMAT_R8G8B8A8_UNORM;
        else if (!found_srgb && !fmts.empty()) chosen_fmt = fmts[0];

        XrSwapchainCreateInfo swci{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        swci.usageFlags = XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
        swci.format = chosen_fmt;
        swci.sampleCount = 1;
        swci.width = kTexWidth;
        swci.height = kTexHeight;
        swci.faceCount = 1;
        swci.arraySize = 1;
        swci.mipCount = 1;
        res = xrCreateSwapchain(session, &swci, &quad_swapchain);
        if (XR_FAILED(res)) {
            XR_LOGE("xrCreateSwapchain failed (%d)", static_cast<int>(res));
            return false;
        }

        uint32_t img_count = 0;
        xrEnumerateSwapchainImages(quad_swapchain, 0, &img_count, nullptr);
        swapchain_images.assign(img_count, {XR_TYPE_SWAPCHAIN_IMAGE_VULKAN_KHR});
        xrEnumerateSwapchainImages(quad_swapchain, img_count, &img_count,
                                   reinterpret_cast<XrSwapchainImageBaseHeader*>(swapchain_images.data()));

        XR_LOGI("Vulkan + OpenXR session initialized (%u swapchain images, fmt=%lld)",
                img_count, static_cast<long long>(chosen_fmt));

        if (stereo.init(instance, system_id, session, vk_phys, vk_device, vk_queue_family,
                        static_cast<VkFormat>(chosen_fmt))) {
            XR_LOGI("Stereo 3D Vulkan projection renderer ready (%ux%u per eye)",
                    stereo.eye_width(), stereo.eye_height());
        } else {
            XR_LOGE("Stereo 3D Vulkan init failed; falling back to cylinder/quad layer");
        }
        return true;
    }

    void copy_rgba_to_staging(const std::vector<uint8_t>& rgba, int src_w, int src_h) {
        if (!staging_mapped || rgba.empty() || src_w <= 0 || src_h <= 0) return;
        auto* dst = static_cast<uint8_t*>(staging_mapped);
        if (static_cast<uint32_t>(src_w) == kTexWidth && static_cast<uint32_t>(src_h) == kTexHeight) {
            std::memcpy(dst, rgba.data(), static_cast<size_t>(kTexWidth) * kTexHeight * 4);
        } else {
            for (uint32_t y = 0; y < kTexHeight; ++y) {
                uint32_t sy = (y * static_cast<uint32_t>(src_h)) / kTexHeight;
                const uint8_t* srow = rgba.data() + static_cast<size_t>(sy) * static_cast<size_t>(src_w) * 4;
                uint8_t* drow = dst + static_cast<size_t>(y) * kTexWidth * 4;
                for (uint32_t x = 0; x < kTexWidth; ++x) {
                    uint32_t sx = (x * static_cast<uint32_t>(src_w)) / kTexWidth;
                    std::memcpy(drow + x * 4, srow + sx * 4, 4);
                }
            }
        }
    }

    bool upload_frame_rgba(const std::vector<uint8_t>& rgba, int src_w, int src_h, bool stereo_mode) {
        if (!staging_mapped || rgba.empty() || src_w <= 0 || src_h <= 0) return false;
        copy_rgba_to_staging(rgba, src_w, src_h);

        // In Stereo3D mode, upload ONLY to the internal Vulkan game texture — never
        // acquire/release quad_swapchain while it is not being submitted in xrEndFrame!
        if (stereo_mode && stereo.ready()) {
            return stereo.upload_game_texture(staging_buf, vk_cmd_buf, vk_fence, vk_queue);
        }

        if (quad_swapchain == XR_NULL_HANDLE) return false;

        uint32_t img_idx = 0;
        XrSwapchainImageAcquireInfo acq{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
        XrResult ar = xrAcquireSwapchainImage(quad_swapchain, &acq, &img_idx);
        if (XR_FAILED(ar)) {
            XR_LOGE("quad xrAcquireSwapchainImage failed (%d)", static_cast<int>(ar));
            return false;
        }

        XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
        wait.timeout = XR_INFINITE_DURATION;
        XrResult wr = xrWaitSwapchainImage(quad_swapchain, &wait);
        if (XR_FAILED(wr)) {
            XR_LOGE("quad xrWaitSwapchainImage failed (%d)", static_cast<int>(wr));
            XrSwapchainImageReleaseInfo rel{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
            xrReleaseSwapchainImage(quad_swapchain, &rel);
            return false;
        }

        VkImage target_img = swapchain_images[img_idx].image;
        vkResetCommandBuffer(vk_cmd_buf, 0);
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vkBeginCommandBuffer(vk_cmd_buf, &bi);

        VkImageMemoryBarrier to_dst{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        to_dst.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        to_dst.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        to_dst.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_dst.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_dst.image = target_img;
        to_dst.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        to_dst.srcAccessMask = 0;
        to_dst.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(vk_cmd_buf, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                             VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &to_dst);

        VkBufferImageCopy region{};
        region.bufferRowLength = kTexWidth;
        region.bufferImageHeight = kTexHeight;
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageExtent = {kTexWidth, kTexHeight, 1};
        vkCmdCopyBufferToImage(vk_cmd_buf, staging_buf, target_img,
                               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

        VkImageMemoryBarrier to_read{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        to_read.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        to_read.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        to_read.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_read.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_read.image = target_img;
        to_read.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        to_read.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        to_read.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(vk_cmd_buf, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &to_read);

        vkEndCommandBuffer(vk_cmd_buf);

        vkResetFences(vk_device, 1, &vk_fence);
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &vk_cmd_buf;
        vkQueueSubmit(vk_queue, 1, &si, vk_fence);
        vkWaitForFences(vk_device, 1, &vk_fence, VK_TRUE, UINT64_MAX);

        XrSwapchainImageReleaseInfo rel{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
        xrReleaseSwapchainImage(quad_swapchain, &rel);
        quad_uploaded = true;
        return true;
    }

    XrControllerState poll_actions() {
        XrControllerState st{};
        if (session == XR_NULL_HANDLE || action_set == XR_NULL_HANDLE) return st;
        XrActiveActionSet active{action_set, XR_NULL_PATH};
        XrActionsSyncInfo sync{XR_TYPE_ACTIONS_SYNC_INFO};
        sync.countActiveActionSets = 1;
        sync.activeActionSets = &active;
        if (XR_FAILED(xrSyncActions(session, &sync))) return st;

        auto get_bool = [&](XrAction a) {
            XrActionStateGetInfo gi{XR_TYPE_ACTION_STATE_GET_INFO};
            gi.action = a;
            XrActionStateBoolean b{XR_TYPE_ACTION_STATE_BOOLEAN};
            if (XR_SUCCEEDED(xrGetActionStateBoolean(session, &gi, &b)) && b.isActive) {
                return b.currentState != XR_FALSE;
            }
            return false;
        };
        auto get_float_pressed = [&](XrAction a) {
            XrActionStateGetInfo gi{XR_TYPE_ACTION_STATE_GET_INFO};
            gi.action = a;
            XrActionStateFloat f{XR_TYPE_ACTION_STATE_FLOAT};
            if (XR_SUCCEEDED(xrGetActionStateFloat(session, &gi, &f)) && f.isActive) {
                return f.currentState > 0.5f;
            }
            return false;
        };

        XrActionStateGetInfo gi{XR_TYPE_ACTION_STATE_GET_INFO};
        gi.action = act_move;
        XrActionStateVector2f v2{XR_TYPE_ACTION_STATE_VECTOR2F};
        if (XR_SUCCEEDED(xrGetActionStateVector2f(session, &gi, &v2)) && v2.isActive) {
            st.left_stick_x = v2.currentState.x;
            st.left_stick_y = v2.currentState.y;
        }
        st.btn_a = get_bool(act_a);
        st.btn_b = get_bool(act_b);
        st.btn_x = get_bool(act_x);
        st.btn_y = get_bool(act_y);
        st.left_trigger = get_float_pressed(act_l);
        st.right_trigger = get_float_pressed(act_r);
        st.menu_button = get_bool(act_menu);
        st.left_grip = get_float_pressed(act_lgrip);
        st.right_grip = get_float_pressed(act_rgrip);
        st.left_thumbstick_click = get_bool(act_l3);
        st.right_thumbstick_click = get_bool(act_r3);
        return st;
    }

    void destroy_vulkan() {
        stereo.destroy();
        if (vk_device != VK_NULL_HANDLE) {
            vkDeviceWaitIdle(vk_device);
            if (staging_mapped && staging_mem != VK_NULL_HANDLE) {
                vkUnmapMemory(vk_device, staging_mem);
                staging_mapped = nullptr;
            }
            if (staging_buf != VK_NULL_HANDLE) vkDestroyBuffer(vk_device, staging_buf, nullptr);
            if (staging_mem != VK_NULL_HANDLE) vkFreeMemory(vk_device, staging_mem, nullptr);
            if (vk_fence != VK_NULL_HANDLE) vkDestroyFence(vk_device, vk_fence, nullptr);
            if (vk_cmd_pool != VK_NULL_HANDLE) vkDestroyCommandPool(vk_device, vk_cmd_pool, nullptr);
            vkDestroyDevice(vk_device, nullptr);
            staging_buf = VK_NULL_HANDLE;
            staging_mem = VK_NULL_HANDLE;
            vk_fence = VK_NULL_HANDLE;
            vk_cmd_pool = VK_NULL_HANDLE;
            vk_device = VK_NULL_HANDLE;
        }
        if (vk_instance != VK_NULL_HANDLE) {
            vkDestroyInstance(vk_instance, nullptr);
            vk_instance = VK_NULL_HANDLE;
        }
    }
#else
    int unused = 0;
#endif
};

XrPresenter::XrPresenter() : impl_(new Impl()) {}

XrPresenter::~XrPresenter() {
    shutdown();
    delete impl_;
}

bool XrPresenter::init(const PresenterConfig& cfg) {
    cfg_ = cfg;
    use_quad_layer_ = (cfg.layer_mode == LayerMode::QuadPreferred);

#ifdef HAUZER_HAS_OPENXR
#ifdef __ANDROID__
    PFN_xrInitializeLoaderKHR xrInitializeLoaderKHR = nullptr;
    xrGetInstanceProcAddr(XR_NULL_HANDLE, "xrInitializeLoaderKHR",
                          reinterpret_cast<PFN_xrVoidFunction*>(&xrInitializeLoaderKHR));
    if (xrInitializeLoaderKHR && cfg.android_vm && cfg.android_activity) {
        XrLoaderInitInfoAndroidKHR loader_info{XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR};
        loader_info.applicationVM = cfg.android_vm;
        loader_info.applicationContext = cfg.android_activity;
        if (XR_FAILED(xrInitializeLoaderKHR(reinterpret_cast<const XrLoaderInitInfoBaseHeaderKHR*>(&loader_info)))) {
            XR_LOGE("xrInitializeLoaderKHR failed");
            return false;
        }
    }
#endif

    std::vector<const char*> extensions;
    extensions.push_back(XR_KHR_VULKAN_ENABLE_EXTENSION_NAME);
#ifdef __ANDROID__
    extensions.push_back(XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME);
#endif
    // Enable curved immersive VR cylinder layer when supported by the OpenXR runtime (Quest 3, SteamVR).
    uint32_t ext_count = 0;
    if (XR_SUCCEEDED(xrEnumerateInstanceExtensionProperties(nullptr, 0, &ext_count, nullptr)) && ext_count > 0) {
        std::vector<XrExtensionProperties> avail(ext_count, {XR_TYPE_EXTENSION_PROPERTIES});
        if (XR_SUCCEEDED(xrEnumerateInstanceExtensionProperties(nullptr, ext_count, &ext_count, avail.data()))) {
            for (const auto& ep : avail) {
                if (std::strcmp(ep.extensionName, XR_KHR_COMPOSITION_LAYER_CYLINDER_EXTENSION_NAME) == 0) {
                    extensions.push_back(XR_KHR_COMPOSITION_LAYER_CYLINDER_EXTENSION_NAME);
                    impl_->has_cylinder_layer = true;
                    break;
                }
            }
        }
    }
    XR_LOGI("Immersive cylinder layer extension: %s", impl_->has_cylinder_layer ? "ENABLED" : "fallback to quad");

    XrInstanceCreateInfo create_info{XR_TYPE_INSTANCE_CREATE_INFO};
    std::strncpy(create_info.applicationInfo.applicationName, cfg.app_name.c_str(),
                 XR_MAX_APPLICATION_NAME_SIZE - 1);
    create_info.applicationInfo.applicationVersion = 1;
    std::strncpy(create_info.applicationInfo.engineName, "DoctorHauzerXR",
                 XR_MAX_ENGINE_NAME_SIZE - 1);
    create_info.applicationInfo.engineVersion = 1;
    create_info.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 0);
    create_info.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    create_info.enabledExtensionNames = extensions.data();

#ifdef __ANDROID__
    XrInstanceCreateInfoAndroidKHR android_info{XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR};
    android_info.applicationVM = cfg.android_vm;
    android_info.applicationActivity = cfg.android_activity;
    create_info.next = &android_info;
#endif

    XrResult res = xrCreateInstance(&create_info, &impl_->instance);
    if (XR_FAILED(res)) {
        XR_LOGE("xrCreateInstance failed (%d)", static_cast<int>(res));
        return false;
    }

    XrSystemGetInfo sys_info{XR_TYPE_SYSTEM_GET_INFO};
    sys_info.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    res = xrGetSystem(impl_->instance, &sys_info, &impl_->system_id);
    if (XR_FAILED(res)) {
        XR_LOGE("xrGetSystem failed (%d)", static_cast<int>(res));
        return false;
    }

    // Create action set and dual-controller bindings for Quest 3 Touch and Steam Frame / Index.
    XrActionSetCreateInfo set_info{XR_TYPE_ACTION_SET_CREATE_INFO};
    std::strncpy(set_info.actionSetName, "gameplay", XR_MAX_ACTION_SET_NAME_SIZE - 1);
    std::strncpy(set_info.localizedActionSetName, "Gameplay", XR_MAX_LOCALIZED_ACTION_SET_NAME_SIZE - 1);
    xrCreateActionSet(impl_->instance, &set_info, &impl_->action_set);

    auto make_action = [&](XrActionType type, const char* name, const char* loc, XrAction* out) {
        XrActionCreateInfo ai{XR_TYPE_ACTION_CREATE_INFO};
        ai.actionType = type;
        std::strncpy(ai.actionName, name, XR_MAX_ACTION_NAME_SIZE - 1);
        std::strncpy(ai.localizedActionName, loc, XR_MAX_LOCALIZED_ACTION_NAME_SIZE - 1);
        xrCreateAction(impl_->action_set, &ai, out);
    };
    make_action(XR_ACTION_TYPE_VECTOR2F_INPUT, "move", "Move", &impl_->act_move);
    make_action(XR_ACTION_TYPE_BOOLEAN_INPUT, "pad_a", "Button A", &impl_->act_a);
    make_action(XR_ACTION_TYPE_BOOLEAN_INPUT, "pad_b", "Button B", &impl_->act_b);
    make_action(XR_ACTION_TYPE_BOOLEAN_INPUT, "pad_c", "Button C", &impl_->act_x);
    make_action(XR_ACTION_TYPE_BOOLEAN_INPUT, "pad_x", "Button X", &impl_->act_y);
    make_action(XR_ACTION_TYPE_FLOAT_INPUT, "pad_l", "Left Shoulder", &impl_->act_l);
    make_action(XR_ACTION_TYPE_FLOAT_INPUT, "pad_r", "Right Shoulder", &impl_->act_r);
    make_action(XR_ACTION_TYPE_BOOLEAN_INPUT, "pad_p", "Start / Pause", &impl_->act_menu);
    make_action(XR_ACTION_TYPE_FLOAT_INPUT, "left_grip", "Left Grip", &impl_->act_lgrip);
    make_action(XR_ACTION_TYPE_FLOAT_INPUT, "right_grip", "Right Grip", &impl_->act_rgrip);
    make_action(XR_ACTION_TYPE_BOOLEAN_INPUT, "l3_click", "Left Thumbstick Click (L3)", &impl_->act_l3);
    make_action(XR_ACTION_TYPE_BOOLEAN_INPUT, "r3_click", "Right Thumbstick Click (R3)", &impl_->act_r3);

    auto bind_profile = [&](const char* profile_path, const char* a_path, const char* b_path,
                            const char* x_path, const char* y_path) {
        XrPath profile = XR_NULL_PATH;
        xrStringToPath(impl_->instance, profile_path, &profile);
        auto p = [&](const char* s) {
            XrPath out = XR_NULL_PATH;
            xrStringToPath(impl_->instance, s, &out);
            return out;
        };
        std::vector<XrActionSuggestedBinding> bindings = {
            {impl_->act_move, p("/user/hand/left/input/thumbstick")},
            {impl_->act_a, p(a_path)},
            {impl_->act_b, p(b_path)},
            {impl_->act_x, p(x_path)},
            {impl_->act_y, p(y_path)},
            {impl_->act_l, p("/user/hand/left/input/trigger/value")},
            {impl_->act_r, p("/user/hand/right/input/trigger/value")},
            {impl_->act_menu, p("/user/hand/left/input/menu/click")},
            {impl_->act_lgrip, p("/user/hand/left/input/squeeze/value")},
            {impl_->act_rgrip, p("/user/hand/right/input/squeeze/value")},
            {impl_->act_l3, p("/user/hand/left/input/thumbstick/click")},
            {impl_->act_r3, p("/user/hand/right/input/thumbstick/click")},
        };
        XrInteractionProfileSuggestedBinding suggested{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
        suggested.interactionProfile = profile;
        suggested.suggestedBindings = bindings.data();
        suggested.countSuggestedBindings = static_cast<uint32_t>(bindings.size());
        xrSuggestInteractionProfileBindings(impl_->instance, &suggested);
    };

    bind_profile("/interaction_profiles/oculus/touch_controller",
                 "/user/hand/right/input/a/click", "/user/hand/right/input/b/click",
                 "/user/hand/left/input/x/click", "/user/hand/left/input/y/click");
    bind_profile("/interaction_profiles/valve/index_controller",
                 "/user/hand/right/input/a/click", "/user/hand/right/input/b/click",
                 "/user/hand/left/input/a/click", "/user/hand/left/input/b/click");

    if (!impl_->init_vulkan_and_session()) {
        shutdown();
        return false;
    }

    initialized_ = true;
    return true;
#else
    std::fprintf(stderr, "XrPresenter: built without OpenXR loader (HAUZER_HAS_OPENXR=OFF)\n");
    initialized_ = false;
    return false;
#endif
}

void XrPresenter::shutdown() {
#ifdef HAUZER_HAS_OPENXR
    if (impl_->quad_swapchain != XR_NULL_HANDLE) {
        xrDestroySwapchain(impl_->quad_swapchain);
        impl_->quad_swapchain = XR_NULL_HANDLE;
    }
    if (impl_->local_space != XR_NULL_HANDLE) {
        xrDestroySpace(impl_->local_space);
        impl_->local_space = XR_NULL_HANDLE;
    }
    if (impl_->view_space != XR_NULL_HANDLE) {
        xrDestroySpace(impl_->view_space);
        impl_->view_space = XR_NULL_HANDLE;
    }
    if (impl_->session != XR_NULL_HANDLE) {
        xrDestroySession(impl_->session);
        impl_->session = XR_NULL_HANDLE;
    }
    impl_->destroy_vulkan();
    if (impl_->action_set != XR_NULL_HANDLE) {
        xrDestroyActionSet(impl_->action_set);
        impl_->action_set = XR_NULL_HANDLE;
    }
    if (impl_->instance != XR_NULL_HANDLE) {
        xrDestroyInstance(impl_->instance);
        impl_->instance = XR_NULL_HANDLE;
    }
#endif
    initialized_ = false;
}

int XrPresenter::run(HostSession& session, const SessionConfig& session_cfg,
                     std::function<bool()> pump_platform_events) {
    if (!initialized_) {
        std::fprintf(stderr, "XrPresenter: run() called before successful init()\n");
        return 2;
    }

    LanguagePicker picker(default_prefs_path(cfg_.prefs_dir));
    picker.init_from_prefs();

    bool guest_started = false;

#ifdef HAUZER_HAS_OPENXR
    bool quit = false;
    bool prev_recenter = false;
    bool prev_host_menu = false;
    bool prev_picker_active = picker.active();
    VrDisplayMode last_vr_mode = picker.vr_mode();
    UpscaleMode last_upscale_mode = picker.upscale_mode();
    bool last_moody_lighting = picker.moody_lighting();
    uint64_t shown_seq = 0;
    uint64_t scene_3d_seq = 0;
    uint64_t upload_gen = 0;
    uint64_t rendered_frames = 0;
    GuestScene3D live_scene_3d{};
    bool showing_live_3d = false;
    Vec3 latest_head_pos{};
    bool latest_head_valid = false;
    std::vector<VrVertex> dynamic_verts;
    std::vector<uint16_t> dynamic_indices;
    std::vector<uint8_t> guest_rgb(320 * 240 * 3, 0);
    std::vector<uint8_t> upscaled;
    int guest_w = 320, guest_h = 240;

    while (!quit) {
        if (pump_platform_events && !pump_platform_events()) {
            quit = true;
            break;
        }
        XrEventDataBuffer ev{XR_TYPE_EVENT_DATA_BUFFER};
        while (xrPollEvent(impl_->instance, &ev) == XR_SUCCESS) {
            if (ev.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
                auto* sc = reinterpret_cast<XrEventDataSessionStateChanged*>(&ev);
                impl_->session_state = sc->state;
                XR_LOGI("Session state -> %d", static_cast<int>(sc->state));
                if (sc->state == XR_SESSION_STATE_READY) {
                    XrSessionBeginInfo bi{XR_TYPE_SESSION_BEGIN_INFO};
                    bi.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                    XrResult br = xrBeginSession(impl_->session, &bi);
                    if (XR_SUCCEEDED(br)) {
                        impl_->session_running = true;
                        if (!guest_started && !picker.active()) {
                            XR_LOGI("Starting HostSession on XR_SESSION_STATE_READY");
                            session.start(session_cfg);
                            guest_started = true;
                        }
                    } else {
                        XR_LOGE("xrBeginSession failed (%d)", static_cast<int>(br));
                    }
                } else if (sc->state == XR_SESSION_STATE_FOCUSED) {
                    if (!guest_started && !picker.active()) {
                        XR_LOGI("Starting HostSession on XR_SESSION_STATE_FOCUSED");
                        session.start(session_cfg);
                        guest_started = true;
                    } else if (guest_started && !picker.active()) {
                        session.resume();
                    }
                } else if (sc->state == XR_SESSION_STATE_VISIBLE ||
                           sc->state == XR_SESSION_STATE_SYNCHRONIZED) {
                    if (guest_started) session.pause();
                } else if (sc->state == XR_SESSION_STATE_STOPPING) {
                    if (guest_started) session.pause();
                    xrEndSession(impl_->session);
                    impl_->session_running = false;
                } else if (sc->state == XR_SESSION_STATE_EXITING ||
                           sc->state == XR_SESSION_STATE_LOSS_PENDING) {
                    quit = true;
                }
            }
            ev = {XR_TYPE_EVENT_DATA_BUFFER};
        }

        if (!impl_->session_running) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }

        auto t0 = std::chrono::steady_clock::now();
        XrFrameState frame_state{XR_TYPE_FRAME_STATE};
        XrFrameWaitInfo wait_info{XR_TYPE_FRAME_WAIT_INFO};
        XrResult wf = xrWaitFrame(impl_->session, &wait_info, &frame_state);
        if (XR_FAILED(wf)) {
            XR_LOGE("xrWaitFrame failed (%d)", static_cast<int>(wf));
            continue;
        }
        auto t1 = std::chrono::steady_clock::now();

        XrFrameBeginInfo begin_info{XR_TYPE_FRAME_BEGIN_INFO};
        XrResult bf = xrBeginFrame(impl_->session, &begin_info);
        if (XR_FAILED(bf)) {
            XR_LOGE("xrBeginFrame failed (%d)", static_cast<int>(bf));
            continue;
        }

        bool recentered_this_frame = false;
        if (impl_->session_state == XR_SESSION_STATE_FOCUSED) {
            MappedXrInput mapped = map_xr_controllers(impl_->poll_actions());

            // Track 6DoF head pose for recentering, dynamic lantern position, and head-look steering.
            XrSpaceLocation loc{XR_TYPE_SPACE_LOCATION};
            bool head_valid = XR_SUCCEEDED(xrLocateSpace(impl_->view_space, impl_->local_space,
                                                         frame_state.predictedDisplayTime, &loc)) &&
                              (loc.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT) &&
                              (loc.locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT);
            float head_yaw = 0.0f;
            Vec3 head_pos{};
            if (head_valid) {
                head_pos = {loc.pose.position.x, loc.pose.position.y, loc.pose.position.z};
                latest_head_pos = head_pos;
                latest_head_valid = true;
                Quat head_q{loc.pose.orientation.x, loc.pose.orientation.y,
                            loc.pose.orientation.z, loc.pose.orientation.w};
                head_yaw = VirtualScreen::extract_yaw(head_q);
                if (!impl_->auto_recentered) {
                    screen_.recenter(head_pos, head_yaw);
                    impl_->cylinder.recenter(head_pos, head_yaw);
                    impl_->head_look.recenter(head_yaw);
                    impl_->stereo.rebuild_mesh(head_pos, head_yaw);
                    impl_->auto_recentered = true;
                    recentered_this_frame = true;
                }
            }

            if (mapped.recenter_requested && !prev_recenter && head_valid) {
                screen_.recenter(head_pos, head_yaw);
                impl_->cylinder.recenter(head_pos, head_yaw);
                impl_->head_look.recenter(head_yaw);
                impl_->stereo.rebuild_mesh(head_pos, head_yaw);
                recentered_this_frame = true;
            }
            prev_recenter = mapped.recenter_requested;

            LanguagePicker::Input picker_in;
            picker_in.up = (mapped.pad_bits & PAD_UP) != 0;
            picker_in.down = (mapped.pad_bits & PAD_DOWN) != 0;
            picker_in.left = (mapped.pad_bits & PAD_LEFT) != 0;
            picker_in.right = (mapped.pad_bits & PAD_RIGHT) != 0;
            picker_in.confirm = (mapped.pad_bits & (PAD_A | PAD_P)) != 0;
            picker_in.cancel = (mapped.pad_bits & (PAD_B | PAD_X)) != 0;

            if (mapped.host_menu_requested && !prev_host_menu) {
                if (!picker.active()) {
                    picker.open_in_settings(picker_in);
                    if (guest_started) session.pause();
                } else if (picker.in_settings()) {
                    picker.close_settings();
                }
            }
            prev_host_menu = mapped.host_menu_requested;

            if (picker.active()) {
                picker.update(picker_in);
                if (guest_started) session.set_pad_bits(0);
                if (picker.input_ready_for_game()) {
                    if (!guest_started) {
                        session.start(session_cfg);
                        guest_started = true;
                    } else if (session.is_paused()) {
                        session.resume();
                    }
                }
            } else if (guest_started) {
                uint32_t pad = mapped.pad_bits;
                if (head_valid) {
                    pad |= impl_->head_look.update(head_yaw, picker.vr_head_look());
                }
                session.set_pad_bits(pad);
            }
        }

        // Upload when a new guest field arrives, mode/settings change, overlay toggles, or target
        // swapchain/texture has not yet been initialized for the active VR display mode.
        bool stereo_mode = (picker.vr_mode() == VrDisplayMode::Stereo3D && impl_->stereo.ready());
        bool target_ready = stereo_mode ? impl_->stereo.game_tex_uploaded() : impl_->quad_uploaded;
        bool mode_changed = (picker.vr_mode() != last_vr_mode);
        bool settings_changed = mode_changed ||
                                (picker.upscale_mode() != last_upscale_mode) ||
                                (picker.moody_lighting() != last_moody_lighting) ||
                                (picker.active() != prev_picker_active);
        last_vr_mode = picker.vr_mode();
        last_upscale_mode = picker.upscale_mode();
        last_moody_lighting = picker.moody_lighting();
        prev_picker_active = picker.active();

        bool need_upload = !target_ready || settings_changed;
        if (guest_started && session.poll_frame(guest_rgb, guest_w, guest_h, shown_seq)) {
            need_upload = true;
        }
        bool scene_3d_updated = guest_started && session.poll_scene_3d(live_scene_3d, scene_3d_seq);
        if (picker.active()) {
            need_upload = true;
        }
        auto t2 = std::chrono::steady_clock::now();
        if (need_upload && frame_state.shouldRender) {
            int up_w = guest_w, up_h = guest_h;
            upscale_rgb24(guest_rgb, guest_w, guest_h, picker.upscale_mode(), upscaled, up_w, up_h);
            if (!stereo_mode && picker.moody_lighting() && !picker.active()) {
                apply_moody_lighting_rgb24(upscaled, up_w, up_h, impl_->elapsed_sec);
            }
            if (picker.active()) {
                picker.render_overlay(upscaled, up_w, up_h);
            }
            ++upload_gen;
            if (uploader_.update_from_rgb24(upscaled, up_w, up_h, upload_gen)) {
                impl_->upload_frame_rgba(uploader_.rgba(), uploader_.width(), uploader_.height(), stereo_mode);
            }
            target_ready = stereo_mode ? impl_->stereo.game_tex_uploaded() : impl_->quad_uploaded;
        }
        auto t3 = std::chrono::steady_clock::now();

        // In Stereo3D mode, render Doctor Hauzer's live 3D room polygons whenever in a 3D room,
        // and seamlessly show the 640x480 curved gothic portal during menus, FMV, or Host Settings.
        if (stereo_mode) {
            bool want_live_3d = !picker.active() && live_scene_3d.polys.size() >= 4;
            if (want_live_3d && (scene_3d_updated || !showing_live_3d || recentered_this_frame)) {
                build_live_3d_room_mesh(live_scene_3d, impl_->cylinder.pose.position,
                                        impl_->head_look.reference_yaw(),
                                        dynamic_verts, dynamic_indices);
                if (!dynamic_indices.empty()) {
                    impl_->stereo.update_mesh(dynamic_verts, dynamic_indices);
                    showing_live_3d = true;
                }
            } else if (!want_live_3d && showing_live_3d) {
                impl_->stereo.rebuild_mesh(impl_->cylinder.pose.position,
                                           impl_->head_look.reference_yaw());
                showing_live_3d = false;
            }
        }

        impl_->elapsed_sec += 1.0f / 72.0f;
        std::vector<XrCompositionLayerBaseHeader*> layers;
        XrCompositionLayerProjection proj_layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
        XrCompositionLayerProjectionView proj_views[2]{};
        XrCompositionLayerCylinderKHR cyl{XR_TYPE_COMPOSITION_LAYER_CYLINDER_KHR};
        XrCompositionLayerQuad quad{XR_TYPE_COMPOSITION_LAYER_QUAD};
        if (frame_state.shouldRender && target_ready) {
            if (stereo_mode) {
                Vec3 light_origin = latest_head_valid ? latest_head_pos : impl_->cylinder.pose.position;
                if (impl_->stereo.render_stereo_frame(
                        impl_->session, impl_->local_space, frame_state.predictedDisplayTime,
                        light_origin, picker.moody_lighting(), impl_->elapsed_sec,
                        impl_->vk_cmd_buf, impl_->vk_fence, impl_->vk_queue,
                        proj_views, proj_layer)) {
                    layers.push_back(reinterpret_cast<XrCompositionLayerBaseHeader*>(&proj_layer));
                }
            } else if (impl_->has_cylinder_layer && picker.vr_mode() == VrDisplayMode::ImmersiveCurved) {
                cyl.layerFlags = 0;
                cyl.space = impl_->local_space;
                cyl.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
                cyl.subImage.swapchain = impl_->quad_swapchain;
                cyl.subImage.imageRect = {{0, 0}, {static_cast<int32_t>(Impl::kTexWidth),
                                                   static_cast<int32_t>(Impl::kTexHeight)}};
                cyl.subImage.imageArrayIndex = 0;
                cyl.pose.orientation = {impl_->cylinder.pose.orientation.x, impl_->cylinder.pose.orientation.y,
                                        impl_->cylinder.pose.orientation.z, impl_->cylinder.pose.orientation.w};
                cyl.pose.position = {impl_->cylinder.pose.position.x, impl_->cylinder.pose.position.y,
                                     impl_->cylinder.pose.position.z};
                cyl.radius = impl_->cylinder.radius_meters;
                cyl.centralAngle = impl_->cylinder.central_angle_rad;
                cyl.aspectRatio = impl_->cylinder.aspect_ratio;
                layers.push_back(reinterpret_cast<XrCompositionLayerBaseHeader*>(&cyl));
            } else {
                quad.layerFlags = 0;
                quad.space = impl_->local_space;
                quad.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
                quad.subImage.swapchain = impl_->quad_swapchain;
                quad.subImage.imageRect = {{0, 0}, {static_cast<int32_t>(Impl::kTexWidth),
                                                    static_cast<int32_t>(Impl::kTexHeight)}};
                quad.subImage.imageArrayIndex = 0;
                quad.pose.orientation = {screen_.pose.orientation.x, screen_.pose.orientation.y,
                                         screen_.pose.orientation.z, screen_.pose.orientation.w};
                quad.pose.position = {screen_.pose.position.x, screen_.pose.position.y,
                                      screen_.pose.position.z};
                quad.size = {screen_.width_meters, screen_.height_meters};
                layers.push_back(reinterpret_cast<XrCompositionLayerBaseHeader*>(&quad));
            }
        }

        auto t4 = std::chrono::steady_clock::now();
        XrFrameEndInfo end_info{XR_TYPE_FRAME_END_INFO};
        end_info.displayTime = frame_state.predictedDisplayTime;
        end_info.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
        end_info.layerCount = static_cast<uint32_t>(layers.size());
        end_info.layers = layers.data();
        XrResult ef = xrEndFrame(impl_->session, &end_info);
        auto t5 = std::chrono::steady_clock::now();
        if (XR_FAILED(ef)) {
            XR_LOGE("xrEndFrame failed (%d, layers=%u)", static_cast<int>(ef), end_info.layerCount);
        } else {
            ++rendered_frames;
            if (rendered_frames == 1 || rendered_frames == 10 || rendered_frames == 60 ||
                rendered_frames % 240 == 0) {
                auto ms = [](auto a, auto b) {
                    return std::chrono::duration<double, std::milli>(b - a).count();
                };
                XR_LOGI("Frame %llu submitted (layers=%u, mode=%d, guest_seq=%llu, polys=%zu, "
                        "wait=%.1fms up=%.1fms ren=%.1fms end=%.1fms)",
                        static_cast<unsigned long long>(rendered_frames), end_info.layerCount,
                        static_cast<int>(picker.vr_mode()), static_cast<unsigned long long>(shown_seq),
                        live_scene_3d.polys.size(),
                        ms(t0, t1), ms(t2, t3), ms(t3, t4), ms(t4, t5));
            }
        }
    }
#endif

    if (guest_started) {
        session.stop();
    }
    return session.exit_code();
}

}  // namespace hauzer::xr
