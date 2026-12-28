#pragma once

#ifndef XR_MODULES
#include "../../Include/xrRender/FontRender.h"
#include "../../xrEngine/MbHelpers.h"
#include "R5DrawPacket.h"
#endif
#include "R5UIShader.h"

#include <array>
#include <vector>

namespace xray::render::r5
{
class VulkanCore;
struct UiState;
}

class R5FontRender final : public IFontRender
{
public:
    R5FontRender(R5UiResourceStore* resources, xray::render::r5::UiState* ui_state) noexcept;

    void Initialize(LPCSTR shader, LPCSTR texture) override;
    void OnRender(CGameFont& owner) override;

    LPCSTR shader_identity() const noexcept;
    LPCSTR texture_identity() const noexcept;

private:
    void append_glyph(float left, float top, float right, float bottom,
        float u0, float v0, float u1, float v1, u32 top_color, u32 bottom_color);

    xray::render::r5::VulkanCore* core_ = nullptr;
    xray::render::r5::UiState* ui_state_ = nullptr;
    R5UIShader shader_;
    std::vector<xray::render::r5::VertexTL> vertices_;
    std::vector<u32> indices_;
    std::array<wide_char, MAX_MB_CHARS> wide_scratch_ = {};
};
