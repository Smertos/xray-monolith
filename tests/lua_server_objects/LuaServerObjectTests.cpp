// Scripts keep server objects and use them after the engine has released them.
// These are real script classes, created and released like in the game.
#include "pch_script.h"

#include "object_factory.h"
#include "object_item_script.h"
#include "script_engine.h"
#include "xrServer_Objects.h"
#include "xrServer_Objects_ALife.h"
#include "xrServer_Objects_ALife_Monsters.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

extern void export_classes(lua_State* L);
extern void setup_luabind_allocator();

namespace
{
lua_State* L = nullptr;

void require(bool condition, const char* message)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::fflush(stderr);
    std::_Exit(EXIT_FAILURE);
}

void run(const char* code)
{
    if (luaL_loadstring(L, code) == 0 && lua_pcall(L, 0, 0, 0) == 0)
        return;
    std::fprintf(stderr, "FAIL: %s\nin: %s\n", lua_tostring(L, -1), code);
    std::fflush(stderr);
    std::_Exit(EXIT_FAILURE);
}

void collect_garbage()
{
    // The first pass runs the finalizers, the second one frees the memory.
    lua_gc(L, LUA_GCCOLLECT, 0);
    lua_gc(L, LUA_GCCOLLECT, 0);
}

// Every object holds its section name, so the references count living objects.
struct Section
{
    explicit Section(const char* text) : name(text), idle(references()) {}
    u32 references() const { return name._get()->dwReference; }
    u32 living_objects() const { return references() - idle; }

    shared_str name;
    u32 idle;
};

CSE_Abstract* create(const char* script_class, const char* section)
{
    const CObjectItemScript factory(
        ::luabind::get_globals(L)[script_class], TEXT2CLSID("ON_OFF_S"), section);
    CSE_Abstract* object = factory.server_object(section);
    require(object != nullptr, "a script object was not created");
    return object;
}

// xr_motivator.script, called for every stalker in every update:
//   self.squad = self.squad or get_object_squad(object)
//   if (self.squad and self.squad:commander_id() == id) then self.squad:update() end
void a_released_squad_stays_harmless_for_scripts()
{
    const Section section("test_squad");
    CSE_Abstract* squad = create("test_squad", "test_squad");
    squad->ID = 17;
    ::luabind::get_globals(L)["get_object_squad"] = squad;
    run("binder = { squad = get_object_squad }  get_object_squad = nil");
    require(section.living_objects() == 1, "the squad does not exist");

    F_entity_Destroy(squad);
    require(!squad, "the caller kept a pointer");
    // What the game does next: new objects take the memory of the old ones.
    for (int index = 0; index != 200; ++index)
    {
        CSE_Abstract* other = create("test_squad", "other_squad");
        std::memset(xr_malloc(1024 + index * 8), 0xab, 1024 + index * 8);
        F_entity_Destroy(other);
    }
    collect_garbage();

    run("for update = 1, 100 do\n"
        "  assert(binder.squad:commander_id() == 65535)\n"
        "  assert(binder.squad:npc_count() == 0)\n"
        "  for member in binder.squad:squad_members() do error('a member is left') end\n"
        "  if binder.squad:commander_id() == 17 then error('wrong commander') end\n"
        "  binder.squad:update()\n"
        "end\n"
        "assert(binder.squad.id == 17 and binder.squad:section_name() == 'test_squad')\n"
        "assert(binder.squad.script_field == 'kept')\n"
        "assert(updates == 100)");
    // None of these may put the squad back into the game.
    run("binder.squad:register_member(5)\n"
        "binder.squad:unregister_member(5)\n"
        "binder.squad:force_change_position(vector())\n"
        "binder.squad:switch_online()\n"
        "binder.squad:switch_offline()\n"
        "assert(binder.squad:npc_count() == 0)");
    require(section.living_objects() == 1, "the squad was deleted while a script held it");

    run("binder = nil");
    collect_garbage();
    require(section.living_objects() == 0, "the squad outlived its last reference");
}

void objects_without_references_are_collected()
{
    const Section section("test_squad");
    for (int index = 0; index != 500; ++index)
    {
        CSE_Abstract* squad = create("test_squad", "test_squad");
        F_entity_Destroy(squad);
    }
    collect_garbage();
    require(section.living_objects() == 0, "released objects pile up");
}

// Classes without a script part are kept for a while, but not forever.
void plain_objects_are_kept_for_a_while()
{
    const Section section("test_restrictor");
    const auto create_plain = [&section] {
        CSE_Abstract* object = xr_new<CSE_ALifeSpaceRestrictor>(section.name.c_str());
        return object->init();
    };
    CSE_Abstract* object = create_plain();
    object->ID = 23;
    ::luabind::get_globals(L)["plain"] = smart_cast<CSE_ALifeDynamicObject*>(object);
    F_entity_Destroy(object);
    for (int index = 0; index != 500; ++index)
        std::free(std::memset(std::malloc(400 + index * 4), 0xab, 400 + index * 4));
    run("assert(plain.id == 23 and plain:section_name() == 'test_restrictor')  plain = nil");

    for (int index = 0; index != 3000; ++index)
    {
        CSE_Abstract* other = create_plain();
        F_entity_Destroy(other);
    }
    require(section.living_objects() <= 1024, "released objects pile up");
    delete_released_server_objects();
    require(section.living_objects() == 0, "a released object was not deleted");
}

void closing_lua_deletes_the_rest()
{
    const Section section("test_squad");
    CSE_Abstract* squad = create("test_squad", "test_squad");
    ::luabind::get_globals(L)["kept"] = squad;
    F_entity_Destroy(squad);
    lua_close(L);
    require(section.living_objects() == 0, "a squad outlived the script engine");
}
} // namespace

// The linker sends the startup code here instead of to the engine's main().
extern "C" int __wrap_main()
{
    Core._initialize("lua_server_objects", nullptr, FALSE);
    char settings[] =
        "[script]\r\ncurrent_server_entity_version = 1\r\n"
        "[test_squad]\r\nclass = ON_OFF_S\r\n"
        "[other_squad]\r\nclass = ON_OFF_S\r\n"
        "[test_restrictor]\r\nclass = SPACE_RS\r\n";
    IReader reader(settings, static_cast<int>(sizeof(settings) - 1));
    pSettings = xr_new<CInifile>(&reader, "test");

    setup_luabind_allocator();
    L = luaL_newstate();
    luaL_openlibs(L);
    ::luabind::open(L);
    export_classes(L);
    run("updates = 0\n"
        "class 'test_squad' (cse_alife_online_offline_group)\n"
        "function test_squad:__init(section) super(section)  self.script_field = 'kept' end\n"
        "function test_squad:update()\n"
        "  updates = updates + 1\n"
        "  cse_alife_online_offline_group.update(self)\n"
        "end");

    a_released_squad_stays_harmless_for_scripts();
    objects_without_references_are_collected();
    plain_objects_are_kept_for_a_while();
    closing_lua_deletes_the_rest();
    std::puts("lua server objects: ok");
    std::fflush(stdout);
    // The engine globals are not made to be destroyed without a full shutdown.
    std::_Exit(EXIT_SUCCESS);
}
