#pragma once

#include <memory>

namespace xray::render::r5
{
class VulkanSurfaceProvider;
}

namespace xray
{
namespace platform
{
class PlatformRuntime;

std::unique_ptr<render::r5::VulkanSurfaceProvider> create_sdl_r5_vulkan_surface_provider(
    PlatformRuntime& runtime);

// Returns when the player has closed it.
void show_error_window(char const* message);
} // namespace platform
} // namespace xray
