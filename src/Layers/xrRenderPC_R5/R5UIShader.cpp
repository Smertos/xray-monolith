#include "../../xrEngine/stdafx.h"
#include "R5UIShader.h"

#include "R5VulkanCore.h"

#include <array>
#include <cstddef>
#include <cstring>
#include <vector>

namespace
{
constexpr LPCSTR BootstrapPrefix = "r5_bootstrap/";
constexpr LPCSTR BootstrapShader = "r5_bootstrap/ui";

bool has_bootstrap_identity(LPCSTR identity) noexcept
{
    return identity && std::strncmp(identity, BootstrapPrefix, std::strlen(BootstrapPrefix)) == 0;
}

constexpr u32 rgba8(u32 red, u32 green, u32 blue, u32 alpha = 255) noexcept
{
    return red | (green << 8) | (blue << 16) | (alpha << 24);
}

struct GeneratedImage
{
    u32 width = 0;
    u32 height = 0;
    std::vector<u32> pixels;
};

GeneratedImage generate_bootstrap_image(LPCSTR identity)
{
    GeneratedImage image;
    if (std::strcmp(identity, "r5_bootstrap/white") == 0)
    {
        image.width = 1;
        image.height = 1;
        image.pixels = { rgba8(255, 255, 255) };
        return image;
    }

    if (std::strcmp(identity, "r5_bootstrap/checker") == 0 ||
        std::strcmp(identity, "r5_bootstrap/bootstrap") == 0)
    {
        image.width = 16;
        image.height = 16;
        image.pixels.resize(image.width * image.height);
        for (u32 y = 0; y < image.height; ++y)
        {
            for (u32 x = 0; x < image.width; ++x)
            {
                const bool light = ((x / 4) + (y / 4)) % 2 == 0;
                image.pixels[y * image.width + x] = light ? rgba8(220, 220, 220) : rgba8(45, 45, 52);
            }
        }
        return image;
    }

    if (std::strcmp(identity, "r5_bootstrap/loading_background") == 0)
    {
        image.width = 256;
        image.height = 192;
        image.pixels.resize(image.width * image.height);
        for (u32 y = 0; y < image.height; ++y)
        {
            for (u32 x = 0; x < image.width; ++x)
            {
                const float nx = static_cast<float>(x) / static_cast<float>(image.width - 1);
                const float ny = static_cast<float>(y) / static_cast<float>(image.height - 1);
                const float glow = 1.0f - _min(1.0f, _sqrt((nx - 0.5f) * (nx - 0.5f) * 2.2f +
                    (ny - 0.42f) * (ny - 0.42f) * 2.8f));
                const u32 red = static_cast<u32>(10.0f + glow * 20.0f + ny * 4.0f);
                const u32 green = static_cast<u32>(18.0f + glow * 35.0f + ny * 7.0f);
                const u32 blue = static_cast<u32>(28.0f + glow * 45.0f + ny * 10.0f);
                image.pixels[y * image.width + x] = rgba8(red, green, blue);
            }
        }
        return image;
    }

    if (std::strcmp(identity, "r5_bootstrap/loading_progress") == 0)
    {
        image.width = 64;
        image.height = 8;
        image.pixels.resize(image.width * image.height);
        for (u32 y = 0; y < image.height; ++y)
        {
            for (u32 x = 0; x < image.width; ++x)
            {
                const bool edge = y == 0 || y + 1 == image.height;
                const u32 green = edge ? 118u : 190u + (x * 45u / (image.width - 1));
                image.pixels[y * image.width + x] = rgba8(edge ? 28u : 65u, green, edge ? 138u : 210u);
            }
        }
        return image;
    }

    if (std::strcmp(identity, "r5_bootstrap/loading_decoration") == 0)
    {
        image.width = 32;
        image.height = 32;
        image.pixels.resize(image.width * image.height);
        for (u32 y = 0; y < image.height; ++y)
        {
            for (u32 x = 0; x < image.width; ++x)
            {
                const u32 distance = _min(_min(x, image.width - 1 - x), _min(y, image.height - 1 - y));
                const u32 alpha = distance < 2 ? 220u : (distance < 5 ? 96u : 24u);
                image.pixels[y * image.width + x] = rgba8(92, 178, 191, alpha);
            }
        }
        return image;
    }

    return image;
}
} // namespace

R5UIShader::R5UIShader(xray::render::r5::VulkanCore& core) noexcept : m_core(&core) {}

R5UIShader::~R5UIShader()
{
    release();
}

void R5UIShader::Copy(IUIShader& source)
{
    auto* r5_source = dynamic_cast<R5UIShader*>(&source);
    R_ASSERT2(r5_source, "R5UIShader can only copy another R5UIShader");
    if (!r5_source || r5_source == this)
        return;

    R_ASSERT2(r5_source->m_core == m_core, "R5UIShader cannot copy textures between Vulkan cores");
    if (r5_source->m_core != m_core)
    {
        release();
        return;
    }

    if (!r5_source->inited())
    {
        release();
        return;
    }

    create(r5_source->m_shader_name.c_str(), r5_source->m_texture_name.c_str(), true);
}

void R5UIShader::create(LPCSTR shader_name, LPCSTR texture_name, bool)
{
    release();
    if (xray::render::r5::valid_handle_value(m_texture))
    {
        Msg("! R5 UI texture replacement rejected while the previous texture is still live");
        return;
    }

    const LPCSTR resolved_texture = texture_name ? texture_name : shader_name;
    if (!has_bootstrap_identity(shader_name) || !has_bootstrap_identity(resolved_texture))
    {
        Msg("! R5 UI rejects non-bootstrap shader/texture identity: shader='%s', texture='%s'",
            shader_name ? shader_name : "(null)", resolved_texture ? resolved_texture : "(null)");
        return;
    }
    if (std::strcmp(shader_name, BootstrapShader) != 0)
    {
        Msg("! R5 UI bootstrap shader is unsupported: '%s'", shader_name);
        return;
    }

    m_shader_name = shader_name;
    m_texture_name = resolved_texture;
    if (!create_bootstrap_texture(resolved_texture))
    {
        Msg("! R5 UI bootstrap texture is unsupported or failed to create: '%s'", resolved_texture);
        release();
    }
}

bool R5UIShader::inited()
{
    if (!m_core || !xray::render::r5::valid_handle_value(m_texture) ||
        !xray::render::r5::valid_handle_value(
            m_core->bootstrap_ui_pipeline(xray::render::r5::UiTopology::TriangleList)))
        return false;

    xray::render::r5::SampledImageInfo info;
    if (!m_core->sampled_image_info(m_texture, info))
    {
        m_texture = {};
        m_width = 0;
        m_height = 0;
        return false;
    }

    m_width = info.width;
    m_height = info.height;
    return true;
}

void R5UIShader::release() noexcept
{
    if (m_core && xray::render::r5::valid_handle_value(m_texture))
    {
        if (!m_core->destroy_sampled_image(m_texture))
        {
            xray::render::r5::SampledImageInfo info;
            if (m_core->sampled_image_info(m_texture, info))
            {
                Msg("! R5 UI texture release deferred or rejected for '%s'", m_texture_name.c_str());
                return;
            }
        }
    }
    m_texture = {};
    m_width = 0;
    m_height = 0;
    m_shader_name.clear();
    m_texture_name.clear();
}

xray::render::r5::UiPipelineHandle R5UIShader::bootstrap_pipeline(
    xray::render::r5::UiTopology topology) const noexcept
{
    if (!m_core || m_shader_name != BootstrapShader)
        return {};
    return m_core->bootstrap_ui_pipeline(topology);
}

xray::render::r5::TextureHandle R5UIShader::texture() const noexcept { return m_texture; }
u32 R5UIShader::width() const noexcept { return m_width; }
u32 R5UIShader::height() const noexcept { return m_height; }
LPCSTR R5UIShader::shader_name() const noexcept { return m_shader_name.c_str(); }
LPCSTR R5UIShader::texture_name() const noexcept { return m_texture_name.c_str(); }

bool R5UIShader::create_bootstrap_texture(LPCSTR identity) noexcept
{
    try
    {
        GeneratedImage generated = generate_bootstrap_image(identity);
        if (generated.width == 0 || generated.height == 0 || generated.pixels.empty())
            return false;

        const xray::render::r5::TextureSubresource subresource = {
            0, 0, generated.width, generated.height, 0, generated.pixels.size() * sizeof(u32) };
        const xray::render::r5::TextureImageDescription description = {
            xray::render::r5::TextureFormat::Rgba8Unorm,
            generated.width,
            generated.height,
            1,
            1,
            false,
            reinterpret_cast<const std::byte*>(generated.pixels.data()),
            generated.pixels.size() * sizeof(u32),
            &subresource,
            1,
        };
        m_texture = m_core->create_sampled_image(description);
        if (!xray::render::r5::valid_handle_value(m_texture))
            return false;

        xray::render::r5::SampledImageInfo info;
        if (!m_core->sampled_image_info(m_texture, info))
        {
            m_core->destroy_sampled_image(m_texture);
            m_texture = {};
            return false;
        }
        m_width = info.width;
        m_height = info.height;
        return true;
    }
    catch (...)
    {
        return false;
    }
}

IUIShader* create_r5_ui_shader(xray::render::r5::VulkanCore& core)
{
    return xr_new<R5UIShader>(core);
}

void destroy_r5_ui_shader(IUIShader*& shader) noexcept
{
    auto* concrete = dynamic_cast<R5UIShader*>(shader);
    R_ASSERT2(!shader || concrete, "R5 UI shader destroy received a foreign implementation");
    if (!concrete)
        return;
    shader = nullptr;
    xr_delete(concrete);
}
