// The name, faction and portrait of the partner in the trade window of stock Anomaly
// 1.5.3, with the fix in aaaa_script_fixes_mp.script.
#include "pch_script.h"

#include <cstdio>
#include <cstdlib>

namespace
{
constexpr char Test[] = R"lua(
local script = ...
-- Stands for everything of the game that this test does not need.
local anything = {}
setmetatable(anything, {__index = function() return anything end, __call = function() return anything end})

local function object(class, name, section)
	return {class = class, name = function() return name end, section = function() return section end}
end
local sidorovich = object("trader", "esc_m_trader", "m_trader")
local forester = object("trader", "red_forester", "m_lesnik")
local stalker = object("stalker", "sim_default_stalker_1", "stalker") -- Alive or a body.
local monster = object("monster", "dog", "dog_weak")
local stash = object("box", "stash", "inventory_box")

-- What decides about these three elements in ui_inventory.script, in its order.
local function new_window()
	local window = {}
	function window:IsInvOwner(npc)
		return npc.class == "stalker" or self.npc_is_not_npc
	end
	function window:Reset(obj)
		local to_show = obj and self:IsInvOwner(obj)
		self.npc_is_not_npc = obj and (obj:name() == "esc_m_trader" or obj:section() == "m_lesnik")
		self.npc_name:Show(to_show)
		self.npc_community:Show(to_show)
		self.npc_icon:Show(to_show)
	end
	for _, name in ipairs({"npc_name", "npc_community", "npc_icon"}) do
		window[name] = {Show = function(element, on) element.shown = on and true or false end}
	end
	return window
end

local function fix(window)
	local env = setmetatable({ui_inventory = {UIInventory = window}}, {__index = function(_, name)
		if name == "GAME_VERSION" then return nil end
		return rawget(_G, name) or anything
	end})
	setfenv(assert(loadfile(script)), env)()
	return window
end

-- Opens the windows one after another and tells for each whether the header is there.
local function headers(window, objects)
	local result = ""
	for index = 1, #objects do
		window:Reset(objects[index] or nil)
		local shown = window.npc_name.shown
		assert(window.npc_community.shown == shown and window.npc_icon.shown == shown, "half a header")
		result = result .. (shown and "+" or "-")
	end
	return result
end
local own_inventory = false
local order = {sidorovich, sidorovich, own_inventory, sidorovich, stash, forester, stalker,
	sidorovich, monster, sidorovich, own_inventory, stalker, stash}
local stock, fixed = headers(new_window(), order), headers(fix(new_window()), order)
assert(stock == "-+--+-+-+--+-", "the test does not show the fault of the stock script: " .. stock)
assert(fixed == "++-+-+++-+-+-", "a header is wrong: " .. fixed)

-- Another mod can have a window without these parts.
local other = {Reset = function(self) self.done = true end}
fix(other):Reset(sidorovich)
assert(other.done, "the window of another mod was not opened")
other = {Reset = other.Reset, IsInvOwner = function() return true end}
fix(other):Reset(sidorovich)
)lua";
} // namespace

int TradeWindowTests(int, char**)
{
    lua_State* const L = luaL_newstate();
    luaL_openlibs(L);
    int error = luaL_loadstring(L, Test);
    if (error == 0)
    {
        lua_pushstring(L, XRAY_TEST_SCRIPTS "/aaaa_script_fixes_mp.script");
        error = lua_pcall(L, 1, 0, 0);
    }
    if (error != 0)
        std::fprintf(stderr, "FAIL: %s\n", lua_tostring(L, -1));
    lua_close(L);
    return error == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
