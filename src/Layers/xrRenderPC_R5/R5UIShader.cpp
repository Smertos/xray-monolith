#ifdef XR_MODULES
#include <string.h>
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/vulkan.h"
import std.compat;
import xr.cdb2;
import xr.core;
import xr.r5.pure;
import xr.r5.pure3;
import xr.r52;
import xr.r56;
#endif
#ifndef XR_MODULES
#include "../../xrEngine/stdafx.h"
#include "R5UIShader.h"

#include "R5DdsImage.h"
#include "R5SkyEffects.h"
#include "R5VulkanCore.h"
#endif

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <limits>
#include <vector>

namespace
{
bool canonical_relative_name(LPCSTR identity, xr_string& result, bool strip_texture_extension) noexcept
{
    result.clear();
    if (!identity || !identity[0])
        return false;

    try
    {
        const std::size_t length = std::strlen(identity);
        if (length == 0 || length > sizeof(string_path) - 8 || identity[0] == '/' || identity[0] == '\\')
            return false;

        result.reserve(length);
        bool segment_start = true;
        std::size_t segment_offset = 0;
        for (std::size_t index = 0; index < length; ++index)
        {
            const unsigned char raw = static_cast<unsigned char>(identity[index]);
            if (raw < 0x20u || raw == 0x7fu || raw == ':')
                return false;

            const char value = raw == '/' ? '\\' :
                (raw >= 'A' && raw <= 'Z' ? static_cast<char>(raw - 'A' + 'a') : static_cast<char>(raw));
            if (value == '\\')
            {
                if (segment_start)
                    return false;
                const std::size_t segment_length = result.size() - segment_offset;
                if ((segment_length == 1 && result[segment_offset] == '.') ||
                    (segment_length == 2 && result[segment_offset] == '.' && result[segment_offset + 1] == '.'))
                {
                    return false;
                }
                result.push_back(value);
                segment_start = true;
                segment_offset = result.size();
                continue;
            }

            result.push_back(value);
            segment_start = false;
        }

        if (segment_start)
            return false;
        const std::size_t final_segment_length = result.size() - segment_offset;
        if ((final_segment_length == 1 && result[segment_offset] == '.') ||
            (final_segment_length == 2 && result[segment_offset] == '.' && result[segment_offset + 1] == '.'))
        {
            return false;
        }

        if (strip_texture_extension)
        {
            static constexpr LPCSTR extensions[] = { ".dds", ".tga", ".bmp", ".ogm", ".gif" };
            for (LPCSTR extension : extensions)
            {
                const std::size_t extension_length = std::strlen(extension);
                if (result.size() >= extension_length &&
                    result.compare(result.size() - extension_length, extension_length, extension) == 0)
                {
                    result.resize(result.size() - extension_length);
                    break;
                }
            }
            if (result.empty() || result.back() == '\\')
                return false;
        }
        return true;
    }
    catch (...)
    {
        result.clear();
        return false;
    }
}

enum class SequenceProbeResult
{
    Missing,
    Invalid,
    Loaded,
};

struct SequenceDescriptor
{
    bool cycled = false;
    u32 fps = 0;
    xr_vector<xr_string> frames;
};

bool parse_positive_fps(LPCSTR text, u32& fps) noexcept
{
    fps = 0;
    if (!text || !text[0])
        return false;

    u32 value = 0;
    for (LPCSTR character = text; *character; ++character)
    {
        if (*character < '0' || *character > '9')
            return false;
        const u32 digit = static_cast<u32>(*character - '0');
        if (value > (std::numeric_limits<u32>::max() - digit) / 10u)
            return false;
        value = value * 10u + digit;
    }
    if (value == 0)
        return false;
    fps = static_cast<u32>(value);
    return true;
}

SequenceProbeResult read_sequence_descriptor(
    const xr_string& canonical_name, SequenceDescriptor& descriptor) noexcept
{
    descriptor = {};
    string_path resolved_path;
    if (!FS.exist(resolved_path, "$game_textures$", canonical_name.c_str(), ".seq"))
        return SequenceProbeResult::Missing;

    IReader* reader = FS.r_open(resolved_path);
    if (!reader)
    {
        Msg("! R5 UI failed to open sequence descriptor '%s'", resolved_path);
        return SequenceProbeResult::Invalid;
    }

    try
    {
        string_path line;
        if (reader->eof())
        {
            Msg("! R5 UI sequence descriptor is empty: '%s'", resolved_path);
            FS.r_close(reader);
            return SequenceProbeResult::Invalid;
        }

        reader->r_string(line, sizeof(line));
        if (0 == stricmp(line, "cycled"))
        {
            descriptor.cycled = true;
            if (reader->eof())
            {
                Msg("! R5 UI sequence descriptor has no FPS: '%s'", resolved_path);
                FS.r_close(reader);
                return SequenceProbeResult::Invalid;
            }
            reader->r_string(line, sizeof(line));
        }
        _Trim(line);

        if (!parse_positive_fps(line, descriptor.fps))
        {
            Msg("! R5 UI sequence descriptor has invalid FPS '%s': '%s'", line, resolved_path);
            FS.r_close(reader);
            return SequenceProbeResult::Invalid;
        }

        while (!reader->eof())
        {
            reader->r_string(line, sizeof(line));
            _Trim(line);
            if (!line[0])
                continue;

            xr_string canonical_frame;
            if (!canonical_relative_name(line, canonical_frame, true))
            {
                Msg("! R5 UI sequence descriptor has non-canonical frame '%s': '%s'", line, resolved_path);
                FS.r_close(reader);
                return SequenceProbeResult::Invalid;
            }
            descriptor.frames.push_back(std::move(canonical_frame));
        }
        FS.r_close(reader);

        if (descriptor.frames.empty())
        {
            Msg("! R5 UI sequence descriptor has no frames: '%s'", resolved_path);
            return SequenceProbeResult::Invalid;
        }
        return SequenceProbeResult::Loaded;
    }
    catch (...)
    {
        FS.r_close(reader);
        descriptor = {};
        Msg("! R5 UI failed to parse sequence descriptor '%s'", resolved_path);
        return SequenceProbeResult::Invalid;
    }
}

bool read_texture_bytes(const xr_string& canonical_name,
    std::vector<std::byte>& bytes, string_path& resolved_path) noexcept
{
    static constexpr LPCSTR aliases[] = { "$level$", "$game_saves$", "$game_textures$" };
    resolved_path[0] = 0;
    for (LPCSTR alias : aliases)
    {
        if (!FS.exist(resolved_path, alias, canonical_name.c_str(), ".dds"))
            continue;

        IReader* reader = FS.r_open(resolved_path);
        if (!reader)
            return false;
        try
        {
            const std::size_t length = reader->length();
            bytes.resize(length);
            if (length != 0)
                std::memcpy(bytes.data(), reader->pointer(), length);
            FS.r_close(reader);
            return true;
        }
        catch (...)
        {
            FS.r_close(reader);
            bytes.clear();
            return false;
        }
    }
    return false;
}
} // namespace

R5UiResourceStore::R5UiResourceStore(xray::render::r5::VulkanCore& core) noexcept : core_(&core) {}

R5UiResourceStore::~R5UiResourceStore()
{
    collect_unused_textures();
    for (const auto& [name, entry] : textures_)
    {
        if (entry.references != 0)
            Msg("! R5 UI resource '%s' retained %u reference(s) at factory teardown", name.c_str(), entry.references);
        else
            Msg("! R5 UI resource '%s' could not be destroyed at factory teardown", name.c_str());
    }
}

void R5UiResourceStore::collect_unused_textures() noexcept
{
    for (auto entry = textures_.begin(); entry != textures_.end();)
    {
        if (entry->second.references == 0 && core_->destroy_sampled_image(entry->second.texture))
            entry = textures_.erase(entry);
        else
            ++entry;
    }
}

bool R5UiResourceStore::acquire_texture(
    LPCSTR identity, R5UiTextureBinding& binding, xr_string& canonical_name) noexcept
{
    binding = {};
    if (!canonical_relative_name(identity, canonical_name, true))
    {
        Msg("! R5 UI rejected non-canonical texture identity '%s'", identity ? identity : "(null)");
        return false;
    }

    const auto existing = textures_.find(canonical_name);
    if (existing != textures_.end())
    {
        xray::render::r5::SampledImageInfo info;
        if (!core_->sampled_image_info(existing->second.texture, info))
        {
            Msg("! R5 UI cached texture '%s' is no longer live", canonical_name.c_str());
            return false;
        }
        if (existing->second.references == std::numeric_limits<u32>::max())
        {
            Msg("! R5 UI texture reference count overflow for '%s'", canonical_name.c_str());
            return false;
        }
        ++existing->second.references;
        binding = { existing->second.texture, existing->second.width, existing->second.height };
        return true;
    }

    xray::render::r5::TextureHandle texture;
    u32 width = 0;
    u32 height = 0;
    if (canonical_name == "$null")
    {
        const std::array<std::byte, 4> white = {
            std::byte{ 0xff }, std::byte{ 0xff }, std::byte{ 0xff }, std::byte{ 0xff }
        };
        const xray::render::r5::TextureSubresource subresource = { 0, 0, 1, 1, 0, white.size() };
        const xray::render::r5::TextureImageDescription image = {
            xray::render::r5::TextureFormat::Rgba8Unorm,
            1,
            1,
            1,
            1,
            false,
            white.data(),
            white.size(),
            &subresource,
            1,
        };
        texture = core_->create_sampled_image(image);
        width = 1;
        height = 1;
    }
    else
    {
        std::vector<std::byte> bytes;
        string_path resolved_path;
        if (!read_texture_bytes(canonical_name, bytes, resolved_path))
        {
            Msg("! R5 UI canonical texture was not found: '%s'", canonical_name.c_str());
            return false;
        }

        const xray::render::r5::DdsParseResult parsed =
            xray::render::r5::parse_dds(bytes.data(), bytes.size());
        if (!parsed)
        {
            Msg("! R5 UI rejected DDS '%s' at byte %zu: %s", resolved_path, parsed.failure_offset,
                xray::render::r5::dds_failure_string(parsed.failure));
            return false;
        }
        if (parsed.info.cube || parsed.info.array_layers != 1)
        {
            Msg("! R5 UI rejects non-2D texture '%s'", resolved_path);
            return false;
        }

        texture = core_->create_sampled_image(parsed.image_description());
        width = parsed.info.width;
        height = parsed.info.height;
        if (!xray::render::r5::valid_handle_value(texture))
            Msg("! R5 UI failed to admit canonical texture '%s'", resolved_path);
    }
    if (!xray::render::r5::valid_handle_value(texture))
        return false;

    try
    {
        const TextureEntry entry = { texture, width, height, 1 };
        const auto [position, inserted] = textures_.emplace(canonical_name, entry);
        if (!inserted)
        {
            core_->destroy_sampled_image(texture);
            return false;
        }
        binding = { position->second.texture, position->second.width, position->second.height };
        return true;
    }
    catch (...)
    {
        core_->destroy_sampled_image(texture);
        return false;
    }
}

void R5UiResourceStore::release_texture(
    const xr_string& canonical_name, xray::render::r5::TextureHandle texture) noexcept
{
    const auto entry = textures_.find(canonical_name);
    if (entry == textures_.end() || entry->second.texture != texture || entry->second.references == 0)
    {
        Msg("! R5 UI rejected a foreign or duplicate texture release for '%s'", canonical_name.c_str());
        return;
    }

    --entry->second.references;
    collect_unused_textures();
}

xray::render::r5::VulkanCore& R5UiResourceStore::core() const noexcept
{
    return *core_;
}

R5UIShader::R5UIShader(R5UiResourceStore* resources) noexcept : resources_(resources)
{
    R_ASSERT2(resources_, "R5 UI shader requires a resource store");
}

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
    R_ASSERT2(r5_source->resources_ == resources_, "R5UIShader cannot copy between resource stores");
    if (r5_source->resources_ != resources_ || !r5_source->inited())
    {
        release();
        return;
    }
    if (r5_source->sequence_frames_.empty())
    {
        create(r5_source->shader_name_.c_str(), r5_source->texture_name_.c_str(), false);
        return;
    }

    xr_string shader_name;
    xr_string texture_name;
    std::vector<SequenceFrame> frames;
    try
    {
        shader_name = r5_source->shader_name_;
        texture_name = r5_source->texture_name_;
        frames.reserve(r5_source->sequence_frames_.size());
        for (const SequenceFrame& source_frame : r5_source->sequence_frames_)
        {
            R5UiTextureBinding binding;
            xr_string canonical_name;
            if (!resources_->acquire_texture(source_frame.canonical_name.c_str(), binding, canonical_name))
            {
                for (const SequenceFrame& frame : frames)
                    resources_->release_texture(frame.canonical_name, frame.binding.texture);
                return;
            }
            try
            {
                frames.push_back({ binding, canonical_name });
            }
            catch (...)
            {
                resources_->release_texture(canonical_name, binding.texture);
                throw;
            }
        }

        release();
        shader_name_ = std::move(shader_name);
        texture_name_ = std::move(texture_name);
        sequence_frames_ = std::move(frames);
        sequence_mspf_ = r5_source->sequence_mspf_;
        sequence_cycled_ = r5_source->sequence_cycled_;
        width_ = r5_source->width_;
        height_ = r5_source->height_;
    }
    catch (...)
    {
        for (const SequenceFrame& frame : frames)
            resources_->release_texture(frame.canonical_name, frame.binding.texture);
    }
}

void R5UIShader::create(LPCSTR shader_name, LPCSTR texture_name, bool)
{
    release();

    xr_string canonical_shader;
    if (!canonical_relative_name(shader_name, canonical_shader, false))
    {
        Msg("! R5 UI rejected non-canonical shader identity '%s'", shader_name ? shader_name : "(null)");
        return;
    }

    const LPCSTR requested_texture = texture_name ? texture_name : "$null";
    xr_string canonical_texture;
    if (!canonical_relative_name(requested_texture, canonical_texture, true))
    {
        Msg("! R5 UI rejected non-canonical texture identity '%s'",
            requested_texture ? requested_texture : "(null)");
        return;
    }

    // R5UIRender hands these to the scene, which has its own textures.
    if (canonical_shader == "effects\\bullet_tracer" || canonical_shader == "hud\\p3d")
        r5_request_effect_texture(canonical_texture.c_str());

    SequenceDescriptor descriptor;
    const SequenceProbeResult sequence_result = read_sequence_descriptor(canonical_texture, descriptor);
    if (sequence_result == SequenceProbeResult::Invalid)
        return;
    if (sequence_result == SequenceProbeResult::Loaded)
    {
        std::vector<SequenceFrame> frames;
        const auto release_frames = [this](std::vector<SequenceFrame>& retained) noexcept
        {
            for (const SequenceFrame& frame : retained)
            {
                if (xray::render::r5::valid_handle_value(frame.binding.texture))
                    resources_->release_texture(frame.canonical_name, frame.binding.texture);
            }
            retained.clear();
        };

        try
        {
            frames.reserve(descriptor.frames.size());
            for (const xr_string& frame_name : descriptor.frames)
            {
                R5UiTextureBinding frame_binding;
                xr_string admitted_name;
                if (!resources_->acquire_texture(frame_name.c_str(), frame_binding, admitted_name))
                {
                    release_frames(frames);
                    return;
                }
                if (!frames.empty() &&
                    (frame_binding.width != frames.front().binding.width ||
                        frame_binding.height != frames.front().binding.height))
                {
                    Msg("! R5 UI sequence frame '%s' has incompatible dimensions %ux%u; expected %ux%u",
                        admitted_name.c_str(), frame_binding.width, frame_binding.height,
                        frames.front().binding.width, frames.front().binding.height);
                    resources_->release_texture(admitted_name, frame_binding.texture);
                    release_frames(frames);
                    return;
                }

                try
                {
                    frames.push_back({ frame_binding, admitted_name });
                }
                catch (...)
                {
                    resources_->release_texture(admitted_name, frame_binding.texture);
                    throw;
                }
            }

            shader_name_ = std::move(canonical_shader);
            texture_name_ = std::move(canonical_texture);
            sequence_frames_ = std::move(frames);
            sequence_mspf_ = std::max(1u, 1000u / descriptor.fps);
            sequence_cycled_ = descriptor.cycled;
            width_ = sequence_frames_.front().binding.width;
            height_ = sequence_frames_.front().binding.height;
            return;
        }
        catch (...)
        {
            release_frames(frames);
            return;
        }
    }

    R5UiTextureBinding binding;
    xr_string admitted_name;
    if (!resources_->acquire_texture(canonical_texture.c_str(), binding, admitted_name))
        return;

    shader_name_ = std::move(canonical_shader);
    texture_name_ = std::move(admitted_name);
    texture_ = binding.texture;
    width_ = binding.width;
    height_ = binding.height;
}

bool R5UIShader::inited()
{
    const xray::render::r5::TextureHandle first_texture =
        sequence_frames_.empty() ? texture_ : sequence_frames_.front().binding.texture;
    if (!resources_ || !xray::render::r5::valid_handle_value(first_texture) ||
        !xray::render::r5::valid_handle_value(
            resources_->core().bootstrap_ui_pipeline(xray::render::r5::UiTopology::TriangleList)))
    {
        return false;
    }

    xray::render::r5::SampledImageInfo info;
    if (!resources_->core().sampled_image_info(first_texture, info))
        return false;
    width_ = info.width;
    height_ = info.height;
    return true;
}

void R5UIShader::release() noexcept
{
    if (resources_)
    {
        if (xray::render::r5::valid_handle_value(texture_))
            resources_->release_texture(texture_name_, texture_);
        for (const SequenceFrame& frame : sequence_frames_)
        {
            if (xray::render::r5::valid_handle_value(frame.binding.texture))
                resources_->release_texture(frame.canonical_name, frame.binding.texture);
        }
    }
    texture_ = {};
    sequence_frames_.clear();
    sequence_mspf_ = 0;
    sequence_cycled_ = false;
    width_ = 0;
    height_ = 0;
    shader_name_.clear();
    texture_name_.clear();
}

xray::render::r5::UiPipelineHandle R5UIShader::pipeline(
    xray::render::r5::UiTopology topology) const noexcept
{
    if (!resources_ || shader_name_.empty())
        return {};
    return resources_->core().bootstrap_ui_pipeline(topology);
}

xray::render::r5::TextureHandle R5UIShader::texture(u32 time_ms) const noexcept
{
    if (sequence_frames_.empty())
        return texture_;

    const u64 frame_count = static_cast<u64>(sequence_frames_.size());
    const u64 frame = time_ms / sequence_mspf_;
    u64 frame_id = 0;
    if (sequence_cycled_)
    {
        frame_id = frame % (frame_count * 2u);
        if (frame_id >= frame_count)
            frame_id = (frame_count - 1u) - (frame_id % frame_count);
    }
    else
    {
        frame_id = frame % frame_count;
    }
    return sequence_frames_[static_cast<std::size_t>(frame_id)].binding.texture;
}

u32 R5UIShader::width() const noexcept { return width_; }
u32 R5UIShader::height() const noexcept { return height_; }
LPCSTR R5UIShader::shader_name() const noexcept { return shader_name_.c_str(); }
LPCSTR R5UIShader::texture_name() const noexcept { return texture_name_.c_str(); }

IUIShader* create_r5_ui_shader(R5UiResourceStore& resources)
{
    return xr_new<R5UIShader>(&resources);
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
