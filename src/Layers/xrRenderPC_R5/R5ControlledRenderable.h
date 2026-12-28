#pragma once

#ifndef XR_MODULES
#include "../../xrCDB/ISpatial.h"
#include "../../xrEngine/IRenderable.h"
#endif

#include <cstddef>

class R5RenderInterface;
class R5RenderVisual;

class R5ControlledRenderable final : public ISpatial, public IRenderable
{
public:
    R5ControlledRenderable(R5RenderInterface& owner, ISpatial_DB& space,
        R5RenderVisual& visual, const Fmatrix& transform, std::size_t ordinal) noexcept;
    ~R5ControlledRenderable() override;

    R5ControlledRenderable(const R5ControlledRenderable&) = delete;
    R5ControlledRenderable& operator=(const R5ControlledRenderable&) = delete;

    bool valid() const noexcept;
    std::size_t ordinal() const noexcept;
    R5RenderVisual* visual() const noexcept;
    bool replace_visual(R5RenderVisual& visual) noexcept;

    IRenderable* dcast_Renderable() override;
    void renderable_Render() override;

private:
    R5RenderInterface& owner_;
    std::size_t ordinal_ = 0;
    bool valid_ = false;
};
