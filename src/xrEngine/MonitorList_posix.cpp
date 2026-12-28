#ifdef XR_MODULES
#include <SDL3/SDL.h>
#include "xrModules.h"
#include "macros/imgui.h"
import std.compat;
import xr.cdb2;
import xr.core;
import xr.engine14;
#endif
#ifndef XR_MODULES
#include "stdafx.h"
#include "MonitorList.h"
#endif

#include <SDL3/SDL.h>

ENGINE_API xr_token* vid_monitor_token = nullptr;
ENGINE_API xr_string vid_monitor_name = "Auto";
ENGINE_API volatile long g_monitor_list_dirty = 0;

namespace
{
xr_vector<HMONITOR> monitor_handles;

HMONITOR to_monitor_handle(SDL_DisplayID display) noexcept
{
    return reinterpret_cast<HMONITOR>(static_cast<uintptr_t>(display));
}
} // namespace

void fill_vid_monitor_list()
{
    if (vid_monitor_token)
        return;

    int display_count = 0;
    SDL_DisplayID* displays = SDL_GetDisplays(&display_count);
    if (!displays)
    {
        Msg("! vid_monitor: SDL_GetDisplays failed: %s", SDL_GetError());
        display_count = 0;
    }

    vid_monitor_token = xr_alloc<xr_token>(display_count + 2);
    vid_monitor_token[0].name = xr_strdup("Auto");
    vid_monitor_token[0].id = 0;
    monitor_handles.push_back(nullptr);

    for (int index = 0; index < display_count; ++index)
    {
        const char* name = SDL_GetDisplayName(displays[index]);
        if (!name || !name[0])
            name = "Display";

        vid_monitor_token[index + 1].name = xr_strdup(name);
        vid_monitor_token[index + 1].id = index + 1;
        monitor_handles.push_back(to_monitor_handle(displays[index]));
    }

    vid_monitor_token[display_count + 1].name = nullptr;
    vid_monitor_token[display_count + 1].id = -1;
    SDL_free(displays);

    Msg("* vid_monitor: enumerated %d monitor(s) through SDL", display_count);
}

void free_vid_monitor_list()
{
    if (!vid_monitor_token)
        return;

    for (int index = 0; vid_monitor_token[index].name; ++index)
        xr_free(vid_monitor_token[index].name);

    xr_free(vid_monitor_token);
    vid_monitor_token = nullptr;
    monitor_handles.clear();
}

HMONITOR ResolveSelectedMonitor()
{
    if (vid_monitor_name.empty() || vid_monitor_name == "Auto" || !vid_monitor_token)
        return nullptr;

    for (u32 index = 1; vid_monitor_token[index].name; ++index)
    {
        if (xr_strcmp(vid_monitor_token[index].name, vid_monitor_name.c_str()) == 0 &&
            index < monitor_handles.size())
            return monitor_handles[index];
    }

    Msg("! vid_monitor: '%s' not found on this system, using Auto", vid_monitor_name.c_str());
    return nullptr;
}

void refresh_vid_monitor_list()
{
    Msg("* vid_monitor: live-refresh triggered");
    free_vid_monitor_list();
    fill_vid_monitor_list();
}
