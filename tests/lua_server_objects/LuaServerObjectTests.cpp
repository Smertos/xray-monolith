// Scripts keep server objects and use them after the engine has released them.
// These are real script classes, created and released like in the game.
#include "pch_script.h"

#include "ai_space.h"
#include "alife_graph_registry.h"
#include "alife_group_registry.h"
#include "alife_object_registry.h"
#include "alife_schedule_registry.h"
#include "alife_simulator.h"
#include "alife_smart_terrain_registry.h"
#include "alife_story_registry.h"
#include "object_factory.h"
#include "object_item_script.h"
#include "script_engine.h"
#include "xrServer_Objects.h"
#include "xrServer_Objects_ALife.h"
#include "xrServer_Objects_ALife_Monsters.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

extern void export_classes(lua_State* L);
extern "C" int luaopen_marshal(lua_State* L);
extern void setup_luabind_allocator();

// Only the game itself sets the simulator, but an explicit instantiation may
// name a private member.
template <auto Member>
struct Reveal
{
    friend auto simulator_of_the_game() { return Member; }
};
auto simulator_of_the_game();
template struct Reveal<&CAI_Space::m_alife_simulator>;

namespace lua_server_object_tests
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
    // luabind leaves the last object that it has created in this variable.
    lua_pushnil(L);
    lua_setglobal(L, "super");
    // The first pass runs the finalizers, the second one frees the memory.
    lua_gc(L, LUA_GCCOLLECT, 0);
    lua_gc(L, LUA_GCCOLLECT, 0);
}

// The game deletes on the main thread, once per frame.
void next_frame()
{
    collect_garbage();
    update_released_server_objects();
}

void open_lua()
{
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
        "end\n"
        "class 'test_terrain' (cse_alife_smart_zone)\n"
        "function test_terrain:__init(section) super(section)  self.first_id = self.id end\n"
        "class 'named_terrain' (cse_alife_smart_zone)\n"
        "function named_terrain:__init(section) super(section)  self.id = 'own' end");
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
    next_frame();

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
    next_frame();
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
    next_frame();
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
    update_released_server_objects();
    require(section.living_objects() <= 1024, "released objects pile up");
    delete_released_server_objects();
    require(section.living_objects() == 0, "a released object was not deleted");
}

// A graph with a single point
struct Graph : CALifeGraphRegistry
{
    Graph() { m_objects.resize(1); }
};

// CALifeSimulator loads a whole game when it is constructed. This one has the same
// bases and only the lists that squads use.
struct Simulator : CALifeUpdateManager, CALifeInteractionManager
{
    Simulator()
        : CALifeSimulatorBase(nullptr, "alife"), CALifeUpdateManager(nullptr, "alife"),
          CALifeInteractionManager(nullptr, "alife")
    {
        m_objects = xr_new<CALifeObjectRegistry>("alife");
        m_graph_objects = xr_new<Graph>();
        m_scheduled = xr_new<CALifeScheduleRegistry>();
        m_story_objects = xr_new<CALifeStoryRegistry>();
        m_smart_terrains = xr_new<CALifeSmartTerrainRegistry>();
        m_groups = xr_new<CALifeGroupRegistry>();
        can_register_objects(false);
    }

    CALifeSimulator* game() { return reinterpret_cast<CALifeSimulator*>(static_cast<CALifeUpdateManager*>(this)); }
    void setup_simulator(CSE_ALifeObject* object) override { object->m_alife_simulator = game(); }

    void add(CSE_ALifeDynamicObject* object, u16 id)
    {
        object->ID = id;
        object->m_tGraphID = 0;
        register_object(object, true);
    }

    // Like unregister_object(), but without the map and the relations of a level
    void remove(CSE_ALifeDynamicObject* object)
    {
        m_objects->remove(object->ID);
        m_groups->remove(object);
        m_graph_objects->remove(object, object->m_tGraphID);
        m_scheduled->remove(object);
    }

    CALifeSmartTerrainRegistry& terrains() { return *m_smart_terrains; }

    bool in_game(u16 id)
    {
        const auto& point = const_cast<CALifeGraphRegistry::CGraphPointInfo&>(m_graph_objects->objects()[0]);
        const bool scheduled = m_scheduled->object(id, true) != nullptr;
        const bool in_graph = point.objects().objects().count(id) != 0;
        require(scheduled == in_graph, "an object is in the graph or in the schedule only");
        return scheduled;
    }
};

Simulator* simulator = nullptr;

CSE_ALifeMonsterZombie* create_monster(u16 id)
{
    CSE_ALifeMonsterZombie* monster = xr_new<CSE_ALifeMonsterZombie>("test_monster");
    monster->init();
    simulator->add(monster, id);
    require(simulator->in_game(id), "a new monster is not in the game");
    return monster;
}

void objects_are_found_by_their_number()
{
    CALifeObjectRegistry& objects = *xr_new<CALifeObjectRegistry>("alife");
    const u16 numbers[] = {0, 1, 4000, 65534, 65535};
    CSE_ALifeMonsterZombie* monsters[std::size(numbers)];
    for (std::size_t index = 0; index != std::size(numbers); ++index)
    {
        monsters[index] = xr_new<CSE_ALifeMonsterZombie>("test_monster");
        monsters[index]->ID = numbers[index];
        require(!objects.object(numbers[index], true), "an object exists before it is added");
        objects.add(monsters[index]);
    }
    for (std::size_t index = 0; index != std::size(numbers); ++index)
        require(objects.object(numbers[index], true) == monsters[index], "a number belongs to another object");

    objects.remove(4000);
    require(!objects.object(4000, true) && objects.objects().size() == 4, "a released object is still found");
    CSE_ALifeMonsterZombie* const next = xr_new<CSE_ALifeMonsterZombie>("test_monster");
    next->ID = 4000;
    objects.add(next);
    require(objects.object(4000, true) == next, "the next object with a used number is not found");
    for (const auto& [number, object] : objects.objects())
        require(objects.object(number, true) == object, "the list and the table differ");

    CMemoryWriter saved;
    saved.open_chunk(OBJECT_CHUNK_DATA);
    saved.w_u32(0);
    saved.close_chunk();
    IReader reader(saved.pointer(), static_cast<int>(saved.size()));
    objects.load(reader);
    for (const u16 number : numbers)
        require(!objects.object(number, true), "an object of the last game is found after loading");
    CALifeObjectRegistry* registry = &objects;
    xr_delete(registry);
    for (CSE_ALifeMonsterZombie* monster : monsters)
        xr_delete(monster);
    CSE_ALifeMonsterZombie* last = next;
    xr_delete(last);
}

// A terrain keeps its number in the script object while it is in the game.
void a_terrain_has_its_number()
{
    const Section section("test_terrain");
    const char* const names[] = {"first", "second", "named"};
    CSE_Abstract* objects[] = {create("test_terrain", "test_terrain"), create("test_terrain", "test_terrain"),
        create("named_terrain", "test_terrain")};
    CSE_ALifeDynamicObject* terrains[3];
    for (int index = 0; index != 3; ++index)
    {
        terrains[index] = smart_cast<CSE_ALifeDynamicObject*>(objects[index]);
        ::luabind::get_globals(L)[names[index]] = objects[index];
        terrains[index]->ID = u16(50 + index);
    }
    run("assert(first.first_id == 65535 and first.id == 50 and second.id == 51 and named.id == 'own')");
    for (int index = 0; index != 3; ++index)
        simulator->add(terrains[index], u16(60 + index));
    run("assert(first.id == 60 and second.id == 61 and named.id == 'own' and first.first_id == 65535)");

    // The script reads its own copy, not the engine object.
    terrains[1]->ID = 99;
    run("assert(second.id == 61)");
    terrains[1]->ID = 61;

    // It leaves the game, gets another number and comes back.
    const auto remove = [](CSE_ALifeDynamicObject* terrain) {
        simulator->remove(terrain);
        simulator->terrains().remove(terrain);
    };
    remove(terrains[0]);
    terrains[0]->ID = 70;
    run("assert(first.id == 70 and second.id == 61)");
    simulator->add(terrains[0], 71);
    run("assert(first.id == 71)");

    for (int index = 0; index != 3; ++index)
    {
        remove(terrains[index]);
        F_entity_Destroy(objects[index]);
    }
    run("assert(first.id == 71 and second.id == 61 and named.id == 'own')  first = nil  second = nil  named = nil");
    next_frame();
    require(section.living_objects() == 0, "a terrain outlived its last reference");
}

void a_released_squad_returns_its_members()
{
    const Section section("test_squad");
    CSE_Abstract* object = create("test_squad", "test_squad");
    CSE_ALifeOnlineOfflineGroup* squad = smart_cast<CSE_ALifeOnlineOfflineGroup*>(object);
    simulator->add(squad, 30);
    CSE_ALifeMonsterZombie* members[] = {create_monster(31), create_monster(32)};
    ::luabind::get_globals(L)["squad"] = squad;
    run("squad:register_member(31)  squad:register_member(32)\n"
        "assert(squad:npc_count() == 2 and squad:commander_id() == 31)");
    require(members[0]->m_group_id == 30 && members[1]->m_group_id == 30, "a member does not know its squad");
    require(!simulator->in_game(31) && !simulator->in_game(32), "the squad did not take its members");

    simulator->remove(squad);
    F_entity_Destroy(object);
    require(members[0]->m_group_id == 0xffff && members[1]->m_group_id == 0xffff,
        "a member belongs to a released squad");
    require(simulator->in_game(31) && simulator->in_game(32), "a member did not return to the game");
    run("assert(squad:npc_count() == 0 and squad:commander_id() == 65535)\n"
        "squad:register_member(31)  squad:update()\n"
        "assert(squad:npc_count() == 0)");
    require(members[0]->m_group_id == 0xffff && simulator->in_game(31), "a released squad took a member");

    run("squad = nil");
    next_frame();
    require(section.living_objects() == 0, "the squad outlived its last reference");
    require(simulator->in_game(31) && simulator->in_game(32), "the end of a squad changed its former members");
    for (CSE_ALifeMonsterZombie* member : members)
    {
        CSE_Abstract* monster = member;
        simulator->remove(member);
        F_entity_Destroy(monster);
    }
    delete_released_server_objects();
}

// alife():register(), alife():release(), alife():kill_entity() and the brain
void a_released_object_does_not_return_to_the_game()
{
    const Section squads("test_squad");
    const Section monsters("test_monster");
    CSE_ALifeMonsterZombie* monster = create_monster(40);
    CSE_Abstract* squad = create("test_squad", "test_squad");
    ::luabind::get_globals(L)["monster"] = static_cast<CSE_ALifeMonsterAbstract*>(monster);
    ::luabind::get_globals(L)["squad"] = squad;
    ::luabind::get_globals(L)["game"] = simulator->game();

    simulator->remove(monster);
    CSE_Abstract* objects[] = {monster, squad};
    for (CSE_Abstract* object : objects)
    {
        CSE_Abstract* again = object;
        F_entity_Destroy(object);
        F_entity_Destroy(again);
    }
    run("for _, object in ipairs({monster, squad}) do\n"
        "  assert(game:register(object) == nil)\n"
        "  game:release(object, true)\n"
        "end\n"
        "game:kill_entity(monster)\n"
        "monster:brain():update()\n"
        "monster:update()");
    require(!simulator->in_game(40), "a released monster is in the game");
    require(squads.living_objects() == 1 && monsters.living_objects() == 1, "a released object was deleted");

    run("monster = nil  squad = nil  game = nil");
    next_frame();
    delete_released_server_objects();
    require(squads.living_objects() == 0 && monsters.living_objects() == 0, "a released object was not deleted once");
}

// An object that a script has created and that never was in the game
void an_object_that_lua_owns_is_not_deleted()
{
    const Section section("test_squad");
    run("own = test_squad('test_squad')");
    CSE_Abstract* object = ::luabind::object_cast<CSE_Abstract*>(::luabind::get_globals(L)["own"]);
    F_entity_Destroy(object);
    require(section.living_objects() == 1, "the engine deleted an object of Lua");
    run("assert(own.script_field == 'kept')  own = nil");
    next_frame();
    require(section.living_objects() == 0, "Lua did not delete its object");
}

// A script may release a squad in the middle of its update, and Lua may collect
// garbage right after that. The update still uses the squad.
void nothing_is_deleted_during_an_update()
{
    const Section section("test_squad");
    CSE_Abstract* object = create("test_squad", "test_squad");
    CSE_Abstract* updated = object;
    F_entity_Destroy(object);
    collect_garbage();
    require(section.living_objects() == 1 && updated->m_released, "a squad was deleted during its update");
    next_frame();
    require(section.living_objects() == 0, "the squad was not deleted in the next frame");
}

// While the main thread renders, the second thread of the game updates squads and
// collects garbage.
void only_the_main_thread_deletes()
{
    const Section squads("test_squad");
    const Section restrictors("test_restrictor");
    lua_gc(L, LUA_GCSTOP, 0);
    for (int index = 0; index != 2000; ++index)
    {
        CSE_Abstract* squad = create("test_squad", "test_squad");
        CSE_Abstract* restrictor = xr_new<CSE_ALifeSpaceRestrictor>("test_restrictor");
        std::thread([&] {
            F_entity_Destroy(squad);
            F_entity_Destroy(restrictor);
        }).join();
    }
    std::thread(collect_garbage).join();
    lua_gc(L, LUA_GCRESTART, 0);
    require(squads.living_objects() == 2000 && restrictors.living_objects() == 2000,
        "a destructor ran on another thread");
    update_released_server_objects();
    require(squads.living_objects() == 0, "the main thread did not delete the collected objects");
    require(restrictors.living_objects() <= 1024, "released objects pile up");
    delete_released_server_objects();
    require(restrictors.living_objects() == 0, "a released object was not deleted");
}

// A squad update on the second thread releases a squad, a script keeps it, and
// then the player loads another game.
void lua_restarts_after_a_release_on_another_thread()
{
    const Section section("test_squad");
    CSE_Abstract* squad = create("test_squad", "test_squad");
    ::luabind::get_globals(L)["kept"] = squad;
    std::thread([&] { F_entity_Destroy(squad); }).join();
    delete_released_server_objects();
    require(section.living_objects() == 1, "the squad was deleted while a script held it");
    close_lua(L);
    require(section.living_objects() == 0, "a squad outlived its script engine");

    open_lua();
    CSE_Abstract* other = create("test_squad", "test_squad");
    F_entity_Destroy(other);
    next_frame();
    require(section.living_objects() == 0, "released objects pile up");
}

struct CollectingRestrictor : CSE_ALifeSpaceRestrictor
{
    using CSE_ALifeSpaceRestrictor::CSE_ALifeSpaceRestrictor;
    ~CollectingRestrictor() override { collect_garbage(); }
};

// Destructors use Lua, so Lua may collect a squad while the lists are emptied.
void closing_lua_deletes_what_it_collects_meanwhile()
{
    const Section section("test_squad");
    lua_gc(L, LUA_GCSTOP, 0);
    CSE_Abstract* squad = create("test_squad", "test_squad");
    CSE_Abstract* restrictor = xr_new<CollectingRestrictor>("test_restrictor");
    F_entity_Destroy(squad);
    F_entity_Destroy(restrictor);
    close_lua(L);
    require(section.living_objects() == 0, "a squad outlived its script engine");
    open_lua();
}

void closing_lua_deletes_the_rest()
{
    const Section section("test_squad");
    CSE_Abstract* squad = create("test_squad", "test_squad");
    ::luabind::get_globals(L)["kept"] = squad;
    F_entity_Destroy(squad);
    close_lua(L);
    require(section.living_objects() == 0, "a squad outlived the script engine");
}

struct Thing
{
    int value = 7;
};
Thing thing;
Thing* pointer_to_thing() { return &thing; }
Thing copy_of_thing() { return thing; }

// The stock scripts set __persist on the metatable of one object of the engine, and it has to
// work for all of them. Without it, one such object in the data of a script stops the saving.
void saved_data_can_hold_an_engine_object()
{
    lua_State* const game = L;
    for (const char* first : {"pointer", "value"})
    {
        L = luaL_newstate();
        luaL_openlibs(L);
        ::luabind::open(L);
        luaopen_marshal(L);
        using namespace luabind;
        module(L)[(class_<Thing>("thing"), def("pointer", &pointer_to_thing), def("value", &copy_of_thing))];
        lua_getglobal(L, first);
        lua_setglobal(L, "first");
        run("local early = { pointer(), value() }\n"
            "getmetatable(first()).__persist = function() return function() return 'saved' end end\n"
            "local data = marshal.decode(marshal.encode({ early, pointer(), value(), 5 }))\n"
            "assert(data[1][1] == 'saved' and data[1][2] == 'saved')\n"
            "assert(data[2] == 'saved' and data[3] == 'saved' and data[4] == 5)");
        lua_close(L);
    }
    L = game;
}
} // namespace lua_server_object_tests

int LuaServerObjectTests(int, char**)
{
    using namespace lua_server_object_tests;

    Core._initialize("lua_server_objects", nullptr, FALSE);
    char settings[] =
        "[script]\r\ncurrent_server_entity_version = 1\r\n"
        "[test_squad]\r\nclass = ON_OFF_S\r\n"
        "[other_squad]\r\nclass = ON_OFF_S\r\n"
        "[test_restrictor]\r\nclass = SPACE_RS\r\n"
        "[test_terrain]\r\nclass = SMRTTRRN\r\n"
        "[test_monster]\r\nclass = SM_ZOMBI\r\nef_creature_type = 1\r\ngoing_speed = 1\r\neye_range = 1\r\n"
        "terrain = 255,255,255,255\r\nMaxHealthValue = 100\r\nsmart_terrain_choose_interval = 00:15:00\r\n"
        "[monsters_common]\r\nstay_after_death_time_interval = 1\r\n"
        "[alife]\r\nschedule_min = 1\r\nschedule_max = 1\r\nprocess_time = 1\r\n"
        "update_monster_factor = 1\r\nobjects_per_update = 1\r\nswitch_distance = 1\r\nswitch_factor = 1\r\n"
        "[story_ids]\r\n[spawn_story_ids]\r\n";
    IReader reader(settings, static_cast<int>(sizeof(settings) - 1));
    CInifile* config = xr_new<CInifile>(&reader, "test");
    pSettings = config;
    pGameIni = config;

    // Every server object looks this folder up, but no file is read from it.
    FS.append_path("$game_config$", "./", nullptr, FALSE);

    setup_luabind_allocator();
    open_lua();

    // Assigned here, because ai() would load the files of the game.
    g_ai_space = xr_new<CAI_Space>();
    simulator = xr_new<Simulator>();
    g_ai_space->*simulator_of_the_game() = simulator->game();

    saved_data_can_hold_an_engine_object();
    a_released_squad_stays_harmless_for_scripts();
    objects_are_found_by_their_number();
    a_terrain_has_its_number();
    a_released_squad_returns_its_members();
    a_released_object_does_not_return_to_the_game();
    an_object_that_lua_owns_is_not_deleted();
    nothing_is_deleted_during_an_update();
    only_the_main_thread_deletes();
    lua_restarts_after_a_release_on_another_thread();
    objects_without_references_are_collected();
    plain_objects_are_kept_for_a_while();
    closing_lua_deletes_what_it_collects_meanwhile();
    closing_lua_deletes_the_rest();
    std::puts("lua server objects: ok");
    std::fflush(stdout);
    // The engine globals are not made to be destroyed without a full shutdown.
    std::_Exit(EXIT_SUCCESS);
}
