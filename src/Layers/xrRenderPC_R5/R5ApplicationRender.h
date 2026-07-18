#pragma once

#include "../../Include/xrRender/ApplicationRender.h"
#include "R5UIShader.h"

#include <string>

namespace xray::render::r5
{
class VulkanCore;
}

using R5LoadingProgressReader = float (*)(const CApplication& application) noexcept;

class R5ApplicationRender final : public IApplicationRender
{
public:
    R5ApplicationRender(xray::render::r5::VulkanCore& core, R5LoadingProgressReader progress_reader) noexcept;
    ~R5ApplicationRender() override;

    R5ApplicationRender(const R5ApplicationRender&) = delete;
    R5ApplicationRender& operator=(const R5ApplicationRender&) = delete;

    void Copy(IApplicationRender& source) override;
    void LoadBegin() override;
    void destroy_loading_shaders() override;
    void setLevelLogo(LPCSTR logo_name) override;
    void load_draw_internal(CApplication& owner) override;
    void KillHW() override;

    LPCSTR retained_level_logo() const noexcept;

private:
    bool draw_quad(R5UIShader& shader, float left, float top, float right, float bottom,
        u32 color = 0xffffffffu, float u0 = 0.0f, float v0 = 0.0f,
        float u1 = 1.0f, float v1 = 1.0f) noexcept;

    xray::render::r5::VulkanCore* m_core = nullptr;
    R5LoadingProgressReader m_progress_reader = nullptr;
    R5UIShader m_background;
    R5UIShader m_progress;
    R5UIShader m_decoration;
    std::string m_level_logo_name;
    bool m_loading = false;
};

IApplicationRender* create_r5_application_render(
    xray::render::r5::VulkanCore& core, R5LoadingProgressReader progress_reader);
void destroy_r5_application_render(IApplicationRender*& renderer) noexcept;
