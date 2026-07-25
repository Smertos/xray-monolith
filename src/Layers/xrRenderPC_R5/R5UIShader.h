#pragma once

#include "../../Include/xrRender/UIShader.h"
#include "R5DrawPacket.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace xray::render::r5
{
class VulkanCore;
}

struct R5UiTextureBinding
{
    xray::render::r5::TextureHandle texture;
    u32 width = 0;
    u32 height = 0;
};

class R5UiResourceStore final
{
public:
    explicit R5UiResourceStore(xray::render::r5::VulkanCore& core) noexcept;
    ~R5UiResourceStore();

    R5UiResourceStore(const R5UiResourceStore&) = delete;
    R5UiResourceStore& operator=(const R5UiResourceStore&) = delete;

    bool acquire_texture(LPCSTR identity, R5UiTextureBinding& binding, std::string& canonical_name) noexcept;
    void release_texture(const std::string& canonical_name,
        xray::render::r5::TextureHandle texture) noexcept;

    xray::render::r5::VulkanCore& core() const noexcept;

private:
    void collect_unused_textures() noexcept;

    struct TextureEntry
    {
        xray::render::r5::TextureHandle texture;
        u32 width = 0;
        u32 height = 0;
        u32 references = 0;
    };

    xray::render::r5::VulkanCore* core_ = nullptr;
    std::unordered_map<std::string, TextureEntry> textures_;
};

class R5UIShader final : public IUIShader
{
public:
    explicit R5UIShader(R5UiResourceStore* resources) noexcept;
    ~R5UIShader() override;

    R5UIShader(const R5UIShader&) = delete;
    R5UIShader& operator=(const R5UIShader&) = delete;

    void Copy(IUIShader& source) override;
    void create(LPCSTR shader_name, LPCSTR texture_name = nullptr, bool no_cache = false) override;
    bool inited() override;

    void release() noexcept;
    xray::render::r5::UiPipelineHandle pipeline(
        xray::render::r5::UiTopology topology) const noexcept;
    xray::render::r5::TextureHandle texture(u32 time_ms) const noexcept;
    u32 width() const noexcept;
    u32 height() const noexcept;
    LPCSTR shader_name() const noexcept;
    LPCSTR texture_name() const noexcept;

private:
    struct SequenceFrame
    {
        R5UiTextureBinding binding;
        std::string canonical_name;
    };

    R5UiResourceStore* resources_ = nullptr;
    xray::render::r5::TextureHandle texture_;
    std::vector<SequenceFrame> sequence_frames_;
    u32 sequence_mspf_ = 0;
    bool sequence_cycled_ = false;
    u32 width_ = 0;
    u32 height_ = 0;
    std::string shader_name_;
    std::string texture_name_;
};

IUIShader* create_r5_ui_shader(R5UiResourceStore& resources);
void destroy_r5_ui_shader(IUIShader*& shader) noexcept;
