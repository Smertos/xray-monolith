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

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>

extern ENGINE_API BOOL g_bRendering;

namespace r5_model_lifetime_tests
{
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

ogf_header model_header(u8 type)
{
    ogf_header header = {};
    header.format_version = xrOGF_FormatVersion;
    header.type = type;
    header.bb.min.set(-1.f, -1.f, -1.f);
    header.bb.max.set(1.f, 1.f, 1.f);
    header.bs.c.set(0.f, 0.f, 0.f);
    header.bs.r = 2.f;
    return header;
}

template <typename Vertex>
void write_surface(CMemoryWriter& model, u32 index, u32 format,
    const std::vector<Vertex>& vertices, const std::vector<u16>& indices)
{
    model.open_chunk(index);
    const ogf_header header = model_header(MT_SKELETON_GEOMDEF_ST);
    model.open_chunk(OGF_HEADER);
    model.w(&header, sizeof(header));
    model.close_chunk();
    model.open_chunk(OGF_TEXTURE);
    model.w_stringZ("test\\test");
    model.w_stringZ("models\\model");
    model.close_chunk();
    model.open_chunk(OGF_VERTICES);
    model.w_u32(format);
    model.w_u32(static_cast<u32>(vertices.size()));
    model.w(vertices.data(), static_cast<u32>(vertices.size() * sizeof(Vertex)));
    model.close_chunk();
    model.open_chunk(OGF_INDICES);
    model.w_u32(static_cast<u32>(indices.size()));
    model.w(indices.data(), static_cast<u32>(indices.size() * sizeof(u16)));
    model.close_chunk();
    model.close_chunk();
}

// A weapon-like model: a root bone with one child and no surfaces.
void write_model(CMemoryWriter& model)
{
    const ogf_header header = model_header(MT_SKELETON_RIGID);
    model.open_chunk(OGF_HEADER);
    model.w(&header, sizeof(header));
    model.close_chunk();

    Fobb box = {};
    model.open_chunk(OGF_S_BONE_NAMES);
    model.w_u32(2);
    model.w_stringZ("root");
    model.w_stringZ("");
    model.w(&box, sizeof(box));
    model.w_stringZ("barrel");
    model.w_stringZ("root");
    model.w(&box, sizeof(box));
    model.close_chunk();

    const SBoneShape shape;
    const SJointLimit limits[3] = {};
    const Fvector zero = {0.f, 0.f, 0.f};
    model.open_chunk(OGF_S_IKDATA);
    for (int bone = 0; bone != 2; ++bone)
    {
        model.w_u32(1);
        model.w_stringZ("default_object");
        model.w(&shape, sizeof(shape));
        model.w_u32(jtRigid);
        model.w(limits, sizeof(limits));
        model.w_float(1.f); // spring
        model.w_float(1.f); // damping
        model.w_u32(0); // flags
        model.w_float(0.f); // break force
        model.w_float(0.f); // break torque
        model.w_float(0.f); // friction
        model.w_fvector3(zero); // rotation
        model.w_fvector3(zero); // translation
        model.w_float(1.f); // mass
        model.w_fvector3(zero); // center of mass
    }
    model.close_chunk();
}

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
    const auto stored = [](float weight)
    { return std::floor(std::clamp(weight, 0.f, 1.f) * 255.f + .5f) / 255.f; };
    const float second_bone[4][3] = {{0.f, 1.f, 0.f}, {stored(.3f), 1.f, 0.f},
        {stored(.4f), 1.f - stored(.8f) - stored(.21f), 0.f},
        {1.f - stored(.5f) - stored(.3f) - stored(.21f), 1.f, 0.f}};
    for (std::size_t surface = 0; surface != 4; ++surface)
    {
        std::vector<xray::render::r5::VertexDeferredModel> vertices;
        std::vector<std::uint32_t> indices;
        require(skeleton->skin_surface_geometry(
                    skeleton->source_geometry()[surface], vertices, indices) &&
                vertices.size() == 3 && indices.size() == 3,
            "a surface was not skinned");
        for (std::size_t vertex = 0; vertex != 3; ++vertex)
        {
            require(std::abs(vertices[vertex].position[0] -
                        (1.f + 10.f * second_bone[surface][vertex])) < 1e-4f &&
                    std::abs(vertices[vertex].position[1] - 2.f) < 1e-4f,
                "the weights differ from R4");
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
    std::vector<xray::render::r5::VertexDeferredModel> skinned;
    std::vector<std::uint32_t> indices;
    require(skeleton->skin_surface_geometry(skeleton->source_geometry()[0], skinned, indices) &&
            indices == std::vector<std::uint32_t>({0, 0, 0, 0, 0, 0, 2, 1, 0, 0, 0}),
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
} // namespace r5_model_lifetime_tests

int R5ModelLifetimeTests(int, char**)
{
    using namespace r5_model_lifetime_tests;

    Core._initialize("r5_model_lifetime", nullptr, FALSE);
    a_physics_shell_may_outlive_its_model();
    a_reused_model_is_like_new();
    clearing_the_pool_spares_live_models();
    models_deleted_during_rendering_wait_for_the_frame();
    unusual_weights_are_used_as_in_r4();
    damaged_parts_do_not_cost_the_model();
    a_model_that_cannot_be_loaded_gets_a_replacement();
    std::puts("r5 model lifetime: ok");
    std::fflush(stdout);
    // The engine globals are not made to be destroyed without a full shutdown.
    std::_Exit(EXIT_SUCCESS);
}
