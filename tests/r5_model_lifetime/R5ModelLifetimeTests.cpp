// Uses models after model_Delete in the way the engine does. Run it in an
// AddressSanitizer build to turn a stale pointer into a certain failure.
#include "StdAfx.h"

#include "../../Include/xrRender/Kinematics.h"
#include "../../Include/xrRender/RenderVisual.h"
#include "Fmesh.h"
#include "R5RenderDeviceRender.h"
#include "R5RenderInterface.h"
#include "R5SkeletalVisual.h"
#include "bone.h"
#include "xrPhysics/xrPhysics.h"
// Uses the export macro of xrPhysics.h.
#include "xrPhysics/PhysicsShell.h"
#include "Platform/SdlPlatformRuntime.h"
#include "R5TestModel.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

extern ENGINE_API BOOL g_bRendering;

namespace r5_model_lifetime_tests
{
using namespace r5_test_model;
namespace fs = std::filesystem;

void require(bool condition, const char* message)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::fflush(stderr);
    std::_Exit(EXIT_FAILURE);
}

constexpr u16 RootBone = 0;
constexpr u16 BarrelBone = 1;

struct Renderer
{
    Renderer()
    {
        write_model(model);
    }

    IRenderVisual* create(LPCSTR name = "weapons\\wpn_test")
    {
        IReader reader(model.pointer(), static_cast<int>(model.size()));
        IRenderVisual* visual = render.model_Create(name, &reader);
        require(visual && visual->dcast_PKinematics(), "the model was not created");
        return visual;
    }

    // Compares addresses only, so the visual may already be destroyed.
    bool alive(IRenderVisual* visual)
    {
        IRenderVisual* duplicate = render.model_Duplicate(visual);
        const bool result = duplicate != nullptr;
        render.model_Delete(duplicate, FALSE);
        return result;
    }

    // Opens no window and no Vulkan device: these models live in host memory.
    std::unique_ptr<xray::platform::PlatformRuntime> platform =
        xray::platform::create_sdl_platform_runtime();
    R5RenderDeviceRender device{*platform};
    R5RenderInterface render{device};
    CMemoryWriter model;
};

void bone_callback(CBoneInstance*)
{
}

void update_callback(IKinematics*)
{
}

// CObject::net_Destroy deletes the visual first. CPhysicsShellHolder then
// deactivates the shell, which resets the bone callbacks of that same visual.
void a_physics_shell_may_outlive_its_model()
{
    Renderer renderer;
    IRenderVisual* visual = renderer.create();
    IRenderVisual* const deleted = visual;
    IKinematics* kinematics = visual->dcast_PKinematics();
    for (const u16 bone : {RootBone, BarrelBone})
        kinematics->LL_GetBoneInstance(bone).set_callback(bctPhysics, bone_callback, nullptr);
    CPhysicsShell* shell = P_create_Shell();
    shell->set_Kinematics(kinematics);

    renderer.render.model_Delete(visual, FALSE);
    require(!visual, "model_Delete left the caller a pointer");
    shell->ZeroCallbacks();
    require(!kinematics->LL_GetBoneInstance(BarrelBone).callback(),
        "the shell did not reach the bones of the deleted model");
    xr_delete(shell);

    renderer.render.models_Clear(FALSE);
    require(!renderer.alive(deleted), "clearing the pool kept a deleted model");
}

void a_reused_model_is_like_new()
{
    Renderer renderer;
    require(renderer.render.get_generation() == IRender_interface::GENERATION_R2,
        "the game would give R5 the lights of R1, and campfires none");
    IRenderVisual* visual = renderer.create();
    IRenderVisual* const first = visual;
    IKinematics* kinematics = visual->dcast_PKinematics();
    const Fbox box = visual->getVisData().box;
    const u16 visible_bones = kinematics->LL_VisibleBoneCount();
    kinematics->LL_GetBoneInstance(BarrelBone).set_callback(bctPhysics, bone_callback, visual);
    kinematics->Callback(update_callback, visual);
    kinematics->LL_SetBoneVisible(BarrelBone, FALSE, TRUE);
    kinematics->LL_SetBoneRoot(BarrelBone);
    visual->getVisData().box.set(0.f, 0.f, 0.f, 0.f, 0.f, 0.f);
    visual->flags.set(IRenderVisualFlags::eNoShadow, TRUE);
    renderer.render.model_Delete(visual, FALSE);

    visual = renderer.create("Weapons\\WPN_test.ogf");
    require(visual == first, "the deleted model was not reused");
    require(!kinematics->LL_GetBoneInstance(BarrelBone).callback() &&
            !kinematics->GetUpdateCallback() && !kinematics->GetUpdateCallbackParam(),
        "a callback of the earlier owner survived");
    require(kinematics->LL_VisibleBoneCount() == visible_bones &&
            kinematics->LL_GetBoneVisible(BarrelBone) && kinematics->LL_GetBoneRoot() == RootBone,
        "the skeleton kept changes of the earlier owner");
    require(visual->getVisData().box.max.similar(box.max) &&
            !visual->flags.is(IRenderVisualFlags::eNoShadow),
        "the visual kept changes of the earlier owner");
    kinematics->CalculateBones(TRUE);
}

void clearing_the_pool_spares_live_models()
{
    Renderer renderer;
    IRenderVisual* live = renderer.create();
    IRenderVisual* deleted = renderer.create();
    IRenderVisual* discarded = renderer.create();
    IRenderVisual* const deleted_address = deleted;
    IRenderVisual* const discarded_address = discarded;
    require(live != deleted && deleted != discarded, "one model was handed out twice");

    renderer.render.model_Delete(discarded, TRUE);
    require(!renderer.alive(discarded_address), "a discarded model was kept");
    renderer.render.model_Delete(deleted, FALSE);
    require(renderer.alive(deleted_address), "a deleted model was not kept");
    renderer.render.models_Clear(TRUE);
    require(!renderer.alive(deleted_address), "clearing the pool kept a deleted model");
    require(renderer.alive(live), "clearing the pool destroyed a live model");
    live->dcast_PKinematics()->CalculateBones(TRUE);

    IRenderVisual* const live_address = live;
    renderer.render.model_Delete(live, FALSE);
    require(renderer.alive(live_address), "a deleted model was not kept");
    renderer.render.level_Unload();
    require(!renderer.alive(live_address), "a level unload kept a deleted model");
}

void models_deleted_during_rendering_wait_for_the_frame()
{
    Renderer renderer;
    IRenderVisual* visual = renderer.create();
    IRenderVisual* const pooled = visual;
    IRenderVisual* duplicate = renderer.render.model_Duplicate(visual);
    IRenderVisual* const unpooled = duplicate;
    g_bRendering = TRUE;
    renderer.render.model_Delete(visual, FALSE);
    renderer.render.model_Delete(duplicate, FALSE);
    require(renderer.create() != pooled, "a model was reused in the frame that deleted it");
    g_bRendering = FALSE;
    // The visuals the frame may still be drawing are untouched so far.
    require(renderer.alive(pooled) && renderer.alive(unpooled),
        "a model was destroyed while a frame was being rendered");

    renderer.render.drain_released_resources();
    require(!renderer.alive(unpooled), "a duplicate outlived the frame");
    require(renderer.create() == pooled, "the model was not reused after the frame");
}

template <typename Vertex>
Vertex surface_vertex()
{
    Vertex vertex = {};
    vertex.P.set(1.f, 2.f, 3.f);
    vertex.N.set(0.f, 1.f, 0.f);
    vertex.T.set(1.f, 0.f, 0.f);
    vertex.B.set(0.f, 0.f, 1.f);
    return vertex;
}

// As skinning.hlsl does it.
std::array<float, 3> skinned_position(const xray::render::r5::R5GpuSkinnedVertex& vertex,
    const std::vector<xray::render::r5::R5GpuSkinMatrix>& bones)
{
    std::array<float, 3> result = {};
    float rest = 1.f;
    for (std::size_t influence = 0; influence != 4; ++influence)
    {
        const float weight = influence == 3 ? rest : vertex.weights[influence] / 255.f;
        rest -= weight;
        const auto& bone = bones[vertex.bones[influence]];
        for (std::size_t axis = 0; axis != 3; ++axis)
        {
            const auto& row = axis == 0 ? bone.row0 : axis == 1 ? bone.row1 : bone.row2;
            result[axis] += weight * (row[0] * vertex.position[0] + row[1] * vertex.position[1] +
                row[2] * vertex.position[2] + row[3]);
        }
    }
    return result;
}

// Weights of stock characters add up to 1.01. R4 stores them in 8 bits, gives
// the last bone the rest up to 1, even below 0, and checks nothing.
void unusual_weights_are_used_as_in_r4()
{
    std::vector<vertBoned1W> one(3, surface_vertex<vertBoned1W>());
    std::vector<vertBoned2W> two(3, surface_vertex<vertBoned2W>());
    std::vector<vertBoned3W> three(3, surface_vertex<vertBoned3W>());
    std::vector<vertBoned4W> four(3, surface_vertex<vertBoned4W>());
    one[1].matrix = 1;
    two[0].matrix1 = two[1].matrix1 = two[2].matrix1 = 1;
    two[0].w = .3f;
    two[1].w = 1.2f;
    two[2].w = -.2f;
    three[0].m[1] = three[1].m[2] = 1;
    three[0].w[0] = .61f;
    three[0].w[1] = .4f;
    three[1].w[0] = .8f;
    three[1].w[1] = .21f;
    four[0].m[3] = four[1].m[1] = 1;
    four[0].w[0] = .5f;
    four[0].w[1] = .3f;
    four[0].w[2] = .21f;
    four[1].w[0] = -.1f;
    four[1].w[1] = 1.3f;
    const std::vector<u16> triangle = {0, 1, 2};

    CMemoryWriter model;
    write_model(model);
    model.open_chunk(OGF_CHILDREN);
    write_surface(model, 0, 1, one, triangle);
    write_surface(model, 1, 2, two, triangle);
    write_surface(model, 2, 3, three, triangle);
    write_surface(model, 3, 4, four, triangle);
    model.close_chunk();

    Renderer renderer;
    IReader reader(model.pointer(), static_cast<int>(model.size()));
    IRenderVisual* visual = renderer.render.model_Create("test\\weights", &reader);
    auto* skeleton = dynamic_cast<R5SkeletalVisual*>(visual);
    require(skeleton && skeleton->source_geometry().size() == 4, "a surface was rejected");
    // The second bone moves its share of a vertex by 10 along x.
    skeleton->LL_GetBoneInstance(RootBone).mRenderTransform.identity();
    skeleton->LL_GetBoneInstance(BarrelBone).mRenderTransform.translate(10.f, 0.f, 0.f);
    std::vector<xray::render::r5::R5GpuSkinMatrix> bones;
    require(skeleton->append_bones(bones) && bones.size() == 2, "a bone was lost");
    const auto stored = [](float weight)
    { return std::floor(std::clamp(weight, 0.f, 1.f) * 255.f + .5f) / 255.f; };
    const float second_bone[4][3] = {{0.f, 1.f, 0.f}, {stored(.3f), 1.f, 0.f},
        {stored(.4f), 1.f - stored(.8f) - stored(.21f), 0.f},
        {1.f - stored(.5f) - stored(.3f) - stored(.21f), 1.f, 0.f}};
    for (std::size_t surface = 0; surface != 4; ++surface)
    {
        const auto& source = skeleton->source_geometry()[surface];
        const auto vertices = xray::render::r5::pack_skinned_vertices(source);
        require(vertices.size() == 3 && source.indices32.size() == 3, "a surface was lost");
        const Fsphere bounds = skeleton->surface_bounds(source);
        for (std::size_t vertex = 0; vertex != 3; ++vertex)
        {
            const std::array<float, 3> position = skinned_position(vertices[vertex], bones);
            require(std::abs(position[0] - (1.f + 10.f * second_bone[surface][vertex])) < 1e-4f &&
                    std::abs(position[1] - 2.f) < 1e-4f,
                "the weights differ from R4");
            require(bounds.P.distance_to({position[0], position[1], position[2]}) <= bounds.R + 1e-4f,
                "a vertex is outside of the bounds of its surface");
        }
    }
}

void damaged_parts_do_not_cost_the_model()
{
    std::vector<vertBoned1W> vertices(4, surface_vertex<vertBoned1W>());
    vertices[3].matrix = 77;
    CMemoryWriter model;
    write_model(model);
    model.open_chunk(OGF_CHILDREN);
    // A missing bone, a missing vertex, and a rest of two indices.
    write_surface(model, 0, 1, vertices, {0, 1, 3, 0, 1, 9, 2, 1, 0, 1, 2});
    write_surface(model, 1, 12345, vertices, {0, 1, 2});
    model.close_chunk();

    Renderer renderer;
    IReader reader(model.pointer(), static_cast<int>(model.size()));
    IRenderVisual* visual = renderer.render.model_Create("test\\damaged", &reader);
    auto* skeleton = dynamic_cast<R5SkeletalVisual*>(visual);
    require(skeleton && skeleton->source_geometry().size() == 1, "the good surface is missing");
    const auto& source = skeleton->source_geometry()[0];
    require(xray::render::r5::pack_skinned_vertices(source).size() == 4 &&
            source.indices32 == std::vector<std::uint32_t>({0, 0, 0, 0, 0, 0, 2, 1, 0, 0, 0}),
        "the good triangle did not survive");
}

// CObject::cNameVisual_set and others use the result of model_Create at once.
void a_model_that_cannot_be_loaded_gets_a_replacement()
{
    Renderer renderer;
    char garbage[] = "this is not a model, but it is long enough to have a header";
    for (int attempt = 0; attempt != 2; ++attempt)
    {
        IReader reader(garbage, sizeof(garbage));
        IRenderVisual* visual = renderer.render.model_Create("weapons\\broken", &reader);
        require(visual && visual->dcast_PKinematics() &&
                visual->dcast_PKinematics()->LL_BoneCount() == 1,
            "a broken model has no usable replacement");
        visual->dcast_PKinematics()->CalculateBones(TRUE);
        renderer.render.model_Delete(visual, FALSE);
    }
    require(renderer.create() != nullptr, "a broken model spoiled the next one");
}

// Most characters share their motions, and those files are large.
void models_share_a_motion_file()
{
    Renderer renderer;
    CMemoryWriter model;
    write_model(model, MT_SKELETON_ANIM);
    model.open_chunk(OGF_S_MOTION_REFS);
    model.w_stringZ("test_motions");
    model.close_chunk();
    const auto rest_cycle = [&](LPCSTR name)
    {
        IReader reader(model.pointer(), static_cast<int>(model.size()));
        IRenderVisual* visual = renderer.render.model_Create(name, &reader);
        IKinematicsAnimated* animated = visual ? visual->dcast_PKinematicsAnimated() : nullptr;
        return animated ? animated->ID_Cycle_Safe("rest") : MotionID();
    };
    require(rest_cycle("actors\\first").valid(), "the first model did not read its motions");
    // Only the loaded motions are left. The engine stops if it cannot open a file.
    require(fs::remove("meshes/test_motions.omf"), "the motion file does not exist");
    require(rest_cycle("actors\\second").valid(), "a model read the loaded motions again");
}

void write_file(const fs::path& path, CMemoryWriter& content)
{
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary)
        .write(reinterpret_cast<const char*>(content.pointer()), content.size());
}

void wait_for_prepared(R5RenderInterface& render, LPCSTR name)
{
    for (int attempt = 0; attempt != 2000 && !render.has_prepared_model(name); ++attempt)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    require(render.has_prepared_model(name), "nobody prepared the model");
}

void an_expected_model_needs_no_file_later()
{
    Renderer renderer;
    IRenderVisual* const loaded = renderer.render.model_Create("actors\\loaded", nullptr);
    renderer.render.models_Expect("Actors\\Expected.ogf");
    renderer.render.models_Expect("actors\\expected");
    renderer.render.models_Expect("actors\\missing");
    renderer.render.models_Expect("");
    wait_for_prepared(renderer.render, "actors\\expected");
    // The engine stops if it cannot open a file that it knows.
    require(fs::remove("meshes/actors/expected.ogf"), "the model file does not exist");
    require(fs::remove("meshes/expected_motions.omf"), "the motion file does not exist");
    IRenderVisual* const expected = renderer.render.model_Create("actors\\expected", nullptr);
    require(loaded && expected, "a model was not created");
    require(!renderer.render.has_prepared_model("actors\\expected"),
        "consumed model bytes were not freed");
    IKinematicsAnimated* const animated = expected->dcast_PKinematicsAnimated();
    require(animated && animated->ID_Cycle_Safe("rest").valid(), "the prepared model has no motions");
    require(animated->LL_PartID("body") == loaded->dcast_PKinematicsAnimated()->LL_PartID("body"),
        "the prepared model has other parts");
    IKinematics* const first = loaded->dcast_PKinematics();
    IKinematics* const second = expected->dcast_PKinematics();
    require(first->LL_BoneCount() == second->LL_BoneCount(), "the prepared model has other bones");
    for (u16 bone = 0; bone != first->LL_BoneCount(); ++bone)
    {
        require(first->LL_GetTransform(bone).c.similar(second->LL_GetTransform(bone).c),
            "a bone of the prepared model is elsewhere");
    }
    require(renderer.render.model_Create("actors\\expected", nullptr), "the prepared model was not kept");
}

// The folder of the level changes with the level.
void a_model_of_the_level_is_not_prepared()
{
    Renderer renderer;
    renderer.render.models_Expect("actors\\both");
    renderer.render.models_Expect("actors\\after");
    wait_for_prepared(renderer.render, "actors\\after");
    require(!renderer.render.has_prepared_model("actors\\both"),
        "a model of the level was prepared");
    IRenderVisual* const visual = renderer.render.model_Create("actors\\both", nullptr);
    require(visual && !visual->dcast_PKinematicsAnimated(), "the model of the level was not used");
}

void non_skeletal_and_broken_models_are_ignored_safely()
{
    Renderer renderer;
    renderer.render.models_Expect("props\\static_box");
    renderer.render.models_Expect("actors\\broken_mod");
    renderer.render.models_Expect("actors\\after");
    wait_for_prepared(renderer.render, "actors\\after");
    require(!renderer.render.has_prepared_model("props\\static_box"),
        "a non-skeletal model was kept in the prepared cache");
}

void level_unload_and_reset_clear_prepared_models()
{
    Renderer renderer;
    renderer.render.models_Expect("actors\\after");
    wait_for_prepared(renderer.render, "actors\\after");
    renderer.render.level_Unload();
    require(!renderer.render.has_prepared_model("actors\\after"),
        "level_Unload did not clear prepared models");

    renderer.render.models_Expect("actors\\after");
    wait_for_prepared(renderer.render, "actors\\after");
    renderer.render.reset_begin();
    require(!renderer.render.has_prepared_model("actors\\after"),
        "reset_begin did not clear prepared models");
}

void leaving_the_level_forgets_expected_models()
{
    Renderer renderer;
    for (int level = 0; level != 50; ++level)
    {
        renderer.render.models_Expect("actors\\loaded");
        renderer.render.models_Clear(FALSE);
    }
    require(renderer.render.model_Create("actors\\loaded", nullptr), "a forgotten model was not loaded");
}
} // namespace r5_model_lifetime_tests

int R5ModelLifetimeTests(int, char**)
{
    using namespace r5_model_lifetime_tests;

    const fs::path root = fs::temp_directory_path() /
        ("R5 models " + std::to_string(std::chrono::system_clock::now().time_since_epoch().count()));
    fs::create_directories(root / "meshes");
    fs::create_directories(root / "textures");
    fs::current_path(root);
    std::ofstream("fsgame.ltx", std::ios::binary) <<
        "$app_data_root$ = true| false| $fs_root$| appdata\\\n"
        "$logs$ = true| false| $fs_root$| logs\\\n"
        "$level$ = true| true| $fs_root$| level\\\n"
        "$game_config$ = true| false| $fs_root$| configs\\\n"
        "$game_textures$ = true| true| $fs_root$| textures\\\n"
        "$game_meshes$ = true| true| $fs_root$| meshes\\\n";
    CMemoryWriter motions;
    write_motions(motions, "rest");
    std::ofstream("meshes/test_motions.omf", std::ios::binary)
        .write(reinterpret_cast<const char*>(motions.pointer()), motions.size());

    write_file("meshes/expected_motions.omf", motions);
    write_file("meshes/after_motions.omf", motions);
    const auto write_animated_model = [](const fs::path& path, LPCSTR motion_file)
    {
        CMemoryWriter model;
        write_model(model, MT_SKELETON_ANIM);
        const std::vector<vertBoned1W> triangle(3, surface_vertex<vertBoned1W>());
        model.open_chunk(OGF_CHILDREN);
        write_surface(model, 0, 1, triangle, {0, 1, 2});
        model.close_chunk();
        model.open_chunk(OGF_S_MOTION_REFS);
        model.w_stringZ(motion_file);
        model.close_chunk();
        write_file(path, model);
    };
    write_animated_model("meshes/actors/loaded.ogf", "test_motions");
    write_animated_model("meshes/actors/expected.ogf", "expected_motions");
    write_animated_model("meshes/actors/after.ogf", "after_motions");
    write_animated_model("meshes/actors/both.ogf", "test_motions");
    CMemoryWriter level_model;
    write_model(level_model);
    write_file("level/actors/both.ogf", level_model);

    // Non-skeletal model (MT_NORMAL) and a malformed mod model with broken nested
    // #include + invalid .omf must never crash or linger in the prepared cache.
    CMemoryWriter static_model;
    const ogf_header static_header = model_header(MT_NORMAL);
    static_model.open_chunk(OGF_HEADER);
    static_model.w(&static_header, sizeof(static_header));
    static_model.close_chunk();
    write_file("meshes/props/static_box.ogf", static_model);

    fs::create_directories("configs");
    std::ofstream("configs/broken_outer.ltx", std::ios::binary) << "#include \"missing_nested.ltx\"\n";
    std::ofstream("meshes/bad_motions.omf", std::ios::binary) << "BAD!";
    CMemoryWriter broken_model;
    write_model(broken_model, MT_SKELETON_ANIM);
    broken_model.open_chunk(OGF_S_USERDATA);
    broken_model.w_stringZ("#include \"broken_outer.ltx\"\n");
    broken_model.close_chunk();
    broken_model.open_chunk(OGF_S_MOTION_REFS);
    broken_model.w_stringZ("bad_motions");
    broken_model.close_chunk();
    write_file("meshes/actors/broken_mod.ogf", broken_model);

    Core._initialize("r5_model_lifetime", nullptr, TRUE, "fsgame.ltx");
    a_physics_shell_may_outlive_its_model();
    a_reused_model_is_like_new();
    clearing_the_pool_spares_live_models();
    models_deleted_during_rendering_wait_for_the_frame();
    unusual_weights_are_used_as_in_r4();
    damaged_parts_do_not_cost_the_model();
    a_model_that_cannot_be_loaded_gets_a_replacement();
    an_expected_model_needs_no_file_later();
    a_model_of_the_level_is_not_prepared();
    non_skeletal_and_broken_models_are_ignored_safely();
    level_unload_and_reset_clear_prepared_models();
    leaving_the_level_forgets_expected_models();
    models_share_a_motion_file();

    fs::current_path("/");
    std::error_code still_open; // Windows keeps the open log
    fs::remove_all(root, still_open);
    std::puts("r5 model lifetime: ok");
    std::fflush(stdout);
    // The engine globals are not made to be destroyed without a full shutdown.
    std::_Exit(EXIT_SUCCESS);
}
