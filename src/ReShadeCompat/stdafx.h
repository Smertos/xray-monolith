#pragma once
#ifdef __MINGW32__
#include <guiddef.h>
#endif
#define IMGUI_DISABLE_INCLUDE_IMCONFIG_H
#define ImTextureID ImU64
#include <imgui/imgui.h>
#include <reshade/reshade.hpp>
