#pragma once

#ifndef XR_MODULES
#include "../../Include/xrRender/ApplicationRender.h"
#endif
#include "R5UIShader.h"

#include <string>

using R5LoadingProgressReader = float (*)(const CApplication& application) noexcept;

class R5ApplicationRender final : public IApplicationRender
{
public:
    R5ApplicationRender(R5UiResourceStore* resources, R5LoadingProgressReader progress_reader) noexcept;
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
        float u0 = 0.0f, float v0 = 0.0f, float u1 = 1.0f, float v1 = 1.0f,
        u32 color = 0xffffffffu) noexcept;

    R5UiResourceStore* resources_ = nullptr;
    R5LoadingProgressReader progress_reader_ = nullptr;
    R5UIShader loading_atlas_;
    R5UIShader side_panels_;
    R5UIShader level_logo_;
    std::string level_logo_name_;
    bool loading_ = false;
};

IApplicationRender* create_r5_application_render(
    R5UiResourceStore& resources, R5LoadingProgressReader progress_reader);
void destroy_r5_application_render(IApplicationRender*& renderer) noexcept;
