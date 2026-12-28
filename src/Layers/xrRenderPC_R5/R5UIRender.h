#pragma once

#ifndef XR_MODULES
#include "../../Include/xrRender/UIRender.h"
#include "R5GameplayScene.h"
#include "R5DrawPacket.h"
#endif
#include "R5UIState.h"

#include <vector>

namespace xray::render::r5
{
class VulkanCore;
}

class R5UIShader;

class R5UIRender final : public IUIRender
{
public:
    R5UIRender(xray::render::r5::VulkanCore* core, xray::render::r5::UiState* state) noexcept;
    ~R5UIRender() = default;

    void CreateUIGeom() override;
    void DestroyUIGeom() override;
    void SetShader(IUIShader& shader) override;
    void SetAlphaRef(int aref) override;
    void SetScissor(Irect* rect = nullptr) override;
    void GetActiveTextureResolution(Fvector2& resolution) override;
    void PushPoint(float x, float y, float z, u32 color, float u, float v) override;
    void StartPrimitive(u32 max_vertices, ePrimitiveType primitive_type, ePointType point_type) override;
    void FlushPrimitive() override;
    LPCSTR UpdateShaderName(LPCSTR texture_name, LPCSTR shader_name) override;
    void CacheSetXformWorld(const Fmatrix& matrix) override;
    void CacheSetCullMode(CullMode mode) override;

private:
    bool valid_primitive(ePrimitiveType primitive_type, ePointType point_type) const noexcept;
    xray::render::r5::UiTopology topology() const noexcept;
    void build_indices();
    void reset_primitive() noexcept;

    xray::render::r5::VulkanCore* m_core = nullptr;
    xray::render::r5::UiState* m_state = nullptr;
    xray::render::r5::TextureHandle m_texture;
    u32 m_texture_width = 0;
    u32 m_texture_height = 0;
    bool m_shader_bound = false;
    std::vector<xray::render::r5::VertexTL> m_vertices;
    std::vector<u32> m_indices;
    // The points of pttLIT as the caller gave them.
    std::vector<xray::render::r5::R5CanonicalVertex> m_world_vertices;
    shared_str m_texture_name;
    // effects\\bullet_tracer, which R4 draws into the scene.
    bool m_is_tracer = false;
    // hud\\p3d.
    bool m_ignores_color = false;
    ePrimitiveType m_primitive_type = ptNone;
    ePointType m_point_type = pttNone;
    u32 m_max_vertices = 0;
    int m_alpha_ref = 0;
    bool m_geometry_created = false;
    Fmatrix m_world = {};
    CullMode m_cull_mode = cmNONE;
};

IUIRender* create_r5_ui_render(
    xray::render::r5::VulkanCore& core, xray::render::r5::UiState& state);
void destroy_r5_ui_render(IUIRender*& renderer) noexcept;
