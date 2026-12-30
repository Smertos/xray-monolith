// The options menu of stock Anomaly 1.5.3 on R5. Its script asks the console for the
// value of each option that it shows, and stops when a command does not exist.
#include "pch_script.h"

#include "../xrEngine/XR_IOConsole.h"
#include "../xrEngine/xr_input.h"
#include "../xrEngine/xr_ioc_cmd.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <string_view>

void CCC_RegisterCommands();
void xrRender_initconsole();

namespace options_menu_tests
{
enum Kind
{
    Text,
    Switch,
    Number
};

// What ui_options.script contains: the command, how it reads the value, and the
// renderers that show the option. No renderer means all of them.
struct Option
{
    const char* command;
    Kind kind;
    const char* renderers;
};
constexpr Option Options[] = {
    {"renderer", Text, ""},
    {"vid_mode", Text, ""},
    {"rs_c_gamma", Number, "r1"},
    {"rs_c_contrast", Number, "r1"},
    {"rs_c_brightness", Number, "r1"},
    {"fov", Number, ""},
    {"hud_fov", Number, ""},
    {"ai_use_torch_dynamic_lights", Switch, ""},
    {"rs_v_sync", Switch, ""},
    {"r__framelimit", Number, ""},
    {"rs_vis_distance", Number, ""},
    {"r__optimize_static_geom", Number, ""},
    {"r__optimize_dynamic_geom", Number, ""},
    {"r__optimize_shadow_geom", Switch, ""},
    {"texture_lod", Number, ""},
    {"r__geometry_lod", Number, ""},
    {"r__tf_mipbias", Number, ""},
    {"r__tf_aniso", Text, ""},
    {"r__supersample", Number, "r1 r2a r2 r2.5"},
    {"r3_msaa", Text, "r3 r4"},
    {"r2_smaa", Text, "r2a r2 r2.5 r3 r4"},
    {"r1_detail_textures", Switch, "r1"},
    {"r2_detail_bump", Switch, "r2 r2.5 r3 r4"},
    {"r2_steep_parallax", Switch, "r2.5 r3 r4"},
    {"r4_enable_tessellation", Switch, "r4"},
    {"r__detail_density", Number, ""},
    {"r__detail_radius", Number, ""},
    {"r__detail_height", Number, ""},
    {"r__enable_grass_shadow", Switch, "r2 r2.5 r3 r4"},
    {"r2_slight_fade", Number, "r2a r2 r2.5 r3 r4"},
    {"r2_ls_squality", Number, "r2a r2 r2.5 r3 r4"},
    {"r__actor_shadow", Switch, "r2 r2.5 r3 r4"},
    {"r2_gloss_factor", Number, "r2a r2 r2.5 r3 r4"},
    {"r2_sun", Switch, "r2 r2.5 r3 r4"},
    {"r2_sun_quality", Text, "r2.5 r3 r4"},
    {"r2_sunshafts_mode", Text, "r2.5 r3 r4"},
    {"r2_sunshafts_quality", Text, "r2.5 r3 r4"},
    {"r2_sunshafts_value", Number, "r2.5 r3 r4"},
    {"r2_sunshafts_min", Number, "r2.5 r3 r4"},
    {"r2_ssao_mode", Text, "r2.5 r3 r4"},
    {"r2_ssao", Text, "r2.5 r3 r4"},
    {"r2_volumetric_lights", Switch, "r2.5 r3 r4"},
    {"r2_soft_water", Switch, "r2.5 r3 r4"},
    {"r2_soft_particles", Switch, "r2.5 r3 r4"},
    {"r2_dof_enable", Switch, "r2.5 r3 r4"},
    {"r2_mblur_enabled", Switch, "r2.5 r3 r4"},
    {"r2_mblur", Number, "r2.5 r3 r4"},
    {"r3_dynamic_wet_surfaces", Switch, "r3 r4"},
    {"r3_volumetric_smoke", Switch, "r3 r4"},
    {"hud_crosshair", Switch, ""},
    {"hud_crosshair_dist", Switch, ""},
    {"hud_draw", Switch, ""},
    {"hud_weapon", Switch, ""},
    {"g_use_tracers", Switch, ""},
    {"hud_info", Switch, ""},
    {"g_3d_pda", Switch, ""},
    {"g_ironsights_zoom_factor", Number, ""},
    {"head_bob_factor", Number, ""},
    {"snd_volume_eff", Number, ""},
    {"snd_volume_music", Number, ""},
    {"snd_device", Text, ""},
    {"snd_efx", Switch, ""},
    {"g_dynamic_music", Switch, ""},
    {"mouse_sens", Number, ""},
    {"mouse_sens_aim", Number, ""},
    {"mouse_invert", Switch, ""},
    {"g_crouch_toggle", Switch, ""},
    {"g_walk_toggle", Switch, ""},
    {"g_sprint_toggle", Switch, ""},
    {"g_lookout_toggle", Switch, ""},
    {"wpn_aim_toggle", Switch, ""},
    {"g_multi_item_pickup", Switch, ""},
    {"g_simple_pda", Switch, ""},
    {"discord_status", Switch, ""},
    {"g_important_save", Switch, ""}};

void require(bool condition, const std::string& message)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s\n", message.c_str());
    std::fflush(stderr);
    std::_Exit(EXIT_FAILURE);
}

// R4 has these commands and R5 does not, so R5 hides their options. Remove a
// command from here when R5 gets it: the option then appears.
const std::set<std::string_view> Missing = {"r3_msaa",
    "r4_enable_tessellation", "r2_ssao_mode", "r2_ssao", "r2_volumetric_lights",
    "r2_mblur_enabled", "r2_mblur", "r3_volumetric_smoke"};

// The parts of the game's scripts that the menu needs.
constexpr char Engine[] = R"lua(
renderer = ...
-- A file becomes a table that sees the other tables, and loads when it is used.
setmetatable(_G, {__index = function(_, name)
	if not name:find("^options_") and not name:find("^ui_options_") then return end
	local script = setmetatable({}, {__index = function(_, key) return _G[key] end})
	script.this = script
	-- The dialogs of the pages stay closed here.
	script.class = function(dialog) script[dialog] = {} return function() end end
	rawset(_G, name, script)
	setfenv(assert(loadfile(scripts .. "/" .. name .. ".script")), script)()
	return script
end})
function get_console()
	return {
		get_string = function(_, name) return console_string(name) end,
		get_token_list = function() return {} end,
		get_variable_bounds = function() return {} end
	}
end
function get_console_cmd(_, name)
	return name == "renderer" and "renderer_" .. renderer or console_string(name)
end
level = {present = function() return false end}
ui_options = setmetatable({}, {__index = _G})
setfenv(1, ui_options)
function for_renderer(...)
	for _, name in ipairs({...}) do
		if name == get_console_cmd(0, "renderer") then return true end
	end
	return false
end
function init_opt_base()
	local rows = {}
	for i, option in ipairs(stock_options) do
		rows[i] = {id = option.cmd, type = "check", cmd = option.cmd}
		if option.renderers[1] then
			rows[i].precondition = {for_renderer, unpack(option.renderers)}
		end
	end
	rows[#rows + 1] = {id = "line", type = "line"}
	options = {{id = "video", gr = {{id = "basic", gr = {}}, {id = "advanced", gr = rows}}}}
end
function get_opt_table() end
-- The option with this command, on any page.
function find(group, command)
	for _, option in ipairs(group) do
		local found = option.gr and find(option.gr, command) or option.cmd == command and option
		if found then return found end
	end
end
local function shown(option)
	local condition = option.precondition
	return not condition or condition[1](unpack(condition, 2))
end
function visible(command)
	for _, option in ipairs(options[1].gr[2].gr) do
		if option.cmd == command then return shown(option) end
	end
end
-- All pages, also those of this project: does each option that they show have a value?
function read_all(group)
	local count = 0
	for _, option in ipairs(group) do
		if option.gr then
			count = count + read_all(option.gr)
		elseif option.cmd and shown(option) then
			count = count + 1
			local value = get_console_cmd(0, option.cmd)
			assert(value, option.cmd .. " has no value")
			assert(option.val ~= 2 or tonumber(value), option.cmd .. " is not a number")
		end
	end
	return count
end
-- The names of all pages, and of those that show nothing that a player can change.
function pages(group, path)
	local all, empty = "", ""
	for _, page in ipairs(group) do
		if page.gr and page.gr[1] and page.gr[1].gr then
			local inner, inner_empty = pages(page.gr, path .. page.id .. "/")
			all, empty = all .. inner, empty .. inner_empty
		elseif page.gr then
			-- The basic page of stock_options is only a stub.
			local name, works = " " .. path .. page.id, not page.gr[1]
			for _, option in ipairs(page.gr) do
				works = works or (option.cmd or option.functor or option.functor_ui) and shown(option)
			end
			all = all .. name
			empty = empty .. (works and "" or name)
		end
	end
	return all .. " ", empty
end
)lua";

// What get_console():get_string() returns to scripts: nil without such a command.
int console_string(lua_State* L)
{
    IConsole_Command* const command = Console->GetCommand(luaL_checkstring(L, 1));
    if (!command)
        lua_pushnil(L);
    else if (smart_cast<CCC_Token*>(command))
        lua_pushstring(L, "a choice"); // Some lists exist only in a running game.
    else
        lua_pushstring(L, Console->GetString(command->Name()));
    return 1;
}

void check(lua_State* L, int error)
{
    require(error == 0, error ? lua_tostring(L, -1) : "");
}

lua_State* open_menu(const char* renderer)
{
    lua_State* const L = luaL_newstate();
    luaL_openlibs(L);
    lua_register(L, "console_string", console_string);
    lua_newtable(L);
    int row = 0;
    for (const Option& option : Options)
    {
        lua_newtable(L);
        lua_pushstring(L, option.command);
        lua_setfield(L, -2, "cmd");
        lua_newtable(L);
        std::string_view names = option.renderers;
        for (int index = 1; !names.empty(); ++index)
        {
            const std::string_view name = names.substr(0, names.find(' '));
            lua_pushstring(L, ("renderer_" + std::string(name)).c_str());
            lua_rawseti(L, -2, index);
            names.remove_prefix(std::min(name.size() + 1, names.size()));
        }
        lua_setfield(L, -2, "renderers");
        lua_rawseti(L, -2, ++row);
    }
    lua_setglobal(L, "stock_options");
    lua_pushstring(L, XRAY_TEST_SCRIPTS);
    lua_setglobal(L, "scripts");
    check(L, luaL_loadstring(L, Engine));
    lua_pushstring(L, renderer);
    check(L, lua_pcall(L, 1, 0, 0));
    check(L, luaL_dostring(L, "ui_options_modded_exes.on_xml_read()"));
    return L;
}

bool shows(lua_State* L, const char* command)
{
    lua_getglobal(L, "ui_options");
    lua_getfield(L, -1, "visible");
    lua_pushstring(L, command);
    check(L, lua_pcall(L, 1, 1, 0));
    const bool result = lua_toboolean(L, -1) != 0;
    lua_pop(L, 2);
    return result;
}

// All pages of the menu, and the empty ones.
std::pair<std::string, std::string> pages(lua_State* L)
{
    check(L, luaL_dostring(L, "return ui_options.pages(ui_options.options, '')"));
    const std::pair<std::string, std::string> result = {lua_tostring(L, -2), lua_tostring(L, -1)};
    lua_pop(L, 2);
    return result;
}

bool lists(std::string_view renderers, std::string_view renderer)
{
    return renderers.empty() || (" " + std::string(renderers) + " ").find(
        " " + std::string(renderer) + " ") != std::string::npos;
}
} // namespace options_menu_tests

int OptionsMenuTests(int, char**)
{
    using namespace options_menu_tests;
    // The console needs the input, and that needs a window.
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    Core._initialize("options_menu", nullptr, FALSE);
    Device.Initialize();
    pInput = xr_new<CInput>();
    // The console reads one value of system.ltx.
    char config[] = "[sound]\nocclusion_scale = 1\n";
    IReader config_reader(config, sizeof(config) - 1);
    pSettings = xr_new<CInifile>(&config_reader);
    Console = xr_new<CConsole>();
    Console->Initialize();
    xrRender_initconsole();
    CCC_RegisterCommands();

    lua_State* const r5 = open_menu("r5");
    lua_State* const r4 = open_menu("r4");
    for (const Option& option : Options)
    {
        const std::string name = option.command;
        IConsole_Command* const command = Console->GetCommand(option.command);
        require(shows(r4, option.command) == lists(option.renderers, "r4"),
            "the menu of R4 changed: " + name);
        const bool wanted = lists(option.renderers, "r4");
        require(!wanted || (command == nullptr) == Missing.contains(option.command), name +
            (command ? " exists now: remove it from Missing" : " is not registered"));
        require(shows(r5, option.command) == (wanted && command != nullptr),
            "R5 must show an option of R4 if and only if its command exists: " + name);
        if (!shows(r5, option.command))
            continue;
        if (option.kind == Number)
        {
            char* end = nullptr;
            const std::string value = Console->GetString(option.command);
            std::strtod(value.c_str(), &end);
            require(end != value.c_str() && *end == '\0', name + " is not a number: " + value);
        }
        if (option.kind == Switch)
        {
            require(smart_cast<CCC_Mask*>(command) || smart_cast<CCC_Integer*>(command),
                name + " cannot be switched on and off");
        }
    }
    // R5 has no HDR.
    constexpr std::string_view Hdr = " modded_exes/visual/hdr10 ";
    const std::string r4_pages = pages(r4).first;
    const auto [r5_pages, empty_pages] = pages(r5);
    require(r4_pages.find(Hdr) != std::string::npos, "R4 lost a page:" + r4_pages);
    require(r5_pages.find(Hdr) == std::string::npos, "R5 shows a page without commands");
    require(empty_pages.empty(), "R5 shows empty pages:" + empty_pages);
    require(std::ranges::count(r4_pages, '/') - std::ranges::count(r5_pages, '/') == 2,
        "R5 lost more pages than one:" + r5_pages);
    check(r5, luaL_dostring(r5, "return ui_options.read_all(ui_options.options)"));

    // Two options that only R5 has. The list offers all values of the command, each with a
    // text, and the default draws every shadow in every frame. The normal scene has the
    // resolution of the screen.
    check(r5, luaL_dostring(r5, R"lua(
        local option = ui_options.find(ui_options.options, "r5_swaying_lamp_shadows")
        assert(option and option.type == "list", "no option for the shadows of swaying trees")
        local values, names = "", ""
        for _, entry in ipairs(option.content[1]()) do
            values, names = values .. entry[1], names .. " ui_mm_lst_" .. entry[2]
        end
        assert(values == "012", "wrong values: " .. values)
        assert(option.def == "0" and option.curr[1]() == option.def, "wrong default")
        local scale = ui_options.find(ui_options.options, "r5_render_scale")
        assert(scale and scale.type == "track", "no option for the resolution of the scene")
        assert(scale.def == 100 and tonumber(get_console_cmd(0, scale.cmd)) == scale.def,
            "wrong default of the resolution")
        return names .. " ui_mm_modded_exes_optimizations_r5_swaying_lamp_shadows" ..
            " ui_mm_modded_exes_optimizations_r5_swaying_lamp_shadows_desc" ..
            " ui_mm_modded_exes_optimizations_r5_render_scale" ..
            " ui_mm_modded_exes_optimizations_r5_render_scale_desc "
    )lua"));
    std::string_view names = lua_tostring(r5, -1);
    for (const char* language : {"eng", "rus"})
    {
        std::ifstream file(std::string(XRAY_TEST_SCRIPTS) + "/../configs/text/" + language +
            "/ui_mm_modded_exes.xml", std::ios::binary);
        const std::string texts{std::istreambuf_iterator<char>(file), {}};
        for (std::size_t start = 1; start < names.size(); start = names.find(' ', start) + 1)
        {
            const std::string name(names.substr(start, names.find(' ', start) - start));
            require(texts.find("\"" + name + "\"") != std::string::npos,
                std::string(language) + " has no text " + name);
        }
    }
    lua_pop(r5, 1);
    // user.ltx keeps the choice: the engine executes the saved line at the next start.
    IConsole_Command* const swaying = Console->GetCommand("r5_swaying_lamp_shadows");
    swaying->Execute("2");
    CMemoryWriter user_ltx;
    swaying->Save(&user_ltx);
    std::string line(reinterpret_cast<const char*>(user_ltx.pointer()), user_ltx.size());
    line.erase(line.find_first_of("\r\n"));
    swaying->Execute("0");
    Console->Execute(line.c_str());
    require(std::string_view(Console->GetString("r5_swaying_lamp_shadows")) == "2", "not saved: " + line);

    // near < focus < far, for r2_dof and for its parts.
    const auto distances = [](const char* name, const char* value) {
        Console->GetCommand(name)->Execute(value);
        const Fvector& all = *Console->GetFVectorPtr("r2_dof");
        return std::array<float, 3>{all.x, all.y, all.z};
    };
    using Distances = std::array<float, 3>;
    require(!Console->GetBool("r2_dof_enable"), "depth of field is off in stock Anomaly");
    require(distances("r2_dof", "-1,0,800") == Distances{-1, 0, 800} &&
            distances("r2_dof_far", "500") == Distances{-1, 0, 500} &&
            distances("r2_dof_focus", "2") == Distances{-1, 2, 500} &&
            distances("r2_dof_near", "3") == Distances{-1, 2, 500} &&
            distances("r2_dof", "5,4,3") == Distances{-1, 2, 500},
        "wrong distances of the depth of field");
    std::printf("options menu: R5 shows %d options\n", static_cast<int>(lua_tointeger(r5, -1)));
    std::fflush(stdout);
    // Without a level, the engine cannot shut down in order.
    std::_Exit(EXIT_SUCCESS);
}
