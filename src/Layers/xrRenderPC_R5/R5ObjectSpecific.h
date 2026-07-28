#pragma once

#include "../../xrEngine/Render.h"

class R5ObjectSpecific final : public IRender_ObjectSpecific
{
public:
    void force_mode(u32 mode) override { mode_ = mode; }
    float get_luminocity() override { return luminance_; }
    float get_luminocity_hemi() override { return hemi_; }
    float* get_luminocity_hemi_cube() override { return hemi_cube_; }

private:
    u32 mode_ = TRACE_ALL;
    float luminance_ = 1.f;
    float hemi_ = 1.f;
    float hemi_cube_[6] = {1.f, 1.f, 1.f, 1.f, 1.f, 1.f};
};
