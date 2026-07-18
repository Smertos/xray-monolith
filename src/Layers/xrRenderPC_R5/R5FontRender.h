#pragma once

#include "../../Include/xrRender/FontRender.h"
#include "../../xrEngine/MbHelpers.h"
#include "R5DrawPacket.h"

#include <array>
#include <string>
#include <vector>

namespace xray::render::r5
{
class VulkanCore;
struct UiState;
}

struct R5FontBinding
{
    xray::render::r5::UiPipelineHandle pipeline;
    xray::render::r5::TextureHandle texture;
    u32 atlas_width = 0;
    u32 atlas_height = 0;

    bool installed() const noexcept;
};

class R5FontRender final : public IFontRender
{
public:
    R5FontRender(xray::render::r5::VulkanCore& core,
        xray::render::r5::UiState& ui_state, const R5FontBinding& binding) noexcept;

    void Initialize(LPCSTR shader, LPCSTR texture) override;
    void OnRender(CGameFont& owner) override;

    LPCSTR shader_identity() const noexcept;
    LPCSTR texture_identity() const noexcept;

private:
    void append_glyph(float left, float top, float right, float bottom,
        float u0, float v0, float u1, float v1, u32 top_color, u32 bottom_color);

    xray::render::r5::VulkanCore* core_ = nullptr;
    xray::render::r5::UiState* ui_state_ = nullptr;
    const R5FontBinding* binding_ = nullptr;
    std::string shader_identity_;
    std::string texture_identity_;
    std::vector<xray::render::r5::VertexTL> vertices_;
    std::vector<u32> indices_;
    std::array<wide_char, MAX_MB_CHARS> wide_scratch_ = {};
    bool initialized_ = false;
};
