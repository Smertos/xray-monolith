#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <cstdio>
#include <vector>
#include <stdexcept>
static int SDLCALL watch(void* u, SDL_Event*) { ++*static_cast<int*>(u); return 1; }
static bool SDLCALL filt(void* u, SDL_Event* e) { return watch(u, e); }
static int SDLCALL worker(void* p) { thread_local int t = 3; try { throw std::runtime_error("x"); } catch (std::exception&) { *static_cast<int*>(p) = ++t; } return 9; }
int main() {
  int events = 0; if (!SDL_Init(SDL_INIT_VIDEO)) { std::printf("SDL_Init: %s\n", SDL_GetError()); return 1; }
  SDL_AddEventWatch(filt, &events); int v = SDL_GetVersion(); std::printf("SDL %d.%d.%d driver=%s\n", SDL_VERSIONNUM_MAJOR(v), SDL_VERSIONNUM_MINOR(v), SDL_VERSIONNUM_MICRO(v), SDL_GetCurrentVideoDriver());
  SDL_Window* w = SDL_CreateWindow("xw", 320, 200, SDL_WINDOW_VULKAN); if (!w) { std::printf("window: %s\n", SDL_GetError()); return 2; }
  for (SDL_Event e; SDL_PollEvent(&e);) {} int a = 0, b = 0; SDL_GetWindowSize(w, &a, &b); std::printf("window %dx%d, callback fired %d times\n", a, b, events);
  int tv = 0, rc = 0; SDL_WaitThread(SDL_CreateThread(worker, "w", &tv), &rc); std::printf("SDL thread: tls=%d rc=%d\n", tv, rc);
  auto gipa = reinterpret_cast<PFN_vkGetInstanceProcAddr>(SDL_Vulkan_GetVkGetInstanceProcAddr()); if (!gipa) { std::printf("no vulkan: %s\n", SDL_GetError()); return 3; }
  Uint32 n = 0; char const* const* ext = SDL_Vulkan_GetInstanceExtensions(&n); VkApplicationInfo ai{VK_STRUCTURE_TYPE_APPLICATION_INFO}; ai.apiVersion = VK_API_VERSION_1_3;
  VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO}; ci.pApplicationInfo = &ai; ci.enabledExtensionCount = n; ci.ppEnabledExtensionNames = ext; VkInstance inst{};
  VkResult r = reinterpret_cast<PFN_vkCreateInstance>(gipa(nullptr, "vkCreateInstance"))(&ci, nullptr, &inst); std::printf("vkCreateInstance=%d with", r); for (Uint32 i = 0; i < n; ++i) std::printf(" %s", ext[i]); std::puts(""); if (r) return 4;
  VkSurfaceKHR s{}; bool ok = SDL_Vulkan_CreateSurface(w, inst, nullptr, &s); std::printf("surface=%d %s\n", ok, ok ? "" : SDL_GetError());
  auto en = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(gipa(inst, "vkEnumeratePhysicalDevices")); auto gp = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(gipa(inst, "vkGetPhysicalDeviceProperties")); uint32_t c = 0; en(inst, &c, nullptr); std::vector<VkPhysicalDevice> d(c); en(inst, &c, d.data());
  for (auto p : d) { VkPhysicalDeviceProperties q; gp(p, &q); std::printf("gpu: %s api %u.%u\n", q.deviceName, VK_API_VERSION_MAJOR(q.apiVersion), VK_API_VERSION_MINOR(q.apiVersion)); }
  SDL_Quit(); return ok && tv == 4 && rc == 9 ? 0 : 5;
}
