#!/usr/bin/env python3
"""window-device-tests.py IN OUT : R5VulkanDeviceTests on an SDL window, for drivers without VK_EXT_headless_surface."""
import sys,re
t=open(sys.argv[1]).read()
def r(a,b):
    global t; assert a in t,a; t=t.replace(a,b,1)
r("#include <dlfcn.h>","#include <dlfcn.h>\n#include <SDL3/SDL.h>\n#include <SDL3/SDL_vulkan.h>")
r("VK_EXT_HEADLESS_SURFACE_EXTENSION_NAME}","\"VK_KHR_win32_surface\"}")
a=t.index("        const auto create = reinterpret_cast<PFN_vkCreateHeadlessSurfaceEXT>"); b=t.index("    }",a)
t=t[:a]+"""        static SDL_Window* const window = [] { SDL_Init(SDL_INIT_VIDEO); return SDL_CreateWindow("xw", 320, 180, SDL_WINDOW_VULKAN | SDL_WINDOW_BORDERLESS); }();
        for (SDL_Event e; SDL_PollEvent(&e);) {}
        return window && SDL_Vulkan_CreateSurface(window, instance, nullptr, &surface);
"""+t[b:]
r("void Run(const char* name, void (*test)())\n{","const char* Only = nullptr;\nvoid Run(const char* name, void (*test)())\n{\n    if (Only && std::strcmp(Only, name)) return;\n    std::cout << \"RUN \" << name << std::endl;")
r("device.window = ResizedWindow;","device.window = ResizedWindow; { int n = 0; SDL_Window** w = SDL_GetWindows(&n); SDL_SetWindowSize(w[0], 200, 120); SDL_SyncWindow(w[0]); SDL_free(w); }")
r("int main()\n{","int main(int argc, char** argv)\n{\n    if (argc > 1) Only = argv[1];")
open(sys.argv[2],"w").write(t); print("\n".join(re.findall(r'    Run\("([A-Za-z0-9]+)"',t)))
