// A stalker keeps pointers to the items and enemies that it has chosen, until its
// next update. The actions that a script gives it keep their targets. The game
// destroys such an object in between, for example when a script removes a weapon.
// Best run with AddressSanitizer.
#include "pch_script.h"

#include "Inventory.h"
#include "Level.h"
#include "WeaponAmmo.h"
#include "script_binder_object.h"
#include "R5RenderDeviceRender.h"
#include "R5RenderInterface.h"
#include "ai/monsters/flesh/flesh.h"
#include "ai/stalker/ai_stalker.h"
#include "ai_space.h"
#include "character_community.h"
#include "character_rank.h"
#include "character_reputation.h"
#include "client_spawn_manager.h"
#include "enemy_manager.h"
#include "inventory_item_object.h"
#include "memory_manager.h"
#include "object_handler_planner.h"
#include "script_engine.h"
#include "script_entity_action.h"
#include "script_game_object.h"
#include "Platform/SdlPlatformRuntime.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

extern void setup_luabind_allocator();

namespace stalker_item_tests
{
namespace fs = std::filesystem;

template <auto Member>
struct RevealScripts
{
    friend void set_script_engine(CAI_Space& space, CScriptEngine* engine) { space.*Member = engine; }
};
void set_script_engine(CAI_Space& space, CScriptEngine* engine);
template struct RevealScripts<&CAI_Space::m_script_engine>;

template <auto Member>
struct RevealSpawns
{
    friend void set_spawn_manager(CLevel& level, CClientSpawnManager* manager) { level.*Member = manager; }
};
void set_spawn_manager(CLevel& level, CClientSpawnManager* manager);
template struct RevealSpawns<&CLevel::m_client_spawn_manager>;

template <auto Member>
struct RevealIgnored
{
    friend CObject* ignored_by_throw(const CAI_Stalker& stalker) { return stalker.*Member; }
};
CObject* ignored_by_throw(const CAI_Stalker& stalker);
template struct RevealIgnored<&CAI_Stalker::m_throw_ignore_object>;

template <auto Spawned, auto LuaObject>
struct RevealSpawned
{
    friend void set_spawned(CGameObject& object, bool spawned)
    {
        object.*Spawned = spawned;
        if (!spawned)
            xr_delete(object.*LuaObject);
    }
};
void set_spawned(CGameObject& object, bool spawned);
template struct RevealSpawned<&CGameObject::m_spawned, &CGameObject::m_lua_game_object>;

template <auto Parent>
struct RevealBag
{
    friend void set_parent(CObject& object, CObject* parent) { object.*Parent = parent; }
};
void set_parent(CObject& object, CObject* parent);
template struct RevealBag<&CObject::Parent>;

void require(bool condition, const char* message)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::fflush(stderr);
    std::_Exit(EXIT_FAILURE);
}

template <typename T>
T& zeroed()
{
    return *static_cast<T*>(std::memset(xr_malloc(sizeof(T)), 0, sizeof(T)));
}

template <typename T>
T* create()
{
    T* object = xr_new<T>();
    object->_construct();
    set_spawned(*object, true);
    return object;
}

// As CObjectList::Update() destroys an object
template <typename T>
void destroy(CEntityAlive& observer, T*& object)
{
    // An observer without health skips the links of its squad, which needs a level.
    observer.SetfHealth(0.f);
    observer.net_Relcase(object);
    observer.SetfHealth(1.f);
    set_spawned(*object, false);
    xr_delete(object);
}

lua_State* lua() { return ai().script_engine().lua(); }

// The next answer of _g.update_best_weapon()
void script_chooses(CInventoryItemObject* item)
{
    ::luabind::get_globals(lua())["chosen"] = item->lua_game_object();
}

bool script_got_a_weapon()
{
    lua_getglobal(lua(), "had_weapon");
    const bool result = lua_toboolean(lua(), -1) != 0;
    lua_pop(lua(), 1);
    return result;
}

void a_destroyed_best_weapon_is_forgotten(CAI_Stalker& stalker)
{
    CInventoryItemObject* first = create<CInventoryItemObject>();
    CInventoryItemObject* second = create<CInventoryItemObject>();
    script_chooses(first);
    require(stalker.best_weapon() == first && !script_got_a_weapon(), "the first weapon was not chosen");
    require(stalker.best_weapon() == first && script_got_a_weapon(), "the script does not get the best weapon");

    destroy(stalker, second);
    require(stalker.best_weapon() == first && script_got_a_weapon(), "another item has changed the choice");

    second = create<CInventoryItemObject>();
    script_chooses(second);
    destroy(stalker, first);
    require(stalker.best_weapon() == second && !script_got_a_weapon(), "the script got the destroyed weapon");

    // Without a new choice, the caller gets the kept pointer.
    stalker.can_select_weapon(false);
    destroy(stalker, second);
    require(!stalker.best_weapon(), "the destroyed weapon is still the best one");
    stalker.can_select_weapon(true);
}

void only_the_destroyed_item_is_forgotten(CAI_Stalker& stalker)
{
    CInventoryItemObject* items[4];
    for (CInventoryItemObject*& item : items)
        item = create<CInventoryItemObject>();
    stalker.m_best_item_to_kill = items[0];
    stalker.m_best_ammo = items[1];
    stalker.m_best_found_item_to_kill = items[2];
    stalker.m_best_found_ammo = items[3];
    for (CInventoryItemObject*& item : items)
    {
        destroy(stalker, item); // it is null now
        require(stalker.m_best_item_to_kill == items[0] && stalker.m_best_ammo == items[1] &&
                stalker.m_best_found_item_to_kill == items[2] && stalker.m_best_found_ammo == items[3],
            "the stalker keeps a destroyed item, or has lost another one");
    }
}

void a_destroyed_enemy_is_forgotten(CAI_Stalker& stalker)
{
    CAI_Stalker* enemy = create<CAI_Stalker>();
    stalker.throw_target(Fvector().set(1.f, 2.f, 3.f), enemy);
    stalker.memory().enemy().set_enemy(enemy);
    require(stalker.memory().enemy().selected() == enemy, "the enemy was not selected");
    destroy(stalker, enemy);
    require(!ignored_by_throw(stalker), "a grenade is still thrown at the destroyed enemy");
    require(!stalker.memory().enemy().selected(), "the destroyed enemy is still selected");
}

struct Target : CInventoryItemObject
{
    void Center(Fvector& center) const override { center.set(1.f, 2.f, 3.f); }
};

// An action that uses its target in each possible way
CScriptEntityAction action_with(CGameObject* target)
{
    CScriptGameObject* object = target->lua_game_object();
    CScriptMovementAction move(MonsterSpace::eBodyStateStand, MonsterSpace::eMovementTypeWalk,
        DetailPathManager::eDetailPathTypeSmooth, object);
    CScriptWatchAction look(SightManager::eSightTypePosition, object);
    CScriptObjectAction use(object, MonsterSpace::eObjectActionIdle);
    CScriptMonsterAction attack(MonsterSpace::eGA_Attack, object);
    CScriptActionCondition until(CScriptActionCondition::MOVEMENT_FLAG | CScriptActionCondition::WATCH_FLAG |
        CScriptActionCondition::ACT_FLAG, 1000.0);
    CScriptEntityAction action;
    action.SetAction(move);
    action.SetAction(look);
    action.SetAction(use);
    action.SetAction(attack);
    action.SetAction(until);
    return action;
}

bool aims_at(const CScriptEntityAction& action, const CObject* target)
{
    return action.m_tMovementAction.m_tpObjectToGo == target && action.m_tWatchAction.m_tpObjectToWatch == target &&
        action.m_tObjectAction.m_tpObject == target && action.m_tMonsterAction.m_tObject == target;
}

void a_script_action_ends_with_its_target(CAI_Stalker& stalker)
{
    Target* target = create<Target>();
    Target* other = create<Target>();
    for (CGameObject* object : {target, target, other})
    {
        const CScriptEntityAction action = action_with(object);
        stalker.AddAction(&action);
    }
    CScriptEntityAction& current = *stalker.GetCurrentAction();
    stalker.bfAssignWatch(&current);
    require(current.m_tWatchAction.m_tWatchVector.similar(Fvector().set(1.f, 2.f, 3.f)),
        "the stalker does not look at the target");
    current.m_tWatchAction.m_bCompleted = false;

    destroy(stalker, target);
    require(aims_at(*stalker.GetActionByIndex(0), nullptr) && aims_at(*stalker.GetActionByIndex(1), nullptr),
        "an action still aims at the destroyed target");
    const CScriptEntityAction& last = *stalker.GetActionByIndex(2);
    require(aims_at(last, other) && !last.CheckIfMovementCompleted() && !last.CheckIfWatchCompleted() &&
            !last.CheckIfObjectCompleted() && !last.CheckIfMonsterActionCompleted(),
        "an action with another target was changed");

    require(!stalker.bfAssignMovement(&current) && !stalker.bfAssignWatch(&current),
        "the stalker still follows the destroyed target");
    current.CheckIfActionCompleted(); // The first call only starts the action.
    require(current.CheckIfActionCompleted(), "the action without a target does not end");

    stalker.ClearActionQueue();
    destroy(stalker, other);
}

void a_monster_does_not_follow_a_destroyed_target()
{
    CAI_Flesh& monster = *create<CAI_Flesh>();
    Target* target = create<Target>();
    const CScriptEntityAction action = action_with(target);
    monster.AddAction(&action);
    destroy(monster, target);

    CScriptEntityAction& current = *monster.GetCurrentAction();
    require(!monster.bfAssignMovement(&current) && !monster.bfAssignMonsterAction(&current),
        "the monster still follows the destroyed target");
    require(current.CheckIfMovementCompleted() && current.CheckIfMonsterActionCompleted(),
        "the action of the monster does not end");
}

struct CountedAmmo : CWeaponAmmo
{
    int updates = 0;
    CObject* wakes = nullptr;
    bool NeedToDestroyObject() const override { return false; } // The test has no game mode.
    void shedule_Update(u32 time) override
    {
        ++updates;
        CWeaponAmmo::shedule_Update(time);
        if (wakes)
            wakes->wake_up();
    }
};

// Frames of 20 ms, two metres from the camera
int updates_in(int milliseconds, CountedAmmo& ammo)
{
    ammo.updates = 0;
    for (int time = 0; time < milliseconds; time += 20)
    {
        Device.dwTimeGlobal += 20;
        ++Device.dwFrame;
        Engine.Sheduler.Update();
    }
    return ammo.updates;
}

void things_in_a_bag_rest(CAI_Stalker& stalker)
{
    Device.Statistic = &zeroed<CStats>();
    Device.dwTimeGlobal = 1000;
    Device.vCameraPosition.set(2.f, 0.f, 0.f);
    CountedAmmo& ammo = *create<CountedAmmo>();
    Engine.Sheduler.Register(&ammo);
    require(updates_in(4000, ammo) >= 60, "ammunition on the ground is updated too rarely");

    set_parent(ammo, &stalker);
    updates_in(2000, ammo);
    const int in_bag = updates_in(10000, ammo);
    require(in_bag >= 9 && in_bag <= 11, "ammunition in a bag does not rest");

    updates_in(500, ammo);
    set_parent(ammo, nullptr);
    ammo.wake_up();
    require(updates_in(20, ammo) == 1, "ammunition that leaves the bag is not updated at once");
    require(updates_in(4000, ammo) >= 60, "ammunition that left the bag still rests");

    // It can be woken in its own update, and after it in the update of another object.
    set_parent(ammo, &stalker);
    updates_in(2000, ammo);
    ammo.wakes = &ammo;
    ammo.wake_up();
    require(updates_in(2000, ammo) == 100, "ammunition does not wake itself");
    ammo.wakes = nullptr;
    CountedAmmo& owner = *create<CountedAmmo>();
    Engine.Sheduler.Register(&owner);
    updates_in(2000, ammo);
    owner.wakes = &ammo;
    owner.updates = 0;
    const int woken = updates_in(4000, ammo);
    require(owner.updates >= 60 && woken >= owner.updates - 1, "a thing misses that another object wakes it");
    owner.wakes = nullptr;

    // Its script must notice nothing, also if it comes late.
    updates_in(2500, ammo);
    ammo.set_object(xr_new<CScriptBinderObject>(ammo.lua_game_object()));
    require(updates_in(20, ammo) == 1, "a new script does not wake its thing");
    require(updates_in(4000, ammo) >= 60, "a thing with a script rests");

    Engine.Sheduler.Unregister(&owner);
    Engine.Sheduler.Unregister(&ammo);
    set_parent(ammo, nullptr);
    updates_in(20, ammo);
}

void the_engine_finds_script_functions()
{
    CScriptEngine& engine = ai().script_engine();
    require(luaL_dostring(engine.lua(),
        "function in_globals() end\n"
        "a_number = 1\n"
        "outer = {[1] = true, in_table = function() end, inner = {deep = function() end}}\n"
        "setmetatable(outer, {__index = _G})\n") == 0, "the scripts of the test are wrong");
    const int top = lua_gettop(engine.lua());
    for (LPCSTR name : {"in_globals", "_G.in_globals", "outer.in_table", "outer.inner.deep"})
    {
        ::luabind::functor<void> function;
        require(engine.functor(name, function) && function.is_valid(), "a script function is not found");
    }
    // A namespace does not lend the functions of its metatable.
    for (LPCSTR name : {"missing", "a_number", "outer.in_globals", "outer.missing", "outer.inner"})
    {
        ::luabind::functor<void> function;
        require(!engine.functor(name, function), "something else is taken for a script function");
    }
    require(engine.object("_G", "a_number", LUA_TNUMBER), "a value of another type is not found");
    require(lua_gettop(engine.lua()) == top, "a search leaves values on the stack");
}
} // namespace stalker_item_tests

int StalkerItemTests(int, char**)
{
    using namespace stalker_item_tests;

    const fs::path root = fs::temp_directory_path() /
        ("Stalker Items " + std::to_string(std::chrono::system_clock::now().time_since_epoch().count()));
    fs::create_directories(root / "gamedata");
    fs::create_directories(root / "scripts");
    fs::current_path(root);
    const auto write = [](const char* name, const char* text) { std::ofstream(name, std::ios::binary) << text; };
    write("fsgame.ltx",
        "$game_data$ = true| true| $fs_root$| gamedata\\\n"
        "$app_data_root$ = true| false| $fs_root$| appdata\\\n"
        "$logs$ = true| false| $fs_root$| logs\\\n"
        "$game_config$ = true| false| $fs_root$| configs\\\n"
        "$game_scripts$ = true| false| $fs_root$| scripts\\\n");
    write("scripts/_g.script",
        "function update_best_weapon(npc, weapon)\n"
        "  _G.had_weapon = weapon ~= nil\n"
        "  return _G.chosen\n"
        "end\n");
    Core._initialize("stalker_items", nullptr, TRUE, "fsgame.ltx");

    char settings[] = "[inventory]\r\nmax_weight = 50\r\n[story_ids]\r\n[spawn_story_ids]\r\n"
        "[deathmatch_team0]\r\npistols = a\r\nshotgun = b\r\nassault = c\r\nsniper_rifles = d\r\nheavy_weapons = e\r\n"
        "[game_relations]\r\nrating = novice\r\nreputation = neutral\r\ncommunities = stalker, 1\r\n";
    IReader reader(settings, static_cast<int>(sizeof(settings) - 1));
    pSettings = pGameIni = xr_new<CInifile>(&reader, "test");

    CHARACTER_COMMUNITY::InitInternal();
    CHARACTER_RANK::InitInternal();
    CHARACTER_REPUTATION::InitInternal();

    setup_luabind_allocator();
    g_ai_space = xr_new<CAI_Space>();
    CScriptEngine* engine = xr_new<CScriptEngine>();
    set_script_engine(*g_ai_space, engine);
    engine->init();
    // The tested code needs no more of the game and the level than this.
    g_pGamePersistent = &zeroed<IGame_Persistent>();
    g_pGamePersistent->m_game_params.m_e_game_type = eGameIDSingle;
    // An object also gives its model back when it has none.
    const auto platform = xray::platform::create_sdl_platform_runtime();
    R5RenderDeviceRender device{*platform};
    R5RenderInterface render{device};
    ::Render = &render;
    the_engine_finds_script_functions();
    CLevel& level = zeroed<CLevel>();
    set_spawn_manager(level, xr_new<CClientSpawnManager>());
    g_pGameLevel = &level;

    CAI_Stalker& stalker = *create<CAI_Stalker>();
    // As reinit() does it
    stalker.planner().m_object = &stalker;
    stalker.can_select_weapon(true);
    stalker.m_best_item_to_kill = nullptr;
    stalker.m_best_ammo = nullptr;

    a_destroyed_best_weapon_is_forgotten(stalker);
    only_the_destroyed_item_is_forgotten(stalker);
    a_destroyed_enemy_is_forgotten(stalker);
    a_script_action_ends_with_its_target(stalker);
    a_monster_does_not_follow_a_destroyed_target();
    things_in_a_bag_rest(stalker);

    fs::current_path("/");
    std::error_code still_open; // Windows keeps the open log
    fs::remove_all(root, still_open);
    std::puts("stalker items: ok");
    std::fflush(stdout);
    std::_Exit(EXIT_SUCCESS);
}
