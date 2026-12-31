// Checks the colors of text and pictures, and captures frames as in the game: through the key and the console command, with the
// Begin() and End() of the engine around each frame, in a real window. Needs a Vulkan
// driver, and exits with 77 (skipped) without one.
#include "StdAfx.h"

#include "../r5_level_loading/R5TestGame.h"
#include "Platform/SdlPlatformRuntime.h"
#include "../../src/xrImageCodec/ImageCodec.h"
#include "R5RenderDeviceRender.h"
#include "XR_IOConsole.h"
#include "xr_input.h"
#include "ui/UIEditKeyBind.h"
#include "xr_level_controller.h"

#include <SDL3/SDL_hints.h>
#include <volk.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <set>
#include <string_view>
#include <thread>
#include <utility>

extern u32 g_screenmode;
void execUserScript();
void ExitToDesktop();

namespace r5_capture_loop_tests
{
using namespace r5_test_game;
using namespace std::chrono_literals;

std::vector<std::string> log_lines;

void on_log(LPCSTR line)
{
    if (line)
        log_lines.push_back(line);
}

void require(bool condition, const std::string& message)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s\n", message.c_str());
    for (std::size_t index = log_lines.size() - std::min<std::size_t>(log_lines.size(), 15);
         index != log_lines.size(); ++index)
        std::fprintf(stderr, "    %s\n", log_lines[index].c_str());
    std::fflush(stderr);
    std::_Exit(EXIT_FAILURE);
}

bool has_vulkan_device()
{
    const VkInstanceCreateInfo info = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    VkInstance instance = VK_NULL_HANDLE;
    if (volkInitialize() != VK_SUCCESS || vkCreateInstance(&info, nullptr, &instance) != VK_SUCCESS)
        return false;
    volkLoadInstance(instance);
    u32 count = 0;
    const VkResult result = vkEnumeratePhysicalDevices(instance, &count, nullptr);
    vkDestroyInstance(instance, nullptr);
    return result == VK_SUCCESS && count != 0;
}

std::string read_file(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    require(file.good(), path.string() + " was not written");
    return {std::istreambuf_iterator<char>(file), {}};
}

std::set<std::filesystem::path> captures(const std::filesystem::path& game = ".")
{
    std::set<std::filesystem::path> folders;
    std::error_code none;
    for (const auto& entry : std::filesystem::directory_iterator(game / "appdata/captures", none))
        folders.insert(entry.path());
    return folders;
}

void require_complete(const std::filesystem::path& folder, const std::string& name)
{
    const std::string picture = read_file(folder / "final.png");
    require(picture.starts_with("\x89PNG") && picture.contains("IEND"), name + ": the picture is damaged");
    const std::string json = read_file(folder / "capture.json");
    require(json.starts_with("{\n") && json.ends_with("\n}\n") && json.contains("\"file\": \"final.png\""),
        name + ": capture.json is not complete");
    require(!read_file(folder / "log.txt").empty(), name + ": the log is empty");
}

bool has_pass_times(const std::filesystem::path& folder)
{
    const std::string json = read_file(folder / "capture.json");
    const std::string key = "\"gpu_ms\": ";
    const std::size_t nodes = json.find("\"graph_nodes\": [");
    const std::size_t time = json.find(key, nodes);
    return nodes != std::string::npos && time != std::string::npos &&
        std::isdigit(static_cast<unsigned char>(json[time + key.size()]));
}

// The test's game draws every glyph as a white box.
void start_game(const std::string& folder)
{
    std::filesystem::remove_all(folder);
    save_basic_game(folder + "/",
        "[sound]\nocclusion_scale = 1\n"
        "[evaluation]\nline1 = 1\nline2 = 2\nline3 = 3\n"
        "[stat_font]\nshader = hud\\font\ntexture = test_font\n");
    const std::string data = folder + "/gamedata/";
    save(data + "configs/default_controls.ltx", std::string("bind quick_save kF5\n"));
    save(data + "shaders/r3/stub_notransform_t.vs",
        "struct Output { float4 position : SV_Position; float4 color : COLOR0; };\n"
        "Output main(float4 P : POSITIONT, float2 T : TEXCOORD0, float4 C : COLOR)\n"
        "{\n"
        "    Output result;\n"
        "    result.position = float4((P.x + 0.5) / 160.0 - 1.0, 1.0 - (P.y + 0.5) / 100.0, 0.0, 1.0);\n"
        // As the shader of the game.
        "    result.color = C.bgra;\n"
        "    return result;\n"
        "}\n");
    save(data + "shaders/r3/stub_default.ps",
        "float4 main(float4 P : SV_Position, float4 C : COLOR0) : SV_Target { return C; }\n");
    std::filesystem::current_path(folder);

    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    Core._initialize("r5_capture_loop", on_log, TRUE, "fsgame.ltx");
    string_path settings;
    FS.update_path(settings, "$game_config$", "system.ltx");
    pSettings = xr_new<CInifile>(settings, TRUE);
    Device.Initialize();
    pInput = xr_new<CInput>();
    Console = xr_new<CConsole>();
    Console->Initialize();
    xr_strcpy(Console->ConfigFile, "user.ltx");
    // The game does this when its library is initialized.
    CCC_RegisterInput();
    Engine.External.CreateRendererList();
    Console->Execute("renderer renderer_r5");
    execUserScript();
    g_screenmode = 0;
    Device.ConnectToRender();
    Device.Create();
    Device.b_is_Active = TRUE;
}

void set_window_size(const char* size)
{
    Console->Execute((std::string("vid_mode ") + size).c_str());
    // As with -skip_precache_frames: the end of these frames needs the sound.
    Device.dwPrecacheFrame = 0;
}

bool frame()
{
    if (!Device.Begin())
        return false;
    Device.End();
    return true;
}

// Runs frames until the last capture reports its end.
std::filesystem::path finish_capture(const std::set<std::filesystem::path>& before, const std::string& name)
{
    const std::size_t lines = log_lines.size();
    const auto start = std::chrono::steady_clock::now();
    const auto written = [&] {
        return std::any_of(log_lines.begin() + static_cast<std::ptrdiff_t>(lines), log_lines.end(),
            [](const std::string& line) { return line.starts_with("* R5 capture: wrote"); });
    };
    while (!written())
    {
        require(std::chrono::steady_clock::now() - start < 30s, name + ": the capture does not end");
        frame();
    }
    std::vector<std::filesystem::path> fresh;
    std::ranges::set_difference(captures(), before, std::back_inserter(fresh));
    require(fresh.size() == 1, name + ": expected one new folder, got " + std::to_string(fresh.size()));
    require_complete(fresh.front(), name);
    // The next folder needs another name.
    std::this_thread::sleep_for(1100ms);
    return fresh.front();
}

std::string screenshot(const std::string& name)
{
    require(static_cast<R5RenderDeviceRender*>(Device.m_pRender)->queue_screenshot(name.c_str()),
        "the screenshot was refused");
    require(frame(), "the frame of the screenshot was not drawn");
    return read_file("appdata/screenshots/" + name);
}

struct SurfaceFault
{
    static inline int lost = 0;
    static inline PFN_vkAcquireNextImageKHR acquire = nullptr;
    static VKAPI_ATTR VkResult VKAPI_CALL get_image(VkDevice device, VkSwapchainKHR chain,
        std::uint64_t timeout, VkSemaphore semaphore, VkFence fence, std::uint32_t* index)
    {
        if (lost == 0)
            return acquire(device, chain, timeout, semaphore, fence, index);
        --lost;
        return VK_ERROR_SURFACE_LOST_KHR;
    }
};

// Through the renderers for text and pictures, whose textures are white here.
void text_and_pictures_have_the_color_of_the_game()
{
    constexpr u32 width = 320, height = 200;
    constexpr Irect picture_area = {20, 30, 90, 110}, text_area = {160, 40, 220, 90};
    constexpr std::array<u8, 3> background = {10, 60, 110}, picture_color = {238, 155, 23},
        text_color = {255, 220, 120};
    const auto packed = [](const std::array<u8, 3>& color) {
        return color_rgba(color[0], color[1], color[2], 255);
    };
    FactoryPtr<IUIShader> picture;
    // The console has loaded this texture. A new one would be invisible at first.
    picture->create("hud\\default", "test_font_en");
    CGameFont font("hud\\font", "test_font");
    font.SetHeight(100.f);
    UIRender->CreateUIGeom();
    const auto draw_picture = [&](const Irect& area, const std::array<u8, 3>& color) {
        UIRender->SetShader(*picture);
        UIRender->StartPrimitive(6, IUIRender::ptTriList, IUIRender::pttTL);
        for (const int corner : {0, 1, 2, 2, 1, 3})
        {
            UIRender->PushPoint((corner % 2 ? area.x2 : area.x1) - .5f,
                (corner / 2 ? area.y2 : area.y1) - .5f, 0.f, packed(color), .5f, .5f);
        }
        UIRender->FlushPrimitive();
    };
    const auto draw_text = [&](Irect area, const std::array<u8, 3>& color) {
        // The glyphs are white boxes without gaps, so the text fills the area.
        UIRender->SetScissor(&area);
        font.SetColor(packed(color));
        font.OutSet(100.f, 20.f);
        font.OutNext("%s", std::string(80, 'x').c_str());
        font.OnRender();
        UIRender->SetScissor(nullptr);
    };

    const std::size_t lines = log_lines.size();
    require(static_cast<R5RenderDeviceRender*>(Device.m_pRender)->queue_screenshot("colors.png"),
        "the screenshot was refused");
    require(Device.Begin(), "the frame with colors did not begin");
    draw_picture({0, 0, width, height}, background);
    draw_picture(picture_area, picture_color);
    draw_text(text_area, text_color);
    // Nothing is visible of these, as of a bar that is almost empty.
    Irect empty = {250, 40, 250, 90};
    UIRender->SetScissor(&empty);
    draw_picture({240, 40, 260, 90}, picture_color);
    draw_text(empty, text_color);
    Device.End();
    require(std::none_of(log_lines.begin() + static_cast<std::ptrdiff_t>(lines), log_lines.end(),
                [](const std::string& line) { return line.contains("rejected"); }),
        "a draw was rejected");

    const auto expected = [&](bool swapped) {
        std::vector<u8> pixels;
        for (int y = 0; y != int{height}; ++y)
        {
            for (int x = 0; x != int{width}; ++x)
            {
                const auto inside = [&](const Irect& area) {
                    return x >= area.x1 && x < area.x2 && y >= area.y1 && y < area.y2;
                };
                const std::array<u8, 3>& color = inside(picture_area) ? picture_color :
                    inside(text_area) ? text_color : background;
                pixels.insert(pixels.end(),
                    {color[swapped ? 2 : 0], color[1], color[swapped ? 0 : 2], 255});
            }
        }
        const auto encoded = xray::image::EncodeImage({pixels.data(), pixels.size(), width, height,
            width * 4, xray::image::PixelFormat::R8G8B8A8_UNorm}, xray::image::ImageFormat::Png);
        return std::string(encoded.bytes.begin(), encoded.bytes.end());
    };
    const std::string shown = read_file("appdata/screenshots/colors.png");
    require(shown != expected(true), "red and blue are swapped");
    require(shown == expected(false), "text or pictures have a wrong color or place, see colors.png");
}

void the_key_and_the_command_write_a_folder_and_a_message()
{
    require(bindConsoleCmds.is_binded(DIK_F10), "F10 is not bound");
    for (int count = 0; count != 3; ++count)
        require(frame(), "a frame was not drawn");
    const std::string empty = screenshot("empty.png");
    require(screenshot("empty_too.png") == empty, "two equal frames give different pictures");

    auto before = captures();
    require(bindConsoleCmds.execute_capture(DIK_F10), "F10 does not start a capture");
    require(!bindConsoleCmds.execute_capture(DIK_F5), "another key starts a capture");
    const std::filesystem::path first = finish_capture(before, "F10");
    require(read_file(first / "final.png") != screenshot("message.png") && screenshot("message_too.png") != empty,
        "no message is on the screen");

    require(has_pass_times(first), "the capture does not measure the passes");

    // The message of the first capture is still there, but must not be in the picture.
    before = captures();
    Console->Execute("r5_capture");
    const std::filesystem::path second = finish_capture(before, "r5_capture");
    require(read_file(second / "final.png") == read_file(first / "final.png"),
        "the message is in the captured picture");
}

// The settings of the game have such a control for each action.
void assigning_the_key_does_not_capture()
{
    {
        CUIEditKeyBind key(true);
        key.SetEditMode(true);
        require(!bindConsoleCmds.execute_capture(DIK_F10), "assigning F10 starts a capture");
        key.SetEditMode(false);
        const auto before = captures();
        require(bindConsoleCmds.execute_capture(DIK_F10), "F10 is dead after a key was assigned");
        finish_capture(before, "after assigning a key");
        key.SetEditMode(true);
    }
    const auto before = captures();
    require(bindConsoleCmds.execute_capture(DIK_F10), "F10 is dead after the settings closed");
    finish_capture(before, "after the settings closed");
}

void a_new_window_size_keeps_the_capture()
{
    const auto before = captures();
    require(bindConsoleCmds.execute_capture(DIK_F10), "F10 does not start a capture");
    set_window_size("400x300");
    const std::filesystem::path folder = finish_capture(before, "resize");
    require(Device.dwWidth == 400 && read_file(folder / "capture.json").contains("\"width\": 400,"),
        "the capture has the old size");
}

void a_lost_surface_keeps_the_capture()
{
    SurfaceFault::acquire = std::exchange(vkAcquireNextImageKHR, SurfaceFault::get_image);
    const auto before = captures();
    require(bindConsoleCmds.execute_capture(DIK_F10), "F10 does not start a capture");
    SurfaceFault::lost = 1;
    finish_capture(before, "lost surface");
    require(SurfaceFault::lost == 0, "the surface was not lost");
}

// No frame comes, as in a hidden window. The main loop still asks for the input.
void a_hidden_window_keeps_the_capture()
{
    const auto before = captures();
    Console->Execute("r5_capture");
    require(frame(), "the captured frame was not drawn");
    Device.m_pRender->WaitBeforeInput();
    Device.m_pRender->WaitBeforeInput();
    const auto start = std::chrono::steady_clock::now();
    const auto json = [&] {
        for (const std::filesystem::path& folder : captures())
        {
            // The folder comes first.
            if (!before.contains(folder) && std::filesystem::exists(folder / "capture.json"))
                return read_file(folder / "capture.json");
        }
        return std::string();
    };
    while (!json().ends_with("\n}\n"))
    {
        require(std::chrono::steady_clock::now() - start < 30s, "a capture waits for a hidden window");
        std::this_thread::sleep_for(10ms);
    }
    finish_capture(before, "hidden window");
}

// The normal end of the game waits as well.
void destruction_waits_for_the_files()
{
    // Large, so that writing takes longer than the destruction.
    set_window_size("1024x768");
    require(frame(), "a frame was not drawn");
    const auto before = captures();
    Console->Execute("r5_capture");
    require(frame(), "the captured frame was not drawn");
    Device.m_pRender->OnDeviceDestroy(FALSE);
    std::vector<std::filesystem::path> fresh;
    std::ranges::set_difference(captures(), before, std::back_inserter(fresh));
    require(fresh.size() == 1, "the capture was lost");
    require_complete(fresh.front(), "destruction");
}
} // namespace r5_capture_loop_tests

int R5CaptureLoopTests(int argument_count, char** arguments)
{
    using namespace r5_capture_loop_tests;

    if (argument_count == 2 && std::string_view(arguments[1]) == "quit")
    {
        // Fills the display, so that writing takes much longer than one frame.
        start_game("r5_capture_loop_quit");
        require(frame(), "a frame was not drawn");
        Console->Execute("r5_capture");
        require(frame(), "the captured frame was not drawn");
        ExitToDesktop();
    }
    if (argument_count == 2 && std::string_view(arguments[1]) == "quit_without_a_frame")
    {
        start_game("r5_capture_loop_no_frame");
        require(frame(), "a frame was not drawn");
        Console->Execute("r5_capture");
        ExitToDesktop();
    }
    if (!has_vulkan_device())
    {
        std::puts("r5 capture loop: skipped, no Vulkan device");
        return 77;
    }
    const std::filesystem::path program = std::filesystem::read_symlink("/proc/self/exe");
    // The file still waits for the times of the passes here, and is written without them.
    require(std::system(("'" + program.string() + "' R5CaptureLoopTests quit").c_str()) == 0,
        "the program did not quit normally while it wrote a capture");
    const auto written = captures("r5_capture_loop_quit");
    require(written.size() == 1, "quitting lost the capture");
    require_complete(*written.begin(), "quit");
    // Then there is no picture, so nothing may be left of the capture.
    require(std::system(("'" + program.string() + "' R5CaptureLoopTests quit_without_a_frame").c_str()) == 0,
        "the program did not quit normally before the captured frame");
    require(captures("r5_capture_loop_no_frame").empty(), "a capture without a picture left a folder");

    start_game("r5_capture_loop");
    // The shaders of this test expect it.
    set_window_size("320x200");
    require(frame() && Device.dwWidth == 320 && Device.dwHeight == 200, "the window has another size");
    text_and_pictures_have_the_color_of_the_game();
    the_key_and_the_command_write_a_folder_and_a_message();
    assigning_the_key_does_not_capture();
    a_new_window_size_keeps_the_capture();
    a_lost_surface_keeps_the_capture();
    a_hidden_window_keeps_the_capture();
    destruction_waits_for_the_files();
    std::puts("r5 capture loop: ok");
    std::fflush(stdout);
    // The engine globals are not made to be destroyed without a full shutdown.
    std::_Exit(EXIT_SUCCESS);
}
