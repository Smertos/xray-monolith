#include "../../xrEngine/stdafx.h"
#include "R5RenderDeviceRender.h"

#include "../../xrEngine/Platform/SdlVulkanBridge.h"
#include "../../xrPlatformRuntime/PlatformRuntime.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <limits>
#include <set>
#include <vector>

namespace
{
constexpr char kValidationLayer[] = "VK_LAYER_KHRONOS_validation";
constexpr std::uint32_t kFramesInFlight = 2;

bool has_name(char const* wanted, std::vector<VkExtensionProperties> const& properties)
{
    return std::any_of(properties.begin(), properties.end(), [wanted](VkExtensionProperties const& property)
    {
        return std::strcmp(wanted, property.extensionName) == 0;
    });
}

bool has_name(char const* wanted, std::vector<VkLayerProperties> const& properties)
{
    return std::any_of(properties.begin(), properties.end(), [wanted](VkLayerProperties const& property)
    {
        return std::strcmp(wanted, property.layerName) == 0;
    });
}

template <typename T, typename Query>
bool enumerate(Query query, std::vector<T>& values, char const* operation)
{
    std::uint32_t count = 0;
    VkResult result = query(&count, nullptr);
    if (result != VK_SUCCESS)
    {
        Msg("! R5 %s failed (%d)", operation, static_cast<int>(result));
        return false;
    }
    values.resize(count);
    result = query(&count, values.data());
    if (result != VK_SUCCESS && result != VK_INCOMPLETE)
    {
        Msg("! R5 %s failed (%d)", operation, static_cast<int>(result));
        return false;
    }
    values.resize(count);
    return true;
}
}

struct R5RenderDeviceRender::Impl
{
    explicit Impl(xray::platform::PlatformRuntime& runtime) : platform(runtime) {}

    xray::platform::PlatformRuntime& platform;
    VkInstance instance = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT debug_messenger = VK_NULL_HANDLE;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkPhysicalDevice physical_device = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue graphics_queue = VK_NULL_HANDLE;
    VkQueue present_queue = VK_NULL_HANDLE;
    std::uint32_t graphics_family = 0;
    std::uint32_t present_family = 0;
    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    VkFormat swapchain_format = VK_FORMAT_UNDEFINED;
    VkExtent2D swapchain_extent = {};
    std::vector<VkImage> images;
    std::vector<VkImageView> image_views;
    VkCommandPool command_pool = VK_NULL_HANDLE;
    std::vector<VkCommandBuffer> command_buffers;
    std::array<VkSemaphore, kFramesInFlight> image_available = {};
    std::array<VkSemaphore, kFramesInFlight> render_finished = {};
    std::array<VkFence, kFramesInFlight> in_flight = {};
    std::atomic<bool> validation_error = false;
    std::uint32_t frame_index = 0;
    std::uint32_t image_index = 0;
    bool frame_acquired = false;
    bool recreate_after_present = false;
    bool initialized = false;

    static VKAPI_ATTR VkBool32 VKAPI_CALL debug_callback(
        VkDebugUtilsMessageSeverityFlagBitsEXT severity,
        VkDebugUtilsMessageTypeFlagsEXT,
        VkDebugUtilsMessengerCallbackDataEXT const* data,
        void* user)
    {
        auto* self = static_cast<Impl*>(user);
        if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
            self->validation_error.store(true);
        Msg("%s R5 Vulkan validation: %s",
            severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT ? "!" : "*",
            data && data->pMessage ? data->pMessage : "(no message)");
        return VK_FALSE;
    }

    bool check(VkResult result, char const* operation)
    {
        if (result == VK_SUCCESS)
            return true;
        Msg("! R5 %s failed (%d)", operation, static_cast<int>(result));
        return false;
    }

    bool create_instance()
    {
        std::uint32_t loader_version = VK_API_VERSION_1_0;
        if (!check(vkEnumerateInstanceVersion(&loader_version), "vkEnumerateInstanceVersion") ||
            loader_version < VK_API_VERSION_1_1)
        {
            Msg("! R5 XRAY_R5_V1 requires Vulkan 1.1; loader reports %u.%u",
                VK_VERSION_MAJOR(loader_version), VK_VERSION_MINOR(loader_version));
            return false;
        }

        std::vector<char const*> extensions;
        if (!xray::platform::r5_vulkan_instance_extensions(platform, extensions))
            return false;

        std::vector<VkExtensionProperties> extension_properties;
        if (!enumerate<VkExtensionProperties>(
                [](std::uint32_t* count, VkExtensionProperties* values)
                { return vkEnumerateInstanceExtensionProperties(nullptr, count, values); },
                extension_properties, "vkEnumerateInstanceExtensionProperties"))
            return false;

        std::vector<VkLayerProperties> layer_properties;
        if (!enumerate<VkLayerProperties>(vkEnumerateInstanceLayerProperties, layer_properties,
                "vkEnumerateInstanceLayerProperties"))
            return false;

        bool const has_validation = has_name(kValidationLayer, layer_properties);
        bool const has_debug_utils = has_name(VK_EXT_DEBUG_UTILS_EXTENSION_NAME, extension_properties);
        std::vector<char const*> layers;
        if (has_validation && has_debug_utils)
        {
            layers.push_back(kValidationLayer);
            extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
            Msg("* R5 Vulkan validation enabled");
        }
        else
        {
            Msg("! R5 Vulkan validation unavailable (layer=%s, debug_utils=%s); run is not validation-clean",
                has_validation ? "present" : "absent", has_debug_utils ? "present" : "absent");
        }

        VkApplicationInfo application = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
        application.pApplicationName = "AnomalyR5";
        application.applicationVersion = 1;
        application.pEngineName = "Xray-Monolith";
        application.engineVersion = 1;
        application.apiVersion = VK_API_VERSION_1_1;

        VkInstanceCreateInfo create_info = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
        create_info.pApplicationInfo = &application;
        create_info.enabledExtensionCount = static_cast<std::uint32_t>(extensions.size());
        create_info.ppEnabledExtensionNames = extensions.data();
        create_info.enabledLayerCount = static_cast<std::uint32_t>(layers.size());
        create_info.ppEnabledLayerNames = layers.data();
        if (!check(vkCreateInstance(&create_info, nullptr, &instance), "vkCreateInstance"))
            return false;

        if (!layers.empty())
        {
            auto create_debug = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
                vkGetInstanceProcAddr(instance, "vkCreateDebugUtilsMessengerEXT"));
            if (create_debug)
            {
                VkDebugUtilsMessengerCreateInfoEXT debug_info = { VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT };
                debug_info.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                    VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
                debug_info.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
                    VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                    VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
                debug_info.pfnUserCallback = debug_callback;
                debug_info.pUserData = this;
                if (!check(create_debug(instance, &debug_info, nullptr, &debug_messenger),
                        "vkCreateDebugUtilsMessengerEXT"))
                    return false;
            }
            else
            {
                Msg("! R5 VK_EXT_debug_utils was enabled but vkCreateDebugUtilsMessengerEXT is unavailable");
                return false;
            }
        }
        return true;
    }

    bool device_has_swapchain(VkPhysicalDevice candidate)
    {
        std::vector<VkExtensionProperties> properties;
        return enumerate<VkExtensionProperties>(
            [candidate](std::uint32_t* count, VkExtensionProperties* values)
            { return vkEnumerateDeviceExtensionProperties(candidate, nullptr, count, values); },
            properties, "vkEnumerateDeviceExtensionProperties") &&
            has_name(VK_KHR_SWAPCHAIN_EXTENSION_NAME, properties);
    }

    bool select_physical_device()
    {
        std::vector<VkPhysicalDevice> candidates;
        if (!enumerate<VkPhysicalDevice>(
                [this](std::uint32_t* count, VkPhysicalDevice* values)
                { return vkEnumeratePhysicalDevices(instance, count, values); },
                candidates, "vkEnumeratePhysicalDevices"))
            return false;

        for (VkPhysicalDevice candidate : candidates)
        {
            VkPhysicalDeviceProperties properties = {};
            vkGetPhysicalDeviceProperties(candidate, &properties);
            if (properties.apiVersion < VK_API_VERSION_1_1 || !device_has_swapchain(candidate))
                continue;

            std::uint32_t family_count = 0;
            vkGetPhysicalDeviceQueueFamilyProperties(candidate, &family_count, nullptr);
            std::vector<VkQueueFamilyProperties> families(family_count);
            vkGetPhysicalDeviceQueueFamilyProperties(candidate, &family_count, families.data());
            int graphics = -1;
            int present = -1;
            for (std::uint32_t index = 0; index < family_count; ++index)
            {
                VkBool32 supports_present = VK_FALSE;
                if (!check(vkGetPhysicalDeviceSurfaceSupportKHR(candidate, index, surface, &supports_present),
                        "vkGetPhysicalDeviceSurfaceSupportKHR"))
                    return false;
                if (graphics < 0 && (families[index].queueFlags & VK_QUEUE_GRAPHICS_BIT))
                    graphics = static_cast<int>(index);
                if (present < 0 && supports_present)
                    present = static_cast<int>(index);
            }
            if (graphics < 0 || present < 0)
                continue;

            std::uint32_t format_count = 0;
            std::uint32_t mode_count = 0;
            if (!check(vkGetPhysicalDeviceSurfaceFormatsKHR(candidate, surface, &format_count, nullptr),
                    "vkGetPhysicalDeviceSurfaceFormatsKHR") ||
                !check(vkGetPhysicalDeviceSurfacePresentModesKHR(candidate, surface, &mode_count, nullptr),
                    "vkGetPhysicalDeviceSurfacePresentModesKHR"))
                return false;
            if (format_count == 0 || mode_count == 0)
                continue;

            physical_device = candidate;
            graphics_family = static_cast<std::uint32_t>(graphics);
            present_family = static_cast<std::uint32_t>(present);
            Msg("* R5 XRAY_R5_V1 GPU: %s, Vulkan %u.%u, graphics queue %u, present queue %u",
                properties.deviceName, VK_VERSION_MAJOR(properties.apiVersion), VK_VERSION_MINOR(properties.apiVersion),
                graphics_family, present_family);
            return true;
        }
        Msg("! R5 XRAY_R5_V1 found no Vulkan 1.1 device with swapchain, graphics/present queues, formats and modes");
        return false;
    }

    bool create_device()
    {
        float priority = 1.0f;
        std::set<std::uint32_t> unique_families = { graphics_family, present_family };
        std::vector<VkDeviceQueueCreateInfo> queues;
        for (std::uint32_t family : unique_families)
        {
            VkDeviceQueueCreateInfo queue = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
            queue.queueFamilyIndex = family;
            queue.queueCount = 1;
            queue.pQueuePriorities = &priority;
            queues.push_back(queue);
        }
        char const* extension = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
        VkDeviceCreateInfo create_info = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
        create_info.queueCreateInfoCount = static_cast<std::uint32_t>(queues.size());
        create_info.pQueueCreateInfos = queues.data();
        create_info.enabledExtensionCount = 1;
        create_info.ppEnabledExtensionNames = &extension;
        if (!check(vkCreateDevice(physical_device, &create_info, nullptr, &device), "vkCreateDevice"))
            return false;
        vkGetDeviceQueue(device, graphics_family, 0, &graphics_queue);
        vkGetDeviceQueue(device, present_family, 0, &present_queue);

        VkCommandPoolCreateInfo pool_info = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
        pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        pool_info.queueFamilyIndex = graphics_family;
        return check(vkCreateCommandPool(device, &pool_info, nullptr, &command_pool), "vkCreateCommandPool");
    }

    VkExtent2D choose_extent(VkSurfaceCapabilitiesKHR const& capabilities) const
    {
        if (capabilities.currentExtent.width != std::numeric_limits<std::uint32_t>::max())
            return capabilities.currentExtent;
        auto const& pixels = platform.window_state().observed.pixel_size;
        return {
            std::clamp(pixels.width, capabilities.minImageExtent.width, capabilities.maxImageExtent.width),
            std::clamp(pixels.height, capabilities.minImageExtent.height, capabilities.maxImageExtent.height),
        };
    }

    void destroy_swapchain()
    {
        if (device == VK_NULL_HANDLE)
            return;
        if (!command_buffers.empty())
            vkFreeCommandBuffers(device, command_pool, static_cast<std::uint32_t>(command_buffers.size()), command_buffers.data());
        command_buffers.clear();
        for (VkImageView view : image_views)
            vkDestroyImageView(device, view, nullptr);
        image_views.clear();
        images.clear();
        if (swapchain != VK_NULL_HANDLE)
            vkDestroySwapchainKHR(device, swapchain, nullptr);
        swapchain = VK_NULL_HANDLE;
        swapchain_extent = {};
    }

    bool create_swapchain()
    {
        VkSurfaceCapabilitiesKHR capabilities = {};
        if (!check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_device, surface, &capabilities),
                "vkGetPhysicalDeviceSurfaceCapabilitiesKHR"))
            return false;
        if (!(capabilities.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT))
        {
            Msg("! R5 surface swapchain images do not support transfer-destination clears");
            return false;
        }
        VkExtent2D extent = choose_extent(capabilities);
        if (extent.width == 0 || extent.height == 0)
            return true;

        std::uint32_t format_count = 0;
        if (!check(vkGetPhysicalDeviceSurfaceFormatsKHR(physical_device, surface, &format_count, nullptr),
                "vkGetPhysicalDeviceSurfaceFormatsKHR"))
            return false;
        std::vector<VkSurfaceFormatKHR> formats(format_count);
        if (!check(vkGetPhysicalDeviceSurfaceFormatsKHR(physical_device, surface, &format_count, formats.data()),
                "vkGetPhysicalDeviceSurfaceFormatsKHR"))
            return false;
        VkSurfaceFormatKHR selected = formats.front();
        if (formats.size() == 1 && selected.format == VK_FORMAT_UNDEFINED)
            selected.format = VK_FORMAT_B8G8R8A8_UNORM;
        for (VkSurfaceFormatKHR const& format : formats)
        {
            if (format.format == VK_FORMAT_B8G8R8A8_SRGB && format.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
            {
                selected = format;
                break;
            }
        }

        std::uint32_t image_count = capabilities.minImageCount + 1;
        if (capabilities.maxImageCount > 0)
            image_count = std::min(image_count, capabilities.maxImageCount);
        std::array<std::uint32_t, 2> families = { graphics_family, present_family };
        VkSwapchainCreateInfoKHR create_info = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
        create_info.surface = surface;
        create_info.minImageCount = image_count;
        create_info.imageFormat = selected.format;
        create_info.imageColorSpace = selected.colorSpace;
        create_info.imageExtent = extent;
        create_info.imageArrayLayers = 1;
        create_info.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        create_info.imageSharingMode = graphics_family == present_family ? VK_SHARING_MODE_EXCLUSIVE : VK_SHARING_MODE_CONCURRENT;
        create_info.queueFamilyIndexCount = graphics_family == present_family ? 0 : 2;
        create_info.pQueueFamilyIndices = graphics_family == present_family ? nullptr : families.data();
        create_info.preTransform = capabilities.currentTransform;
        std::array<VkCompositeAlphaFlagBitsKHR, 4> alpha_modes = {
            VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
            VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
            VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,
            VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR,
        };
        create_info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        for (VkCompositeAlphaFlagBitsKHR mode : alpha_modes)
        {
            if (capabilities.supportedCompositeAlpha & mode)
            {
                create_info.compositeAlpha = mode;
                break;
            }
        }
        create_info.presentMode = VK_PRESENT_MODE_FIFO_KHR;
        create_info.clipped = VK_TRUE;
        if (!check(vkCreateSwapchainKHR(device, &create_info, nullptr, &swapchain), "vkCreateSwapchainKHR"))
            return false;
        swapchain_format = selected.format;
        swapchain_extent = extent;

        if (!check(vkGetSwapchainImagesKHR(device, swapchain, &image_count, nullptr), "vkGetSwapchainImagesKHR"))
            return false;
        images.resize(image_count);
        if (!check(vkGetSwapchainImagesKHR(device, swapchain, &image_count, images.data()), "vkGetSwapchainImagesKHR"))
            return false;
        image_views.resize(image_count, VK_NULL_HANDLE);
        for (std::uint32_t index = 0; index < image_count; ++index)
        {
            VkImageViewCreateInfo view_info = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
            view_info.image = images[index];
            view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
            view_info.format = swapchain_format;
            view_info.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            view_info.subresourceRange.levelCount = 1;
            view_info.subresourceRange.layerCount = 1;
            if (!check(vkCreateImageView(device, &view_info, nullptr, &image_views[index]), "vkCreateImageView"))
                return false;
        }
        command_buffers.resize(image_count);
        VkCommandBufferAllocateInfo allocate_info = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
        allocate_info.commandPool = command_pool;
        allocate_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocate_info.commandBufferCount = image_count;
        if (!check(vkAllocateCommandBuffers(device, &allocate_info, command_buffers.data()), "vkAllocateCommandBuffers"))
            return false;
        Msg("* R5 swapchain: %ux%u, format %d, images %u, present FIFO",
            extent.width, extent.height, static_cast<int>(swapchain_format), image_count);
        return true;
    }

    bool create_sync()
    {
        VkSemaphoreCreateInfo semaphore_info = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
        VkFenceCreateInfo fence_info = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
        fence_info.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        for (std::uint32_t index = 0; index < kFramesInFlight; ++index)
        {
            if (!check(vkCreateSemaphore(device, &semaphore_info, nullptr, &image_available[index]), "vkCreateSemaphore(acquire)") ||
                !check(vkCreateSemaphore(device, &semaphore_info, nullptr, &render_finished[index]), "vkCreateSemaphore(render)") ||
                !check(vkCreateFence(device, &fence_info, nullptr, &in_flight[index]), "vkCreateFence"))
                return false;
        }
        return true;
    }

    bool initialize()
    {
        if (!create_instance() ||
            !xray::platform::r5_create_vulkan_surface(platform, instance, surface) ||
            !select_physical_device() || !create_device() || !create_swapchain() || !create_sync())
        {
            shutdown();
            return false;
        }
        initialized = true;
        Msg("* R5 XRAY_R5_V1 clear-present bootstrap initialized");
        return true;
    }

    bool recreate_swapchain()
    {
        auto const& pixels = platform.window_state().observed.pixel_size;
        if (pixels.width == 0 || pixels.height == 0 || platform.window_state().observed.minimized)
            return true;
        if (!check(vkDeviceWaitIdle(device), "vkDeviceWaitIdle(resize)"))
            return false;
        destroy_swapchain();
        return create_swapchain();
    }

    void begin_frame()
    {
        frame_acquired = false;
        if (!initialized || validation_error.load())
        {
            R_ASSERT2(!validation_error.load(), "R5 Vulkan validation error");
            return;
        }
        auto const& state = platform.window_state().observed;
        if (state.minimized || state.pixel_size.width == 0 || state.pixel_size.height == 0)
            return;
        if (swapchain == VK_NULL_HANDLE || state.pixel_size.width != swapchain_extent.width ||
            state.pixel_size.height != swapchain_extent.height)
        {
            R_ASSERT2(recreate_swapchain(), "R5 swapchain recreation failed");
            if (swapchain == VK_NULL_HANDLE)
                return;
        }

        R_ASSERT(check(vkWaitForFences(device, 1, &in_flight[frame_index], VK_TRUE, UINT64_MAX), "vkWaitForFences"));
        VkResult acquire = vkAcquireNextImageKHR(device, swapchain, UINT64_MAX,
            image_available[frame_index], VK_NULL_HANDLE, &image_index);
        if (acquire == VK_ERROR_OUT_OF_DATE_KHR)
        {
            R_ASSERT2(recreate_swapchain(), "R5 out-of-date swapchain recreation failed");
            return;
        }
        R_ASSERT2(acquire == VK_SUCCESS || acquire == VK_SUBOPTIMAL_KHR, "R5 vkAcquireNextImageKHR failed");
        recreate_after_present = acquire == VK_SUBOPTIMAL_KHR;
        R_ASSERT(check(vkResetFences(device, 1, &in_flight[frame_index]), "vkResetFences"));
        VkCommandBuffer command = command_buffers[image_index];
        R_ASSERT(check(vkResetCommandBuffer(command, 0), "vkResetCommandBuffer"));
        VkCommandBufferBeginInfo begin_info = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
        begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        R_ASSERT(check(vkBeginCommandBuffer(command, &begin_info), "vkBeginCommandBuffer"));

        VkImageMemoryBarrier to_clear = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
        to_clear.srcAccessMask = 0;
        to_clear.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        to_clear.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        to_clear.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        to_clear.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_clear.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_clear.image = images[image_index];
        to_clear.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        to_clear.subresourceRange.levelCount = 1;
        to_clear.subresourceRange.layerCount = 1;
        vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
            0, 0, nullptr, 0, nullptr, 1, &to_clear);
        VkClearColorValue color = { { 0.035f, 0.075f, 0.12f, 1.0f } };
        vkCmdClearColorImage(command, images[image_index], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            &color, 1, &to_clear.subresourceRange);
        VkImageMemoryBarrier to_present = to_clear;
        to_present.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        to_present.dstAccessMask = 0;
        to_present.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        to_present.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
            0, 0, nullptr, 0, nullptr, 1, &to_present);
        R_ASSERT(check(vkEndCommandBuffer(command), "vkEndCommandBuffer"));
        frame_acquired = true;
    }

    void end_frame()
    {
        if (!frame_acquired)
            return;
        VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
        VkSubmitInfo submit = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
        submit.waitSemaphoreCount = 1;
        submit.pWaitSemaphores = &image_available[frame_index];
        submit.pWaitDstStageMask = &wait_stage;
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &command_buffers[image_index];
        submit.signalSemaphoreCount = 1;
        submit.pSignalSemaphores = &render_finished[frame_index];
        R_ASSERT(check(vkQueueSubmit(graphics_queue, 1, &submit, in_flight[frame_index]), "vkQueueSubmit"));

        VkPresentInfoKHR present = { VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };
        present.waitSemaphoreCount = 1;
        present.pWaitSemaphores = &render_finished[frame_index];
        present.swapchainCount = 1;
        present.pSwapchains = &swapchain;
        present.pImageIndices = &image_index;
        VkResult result = vkQueuePresentKHR(present_queue, &present);
        if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR || recreate_after_present)
            R_ASSERT2(recreate_swapchain(), "R5 present swapchain recreation failed");
        else
            R_ASSERT(check(result, "vkQueuePresentKHR"));
        frame_acquired = false;
        recreate_after_present = false;
        frame_index = (frame_index + 1) % kFramesInFlight;
    }

    void shutdown()
    {
        if (device != VK_NULL_HANDLE)
            vkDeviceWaitIdle(device);
        destroy_swapchain();
        if (device != VK_NULL_HANDLE)
        {
            for (std::uint32_t index = 0; index < kFramesInFlight; ++index)
            {
                if (in_flight[index] != VK_NULL_HANDLE) vkDestroyFence(device, in_flight[index], nullptr);
                if (render_finished[index] != VK_NULL_HANDLE) vkDestroySemaphore(device, render_finished[index], nullptr);
                if (image_available[index] != VK_NULL_HANDLE) vkDestroySemaphore(device, image_available[index], nullptr);
            }
            if (command_pool != VK_NULL_HANDLE) vkDestroyCommandPool(device, command_pool, nullptr);
            vkDestroyDevice(device, nullptr);
            device = VK_NULL_HANDLE;
        }
        if (surface != VK_NULL_HANDLE && instance != VK_NULL_HANDLE)
        {
            xray::platform::r5_destroy_vulkan_surface(platform, instance, surface);
            surface = VK_NULL_HANDLE;
        }
        if (debug_messenger != VK_NULL_HANDLE && instance != VK_NULL_HANDLE)
        {
            auto destroy_debug = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
                vkGetInstanceProcAddr(instance, "vkDestroyDebugUtilsMessengerEXT"));
            if (destroy_debug) destroy_debug(instance, debug_messenger, nullptr);
            debug_messenger = VK_NULL_HANDLE;
        }
        if (instance != VK_NULL_HANDLE)
        {
            vkDestroyInstance(instance, nullptr);
            instance = VK_NULL_HANDLE;
        }
        initialized = false;
    }
};

R5RenderDeviceRender::R5RenderDeviceRender(xray::platform::PlatformRuntime& platform)
    : m_impl(std::make_unique<Impl>(platform)) {}
R5RenderDeviceRender::~R5RenderDeviceRender() { m_impl->shutdown(); }
void R5RenderDeviceRender::Copy(IRenderDeviceRender&) {}
void R5RenderDeviceRender::setGamma(float) {}
void R5RenderDeviceRender::setBrightness(float) {}
void R5RenderDeviceRender::setContrast(float) {}
void R5RenderDeviceRender::updateGamma() {}
void R5RenderDeviceRender::OnDeviceDestroy(BOOL) {}
void R5RenderDeviceRender::ValidateHW() {}
void R5RenderDeviceRender::DestroyHW() { m_impl->shutdown(); }
void R5RenderDeviceRender::Reset(HWND, u32& width, u32& height, float& half_width, float& half_height)
{
    R_ASSERT2(m_impl->recreate_swapchain(), "R5 reset failed");
    width = m_impl->swapchain_extent.width;
    height = m_impl->swapchain_extent.height;
    half_width = width * 0.5f;
    half_height = height * 0.5f;
}
void R5RenderDeviceRender::SetupStates() {}
void R5RenderDeviceRender::OnDeviceCreate(LPCSTR) {}
void R5RenderDeviceRender::Create(HWND, u32& width, u32& height, float& half_width, float& half_height, bool)
{
    R_ASSERT2(m_impl->initialize(), "R5 XRAY_R5_V1 initialization failed; no R4 fallback is permitted");
    width = m_impl->swapchain_extent.width;
    height = m_impl->swapchain_extent.height;
    half_width = width * 0.5f;
    half_height = height * 0.5f;
}
void R5RenderDeviceRender::SetupGPU(BOOL, BOOL, BOOL) {}
void R5RenderDeviceRender::overdrawBegin() {}
void R5RenderDeviceRender::overdrawEnd() {}
void R5RenderDeviceRender::DeferredLoad(BOOL) {}
void R5RenderDeviceRender::ResourcesDeferredUpload() {}
void R5RenderDeviceRender::ResourcesDeferredUnload() {}
void R5RenderDeviceRender::ResourcesGetMemoryUsage(u32& a, u32& b, u32& c, u32& d) { a = b = c = d = 0; }
void R5RenderDeviceRender::ResourcesDestroyNecessaryTextures() {}
void R5RenderDeviceRender::ResourcesStoreNecessaryTextures() {}
void R5RenderDeviceRender::ResourcesDumpMemoryUsage() { Msg("* R5 Sketch has no resource system"); }
void R5RenderDeviceRender::ResourcesPrefetchCreateTexture(LPCSTR) {}
bool R5RenderDeviceRender::HWSupportsShaderYUV2RGB() { return false; }
IRenderDeviceRender::DeviceState R5RenderDeviceRender::GetDeviceState() { return dsOK; }
BOOL R5RenderDeviceRender::GetForceGPU_REF() { return FALSE; }
u32 R5RenderDeviceRender::GetCacheStatPolys() { return 0; }
void R5RenderDeviceRender::Begin() { m_impl->begin_frame(); }
void R5RenderDeviceRender::Clear() {}
void R5RenderDeviceRender::End() { m_impl->end_frame(); }
void R5RenderDeviceRender::ClearTarget() {}
void R5RenderDeviceRender::SetCacheXform(Fmatrix&, Fmatrix&) {}
void R5RenderDeviceRender::SetCacheXform_prev(Fmatrix&, Fmatrix&) {}
void R5RenderDeviceRender::OnAssetsChanged() {}
