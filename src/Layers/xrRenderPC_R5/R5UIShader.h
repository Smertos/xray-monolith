#pragma once

#include "../../Include/xrRender/UIShader.h"
#include "R5DrawPacket.h"

#include <string>

namespace xray::render::r5
{
class VulkanCore;
}

class R5UIShader final : public IUIShader
{
public:
    explicit R5UIShader(xray::render::r5::VulkanCore& core) noexcept;
    ~R5UIShader() override;

    R5UIShader(const R5UIShader&) = delete;
    R5UIShader& operator=(const R5UIShader&) = delete;

    void Copy(IUIShader& source) override;
    void create(LPCSTR shader_name, LPCSTR texture_name = nullptr, bool no_cache = false) override;
    bool inited() override;

    void release() noexcept;
    xray::render::r5::UiPipelineHandle bootstrap_pipeline(
        xray::render::r5::UiTopology topology) const noexcept;
    xray::render::r5::TextureHandle texture() const noexcept;
    u32 width() const noexcept;
    u32 height() const noexcept;
    LPCSTR shader_name() const noexcept;
    LPCSTR texture_name() const noexcept;

private:
    bool create_bootstrap_texture(LPCSTR identity) noexcept;

    xray::render::r5::VulkanCore* m_core = nullptr;
    xray::render::r5::TextureHandle m_texture;
    u32 m_width = 0;
    u32 m_height = 0;
    std::string m_shader_name;
    std::string m_texture_name;
};

IUIShader* create_r5_ui_shader(xray::render::r5::VulkanCore& core);
void destroy_r5_ui_shader(IUIShader*& shader) noexcept;
