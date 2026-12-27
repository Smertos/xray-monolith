// The console commands behind the video options change the window at once. A
// stand-in renderer records the size that the swapchain would get.
#include "StdAfx.h"

#include "../../Include/xrRender/RenderDeviceRender.h"
#include "../xrEngine/XR_IOConsole.h"
#include "../xrEngine/xr_input.h"

#include <SDL3/SDL.h>
#include <cstdio>
#include <cstdlib>
#include <string>

extern u32 g_screenmode;
LPCSTR vid_modes_string();

namespace video_settings_tests
{
void require(bool condition, const std::string& message)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s\n", message.c_str());
    std::fflush(stderr);
    std::_Exit(EXIT_FAILURE);
}

class RecordingRender final : public IRenderDeviceRender
{
public:
    void Reset(HWND, u32& width, u32& height, float& half_width, float& half_height) override
    {
        width = Device.clientWidth;
        height = Device.clientHeight;
        half_width = width * 0.5f;
        half_height = height * 0.5f;
        ++resets;
    }
    void Copy(IRenderDeviceRender&) override {}
    void setGamma(float) override {}
    void setBrightness(float) override {}
    void setContrast(float) override {}
    void updateGamma() override {}
    void OnDeviceDestroy(BOOL) override {}
    void ValidateHW() override {}
    void DestroyHW() override {}
    void SetupStates() override {}
    void OnDeviceCreate(LPCSTR) override {}
    void Create(HWND, u32&, u32&, float&, float&, bool) override {}
    void SetupGPU(BOOL, BOOL, BOOL) override {}
    void overdrawBegin() override {}
    void overdrawEnd() override {}
    void DeferredLoad(BOOL) override {}
    void ResourcesDeferredUpload() override {}
    void ResourcesDeferredUnload() override {}
    void ResourcesGetMemoryUsage(u32& a, u32& b, u32& c, u32& d) override { a = b = c = d = 0; }
    void ResourcesDestroyNecessaryTextures() override {}
    void ResourcesStoreNecessaryTextures() override {}
    void ResourcesDumpMemoryUsage() override {}
    void ResourcesPrefetchCreateTexture(LPCSTR) override {}
    bool HWSupportsShaderYUV2RGB() override { return false; }
    DeviceState GetDeviceState() override { return dsOK; }
    BOOL GetForceGPU_REF() override { return TRUE; }
    u32 GetCacheStatPolys() override { return 0; }
    void Begin() override {}
    void Clear() override {}
    void End() override {}
    void ClearTarget() override {}
    void SetCacheXform(Fmatrix&, Fmatrix&) override {}
    void SetCacheXform_prev(Fmatrix&, Fmatrix&) override {}
    void OnAssetsChanged() override {}

    int resets = 0;
};

RecordingRender render;

void execute(LPCSTR command)
{
    render.resets = 0;
    Console->Execute(command);
}

void require_size(LPCSTR step, u32 width, u32 height)
{
    require(Device.dwWidth == width && Device.dwHeight == height &&
            Device.clientWidth == width && Device.clientHeight == height,
        std::string(step) + ": expected " + std::to_string(width) + "x" + std::to_string(height) +
        ", the swapchain has " + std::to_string(Device.dwWidth) + "x" + std::to_string(Device.dwHeight) +
        ", the mouse area " + std::to_string(Device.clientWidth) + "x" + std::to_string(Device.clientHeight));
}

SDL_Window* window()
{
    int count = 0;
    SDL_Window** const windows = SDL_GetWindows(&count);
    require(count == 1, "expected one window");
    SDL_Window* const result = windows[0];
    SDL_free(windows);
    return result;
}
} // namespace video_settings_tests

int VideoSettingsTests(int, char**)
{
    using namespace video_settings_tests;
    // Has a virtual display, and Vulkan like the real window.
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    Core._initialize("video_settings", nullptr, FALSE);
    Device.Initialize();
    pInput = xr_new<CInput>();
    // The console reads one value of system.ltx.
    char config[] = "[sound]\nocclusion_scale = 1\n";
    IReader config_reader(config, sizeof(config) - 1);
    pSettings = xr_new<CInifile>(&config_reader);
    Console = xr_new<CConsole>();
    Console->Initialize();
    Device.m_pRender = &render;

    const SDL_DisplayMode* const desktop = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay());
    require(desktop != nullptr, "no display");
    const u32 desktop_width = desktop->w;
    const u32 desktop_height = desktop->h;

    // Before the device is ready, commands from user.ltx only store values.
    execute("rs_screenmode windowed");
    execute("vid_mode 640x360");
    require(render.resets == 0, "a command changed the device before it was ready");
    Device.b_is_Ready = TRUE;
    Device.RefreshVideoModes();

    execute("vid_restart");
    require_size("vid_restart with new settings", 640, 360);
    execute("vid_mode 800x600");
    require_size("vid_mode", 800, 600);
    execute("rs_screenmode borderless");
    require_size("windowed to borderless", desktop_width, desktop_height);
    execute("vid_mode 640x480");
    require_size("vid_mode in borderless", desktop_width, desktop_height);
    execute("rs_screenmode windowed");
    require_size("borderless to windowed", 640, 480);
    execute("rs_screenmode fullscreen");
    execute("rs_screenmode borderless");
    require_size("fullscreen to borderless", desktop_width, desktop_height);
    execute("rs_screenmode fullscreen");
    execute("rs_screenmode windowed");
    require_size("fullscreen to windowed", 640, 480);

    // The player drags the border. The device follows and does not fight back.
    SDL_SetWindowSize(window(), 700, 500);
    execute("vid_restart");
    int width = 0;
    int height = 0;
    SDL_GetWindowSize(window(), &width, &height);
    require(width == 700 && height == 500, "vid_restart undid a size that the player chose");
    execute("vid_mode 640x480");
    require_size("vid_mode with the stored size", 640, 480);

    execute("vid_mode 0x480");
    execute("vid_mode nonsense");
    require_size("an invalid vid_mode", 640, 480);

    const std::string modes = std::string(",") + vid_modes_string() + ",";
    const std::string desktop_mode = std::to_string(desktop_width) + "x" + std::to_string(desktop_height);
    require(modes.find("," + desktop_mode + ",") != std::string::npos, "the menu misses the desktop resolution: " + modes);
    require(modes.find(",640x480,") != std::string::npos, "the menu misses the current resolution: " + modes);

    std::puts("video settings: ok");
    std::fflush(stdout);
    // Without a level, the engine cannot shut down in order.
    std::_Exit(EXIT_SUCCESS);
}
