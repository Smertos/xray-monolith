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
} // namespace platform
} // namespace xray
