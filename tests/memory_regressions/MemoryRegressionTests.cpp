#include "StdAfx.h"

#include "ai_space.h"
#include "game_graph.h"
#include "xrServer_Objects_ALife.h"
#include "ui/UILines.h"
#include "ui/UIXmlInit.h"

#include <ode/ode.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace
{
void require(bool condition, const char* message)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::fflush(stderr);
    std::_Exit(EXIT_FAILURE);
}

// The game fills these private members from its files.
template <auto Graph, auto Colors>
struct PrivateAccess
{
    friend void set_game_graph(CAI_Space& space, CGameGraph* graph) { space.*Graph = graph; }
    friend void set_color_defs(CUIXmlInit::ColorDefs* colors) { *Colors = colors; }
};
void set_game_graph(CAI_Space& space, CGameGraph* graph);
void set_color_defs(CUIXmlInit::ColorDefs* colors);
template struct PrivateAccess<&CAI_Space::m_game_graph, &CUIXmlInit::m_pColorDefs>;

// One level with one vertex.
CGameGraph* make_game_graph()
{
    static CMemoryWriter writer;
    xrGUID guid;
    std::memset(&guid, 0, sizeof(guid));
    const Fvector offset = {0.f, 0.f, 0.f};
    writer.w_u8(XRAI_CURRENT_VERSION);
    writer.w_u16(1); // vertices
    writer.w_u32(0); // edges
    writer.w_u32(0); // death points
    writer.w(&guid, sizeof(guid));
    writer.w_u8(1); // levels
    writer.w_stringZ("test_level");
    writer.w_fvector3(offset);
    writer.w_u8(0); // level id
    writer.w_stringZ("test_level");
    writer.w(&guid, sizeof(guid));
    CGameGraph::CVertex vertex;
    std::memset(static_cast<void*>(&vertex), 0, sizeof(vertex));
    writer.w(&vertex, sizeof(vertex));

    static IReader reader(writer.pointer(), writer.size());
    return xr_new<CGameGraph>(reader);
}

// From the second pass on, the loadout section name was read from a buffer of
// the previous pass.
void every_numbered_loadout_is_used()
{
    static char settings[] = "[test_object]\nclass = O_ACTOR\n";
    IReader settings_reader(settings, sizeof(settings) - 1);
    pSettings = xr_new<CInifile>(&settings_reader);
    FS.append_path("$game_config$", "no_such_directory", "", FALSE);
    g_ai_space = xr_new<CAI_Space>();
    set_game_graph(*g_ai_space, make_game_graph());

    CSE_ALifeObject* object = xr_new<CSE_ALifeObject>("test_object");
    object->m_tGraphID = 0;

    // The items do not exist, so each pass only draws one random number.
    ::Random.seed(1234);
    object->spawn_supplies("[spawn_loadout]\na = 1\nb = 1\nc = 1\n"
                           "[spawn_loadout2]\na = 1\nb = 1\nc = 1\n"
                           "[spawn_loadout3]\na = 1\nb = 1\nc = 1\n");
    const s32 next = ::Random.randI();

    ::Random.seed(1234);
    for (int pass = 0; pass != 3; ++pass)
        ::Random.randI();
    require(next == ::Random.randI(), "not every loadout section was used once");
}

class TestLines : public CUILines
{
public:
    using CUILines::GetColorFromText;
};

// The search for "%c[default]" compared as many characters as the text had
// before its "]", also past the end of the literal.
void text_colors_are_recognised()
{
    constexpr u32 text_color = 0xffffffff;
    constexpr u32 red = 0xffff0000;
    constexpr u32 green = 0xff00ff00;
    constexpr u32 blue = 0xff0000ff;
    CUIXmlInit::ColorDefs colors;
    colors["red"] = red;
    colors["d"] = green;
    colors["a_color_with_a_long_name"] = blue;
    set_color_defs(&colors);

    const TestLines lines;
    require(lines.GetColorFromText("%c[default]text") == text_color, "default color");
    require(lines.GetColorFromText("%c[a_color_with_a_long_name]text") == blue, "long color name");
    require(lines.GetColorFromText("%c[d]text") == green, "color name that starts like default");
    require(lines.GetColorFromText("%c[red]text%c[default]text") == red, "default color after another one");
    require(lines.GetColorFromText("%c[255,1,2,3]text") == color_argb(255, 1, 2, 3), "numeric color");
    set_color_defs(nullptr);
}

struct BodyState
{
    dReal position[3];
    dReal linear[3];
    dReal angular[3];
};

enum class InactiveJoint
{
    None,
    First,
    Last,
};

// A motor without axes adds no constraint row, like a ragdoll joint at rest.
void add_motor(dWorldID world, dBodyID first, dBodyID second)
{
    const dJointID motor = dJointCreateAMotor(world, 0);
    dJointAttach(motor, first, second);
    dJointSetAMotorNumAxes(motor, 0);
}

BodyState step_chain(InactiveJoint inactive)
{
    const dWorldID world = dWorldCreate();
    dWorldSetGravity(world, 0, -9.81f, 0);
    dBodyID bodies[3];
    for (int index = 0; index != 3; ++index)
    {
        bodies[index] = dBodyCreate(world);
        dBodySetPosition(bodies[index], dReal(index), 0, 0);
    }
    dBodySetLinearVel(bodies[2], 0, 1, 2);

    if (inactive == InactiveJoint::First)
        add_motor(world, bodies[0], bodies[1]);
    for (int index = 0; index != 2; ++index)
    {
        const dJointID ball = dJointCreateBall(world, 0);
        dJointAttach(ball, bodies[index], bodies[index + 1]);
        dJointSetBallAnchor(ball, dReal(index) + 0.5f, 0, 0);
    }
    if (inactive == InactiveJoint::Last)
        add_motor(world, bodies[0], bodies[1]);

    for (int step = 0; step != 20; ++step)
        dWorldStep(world, 0.01f);

    BodyState state;
    std::memcpy(state.position, dBodyGetPosition(bodies[1]), sizeof(state.position));
    std::memcpy(state.linear, dBodyGetLinearVel(bodies[1]), sizeof(state.linear));
    std::memcpy(state.angular, dBodyGetAngularVel(bodies[1]), sizeof(state.angular));
    dWorldDestroy(world);
    return state;
}

// The solver marks a joint without constraint rows with the tag -1, and used
// that tag as an array index before it skipped the joint.
void inactive_joints_do_not_change_the_physics()
{
    const BodyState expected = step_chain(InactiveJoint::None);
    require(expected.position[1] != 0, "the chain did not move");
    for (const InactiveJoint inactive : {InactiveJoint::First, InactiveJoint::Last})
    {
        const BodyState actual = step_chain(inactive);
        require(std::memcmp(&actual, &expected, sizeof(expected)) == 0,
            "an inactive joint changed the result");
    }
}
} // namespace

// The linker sends the startup code here instead of to the engine's main().
extern "C" int __wrap_main(int argc, char** argv)
{
    Core._initialize("memory_regressions", nullptr, FALSE);
    const char* only = argc > 1 ? argv[1] : "";
    if (!*only || !std::strcmp(only, "loadout"))
        every_numbered_loadout_is_used();
    if (!*only || !std::strcmp(only, "color"))
        text_colors_are_recognised();
    if (!*only || !std::strcmp(only, "joint"))
        inactive_joints_do_not_change_the_physics();
    std::puts("memory regressions: ok");
    std::fflush(stdout);
    // The engine globals are not made to be destroyed without a full shutdown.
    std::_Exit(EXIT_SUCCESS);
}
