#pragma once

#include <vulkan/vulkan.h>

#include <vector>

namespace xray
{
namespace platform
{
class PlatformRuntime;

bool r5_vulkan_instance_extensions(PlatformRuntime& runtime, std::vector<char const*>& extensions);
bool r5_create_vulkan_surface(PlatformRuntime& runtime, VkInstance instance, VkSurfaceKHR& surface);
void r5_destroy_vulkan_surface(PlatformRuntime& runtime, VkInstance instance, VkSurfaceKHR surface);
} // namespace platform
} // namespace xray
