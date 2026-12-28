module;
#include "xrModules.h"
#include "macros/imgui.h"
export module xr.engine2;
import std.compat;
export import xr.cdb;
export import xr.core;
export import xr.engine.pure;
export extern "C++"
{
#include "xrEngine/EngineAPI.h"
#include "xrEngine/ISheduled.h"
#include "xrEngine/pure.h"
#include "xrEngine/Stats.h"
#include "Include/xrRender/FactoryPtr.h"
#include "Include/xrRender/StatsRender.h"
#include "Include/xrRender/RenderDeviceRender.h"
#include "xrEngine/QuitLifecycle.h"
#include "xrEngine/IInputReceiver.h"
#include "Include/xrRender/ImGuiRender.h"
#include "xrEngine/imgui_base.h"
#include "xrEngine/device.h"
#include "Include/xrRender/FontRender.h"
#include "xrCDB/Frustum.h"
#include "Include/xrRender/EnvironmentRender.h"
#include "Include/xrRender/StatGraphRender.h"
#include "Include/xrRender/UIShader.h"
#include "Include/xrRender/WallMarkArray.h"
}
