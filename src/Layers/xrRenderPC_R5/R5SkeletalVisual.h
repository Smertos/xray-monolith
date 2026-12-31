#pragma once

#include "R5GameplayScene.h"
#include "R5RenderVisual.h"
#include "R5Wallmarks.h"

#include "../../Include/xrRender/Kinematics.h"
#include "../../Include/xrRender/KinematicsAnimated.h"
#include "../../xrEngine/Fmesh.h"
#include "../../xrEngine/bone.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <variant>
#include <vector>

class CInifile;
class IReader;

namespace xray::render::r5
{
struct SkeletalGeometry1W
{
    std::vector<vertBoned1W> vertices;
    std::vector<u16> indices;
};

struct SkeletalGeometry2W
{
    std::vector<vertBoned2W> vertices;
    std::vector<u16> indices;
};

struct SkeletalGeometry3W
{
    std::vector<vertBoned3W> vertices;
    std::vector<u16> indices;
};

struct SkeletalGeometry4W
{
    std::vector<vertBoned4W> vertices;
    std::vector<u16> indices;
};

// A vertex of the source geometry, so that the mark follows the animation.
struct SkeletalWallmarkVertex
{
    std::size_t surface = 0;
    u16 vertex = 0;
    std::array<float, 2> uv = {};
};

using SkeletalSourceGeometry =
    std::variant<SkeletalGeometry1W, SkeletalGeometry2W, SkeletalGeometry3W, SkeletalGeometry4W>;

// The vertices of a surface on the GPU, as long as a model uses them.
class SkinnedMesh
{
public:
    // Tries only once. The handle is invalid when that failed.
    SkinnedMesh(R5RenderInterface& owner, MeshHandle handle) noexcept
        : owner_(owner), handle_(handle)
    {
    }
    ~SkinnedMesh();
    SkinnedMesh(const SkinnedMesh&) = delete;
    SkinnedMesh& operator=(const SkinnedMesh&) = delete;
    MeshHandle handle() const noexcept { return handle_; }

private:
    R5RenderInterface& owner_;
    const MeshHandle handle_;
};

// Contains all vertices that a bone moves, before it moves them.
struct SkinnedBoneBounds
{
    u16 bone = 0;
    Fsphere sphere;
};

struct SkeletalSourceGeometryRecord
{
    u32 visual_type = MT_SKELETON_RIGID;
    shared_str shader;
    shared_str texture;
    SkeletalSourceGeometry geometry;
    std::vector<std::uint32_t> indices32;
    std::vector<SkinnedBoneBounds> bounds;
    // The largest sum of absolute weights. It is above 1 if the last one is negative.
    float weight_reach = 1.f;
    // No vertex is farther from the origin of the model, times weight_reach.
    float reach = 0.f;
    mutable std::shared_ptr<const SkinnedMesh> mesh;
    mutable std::shared_ptr<const SampledOpaqueMaterialRecord> cached_material;
};

std::vector<R5GpuSkinnedVertex> pack_skinned_vertices(const SkeletalSourceGeometryRecord& source);
} // namespace xray::render::r5

class R5SkeletalVisual : public R5RenderVisual, public IKinematics
{
  public:
    static std::unique_ptr<R5SkeletalVisual> Load(
        R5RenderInterface& owner, xray::render::r5::GeometryOwnerToken owner_token, LPCSTR name,
        IReader& reader, u32 type, const xray::render::r5::GeometryBounds& bounds) noexcept;
    static std::unique_ptr<R5SkeletalVisual> Clone(R5RenderInterface& owner,
        xray::render::r5::GeometryOwnerToken owner_token,
        const R5SkeletalVisual& source) noexcept;

    ~R5SkeletalVisual() override;

    R5SkeletalVisual(const R5SkeletalVisual&) = delete;
    R5SkeletalVisual& operator=(const R5SkeletalVisual&) = delete;

    void Bone_Calculate(CBoneData* bone, Fmatrix* parent) override;
    void Bone_GetAnimPos(Fmatrix& position, u16 id, u8 channel_mask,
        bool ignore_callbacks) override;
    bool PickBone(const Fmatrix& parent_xform, pick_result& result, float distance,
        const Fvector& start, const Fvector& direction, u16 bone_id) override;
    void EnumBoneVertices(SEnumVerticesCallback& callback, u16 bone_id) override;

    u16 _BCL LL_BoneID(LPCSTR name) override;
    u16 _BCL LL_BoneID(const shared_str& name) override;
    LPCSTR _BCL LL_BoneName_dbg(u16 id) override;
    CInifile* _BCL LL_UserData() override;
    accel* LL_Bones() override;
    CBoneInstance& _BCL LL_GetBoneInstance(u16 bone_id) override;
    CBoneData& _BCL LL_GetData(u16 bone_id) override;
    const IBoneData& _BCL GetBoneData(u16 bone_id) const override;
    u16 _BCL LL_BoneCount() const override;
    u16 LL_VisibleBoneCount() override;
    Fmatrix& _BCL LL_GetTransform(u16 bone_id) override;
    const Fmatrix& _BCL LL_GetTransform(u16 bone_id) const override;
    Fmatrix& LL_GetTransform_R(u16 bone_id) override;
    Fobb& LL_GetBox(u16 bone_id) override;
    const Fbox& _BCL GetBox() const override;
    void LL_GetBindTransform(xr_vector<Fmatrix>& matrices) override;
    int LL_GetBoneGroups(xr_vector<xr_vector<u16>>& groups) override;
    u16 _BCL LL_GetBoneRoot() override;
    void LL_SetBoneRoot(u16 bone_id) override;
    BOOL _BCL LL_GetBoneVisible(u16 bone_id) override;
    void LL_SetBoneVisible(u16 bone_id, BOOL visible, BOOL recursive) override;
    u64 _BCL LL_GetBonesVisible() override;
    void LL_SetBonesVisible(u64 mask) override;
    IRenderVisual* GetVisualByBone(u16 bone_id) override;
    IRenderVisual* GetVisualByBone(LPCSTR bone_name) override;
    void CalculateBones(BOOL force_exact = FALSE) override;
    void CalculateBones_Invalidate() override;
    void Callback(UpdateCallback callback, void* parameter) override;
    void SetUpdateCallback(UpdateCallback callback) override;
    void SetUpdateCallbackParam(void* parameter) override;
    bool NeedUCalc() override;
    UpdateCallback GetUpdateCallback() override;
    void* GetUpdateCallbackParam() override;
    IRenderVisual* _BCL dcast_RenderVisual() override;
    IKinematics* _BCL dcast_PKinematics() override;
    IKinematicsAnimated* dcast_PKinematicsAnimated() override;
#ifdef DEBUG
    void DebugRender(Fmatrix& transform) override;
    shared_str _BCL getDebugName() override;
#endif

    void OnCalculateBones();
#ifdef DEBUG
    std::pair<LPCSTR, LPCSTR> LL_MotionDefName_dbg(MotionID id);
    void LL_DumpBlends_dbg();
#endif
    u32 LL_PartBlendsCount(u32 bone_part_id);
    CBlend* LL_PartBlend(u32 bone_part_id, u32 index);
    void LL_IterateBlends(IterateBlendsCallback& callback);
    u16 LL_MotionsSlotCount();
    const shared_motions& LL_MotionsSlot(u16 index);
    CMotionDef* LL_GetMotionDef(MotionID id);
    CMotion* LL_GetRootMotion(MotionID id);
    CMotion* LL_GetMotion(MotionID id, u16 bone_id);
    void LL_BuldBoneMatrixDequatize(const CBoneData* bone, u8 channel_mask, SKeyTable& keys);
    void LL_BoneMatrixBuild(u16 bone_id, CBoneInstance& instance, const Fmatrix* parent,
        const SKeyTable& keys);
    IBlendDestroyCallback* GetBlendDestroyCallback();
    void SetBlendDestroyCallback(IBlendDestroyCallback* callback);
    void SetUpdateTracksCalback(IUpdateTracksCallback* callback);
    IUpdateTracksCallback* GetUpdateTracksCalback();
    MotionID LL_MotionID(LPCSTR name);
    u16 LL_PartID(LPCSTR name);
    CBlend* LL_PlayCycle(u16 partition, MotionID motion, BOOL mixing, float blend_accrue,
        float blend_falloff, float speed, BOOL no_loop, PlayCallback callback,
        LPVOID callback_parameter, u8 channel = 0);
    CBlend* LL_PlayCycle(u16 partition, MotionID motion, BOOL mix_in, PlayCallback callback,
        LPVOID callback_parameter, u8 channel = 0);
    void LL_CloseCycle(u16 partition, u8 channel_mask = (1 << 0));
    void LL_SetChannelFactor(u16 channel, float factor);
    void UpdateTracks();
    void LL_UpdateTracks(float dt, bool force, bool leave_blends);
    MotionID ID_Cycle(LPCSTR name);
    MotionID ID_Cycle_Safe(LPCSTR name);
    MotionID ID_Cycle(shared_str name);
    MotionID ID_Cycle_Safe(shared_str name);
    CBlend* PlayCycle(LPCSTR name, BOOL mix_in = TRUE, PlayCallback callback = nullptr,
        LPVOID callback_parameter = nullptr, u8 channel = 0);
    CBlend* PlayCycle(MotionID motion, BOOL mix_in = TRUE, PlayCallback callback = nullptr,
        LPVOID callback_parameter = nullptr, u8 channel = 0);
    CBlend* PlayCycle(u16 partition, MotionID motion, BOOL mix_in = TRUE,
        PlayCallback callback = nullptr, LPVOID callback_parameter = nullptr,
        u8 channel = 0, float speed = 0);
    MotionID ID_FX(LPCSTR name);
    MotionID ID_FX_Safe(LPCSTR name);
    CBlend* PlayFX(LPCSTR name, float power_scale);
    CBlend* PlayFX(MotionID motion, float power_scale);
    const CPartition& partitions() const;
    float get_animation_length(MotionID motion);

    // Reads which bones belong to which part of the body. Only on the main thread,
    // because all models with the same motions share the result.
    void load_partition();
    const std::vector<xray::render::r5::SkeletalSourceGeometryRecord>& source_geometry()
        const noexcept;
    const shared_str& model_identity() const noexcept;
    bool has_skeleton() const noexcept;
    bool surface_has_visible_bones(
        const xray::render::r5::SkeletalSourceGeometryRecord& source) const noexcept;
    // Appends the matrices of all bones. False if one of them has no valid number.
    bool append_bones(std::vector<xray::render::r5::R5GpuSkinMatrix>& bones) const;
    // Contains the surface in its current pose, in model space.
    Fsphere surface_bounds(const xray::render::r5::SkeletalSourceGeometryRecord& source)
        const noexcept;

    // Projects a wallmark onto the surface that a world-space ray hits.
    void add_wallmark(const Fmatrix& transform, const Fvector& start, const Fvector& direction,
        const shared_str& texture, float size, float lifetime);
    // Appends the current pose of all living wallmarks in world space.
    void collect_wallmarks(const Fmatrix& transform,
        std::vector<xray::render::r5::R5WallmarkBatch<shared_str>>& batches);

  protected:
    void restore_spawn_state() override;

  private:
    struct MotionsSlot
    {
        shared_motions motions;
        BoneMotionsVec bone_motions;
    };

    friend class R5AnimatedSkeletalVisual;

    R5SkeletalVisual(R5RenderInterface& owner, xray::render::r5::GeometryOwnerToken owner_token,
        u32 type, const xray::render::r5::GeometryBounds& bounds) noexcept;

    // Puts bones, blends and callbacks into the state of a newly created model.
    void reset_skeleton();
    bool load(LPCSTR name, IReader& reader);
    bool load_bones(IReader& reader);
    bool load_geometry(IReader& reader);
    bool load_geometry_record(IReader& reader,
        xray::render::r5::SkeletalSourceGeometryRecord& record);
    bool load_motions(LPCSTR name, IReader& reader);
    void build_bone_matrix(const CBoneData& bone, CBoneInstance& instance, const Fmatrix& parent,
        u8 channel_mask);
    bool collect_keys(u16 bone, u8 channel_mask, SKeyTable& keys);
    void calculate_bone_chain(const CBoneData& bone, CBoneInstance& instance, u8 channel_mask,
        bool ignore_callbacks);
    void attach_blend(CBoneData& bone, CBlend* blend);
    void detach_blend(CBoneData& bone, CBlend* blend);
    CBlend* create_blend();
    void destroy_blend(CBlend& blend);
    MotionID find_motion(LPCSTR name, bool cycle) const;
    bool valid_motion(MotionID id) const noexcept;

    std::shared_ptr<std::vector<std::unique_ptr<CBoneData>>> bone_storage_ =
        std::make_shared<std::vector<std::unique_ptr<CBoneData>>>();
    vecBones bones_;
    std::vector<CBoneInstance> bone_instances_;
    accel bone_map_;
    std::vector<std::vector<CBlend*>> bone_blends_;
    std::vector<MotionsSlot> motions_;
    CPartition* partition_ = nullptr;
    std::array<CBlend, MAX_BLENDED_POOL> blend_pool_ = {};
    std::array<BlendSVec, MAX_PARTS> blend_cycles_;
    BlendSVec blend_fx_;
    std::array<float, MAX_CHANNELS> channel_factors_ = {1.f, 1.f, 1.f, 1.f};
    std::shared_ptr<std::vector<xray::render::r5::SkeletalSourceGeometryRecord>> source_geometry_ =
        std::make_shared<std::vector<xray::render::r5::SkeletalSourceGeometryRecord>>();
    std::shared_ptr<CInifile> user_data_;
    UpdateCallback update_callback_ = nullptr;
    void* update_callback_parameter_ = nullptr;
    IBlendDestroyCallback* blend_destroy_callback_ = nullptr;
    IUpdateTracksCallback* update_tracks_callback_ = nullptr;
    u64 visible_bones_ = 0;
    u16 root_bone_ = BI_NONE;
    u32 last_update_time_ = 0;
    u32 last_bone_calculation_time_ = u32(-1);
    bool bones_valid_ = false;
    bool bones_dirty_ = true;
    bool calculating_ = false;
    bool has_skeleton_ = false;
    shared_str model_name_;
    xray::render::r5::R5WallmarkStore<shared_str, xray::render::r5::SkeletalWallmarkVertex>
        wallmarks_{64, 6144};
};

class R5AnimatedSkeletalVisual final : public R5SkeletalVisual, public IKinematicsAnimated
{
  public:
    R5AnimatedSkeletalVisual(R5RenderInterface& owner,
        xray::render::r5::GeometryOwnerToken owner_token, u32 type,
        const xray::render::r5::GeometryBounds& bounds) noexcept
        : R5SkeletalVisual(owner, owner_token, type, bounds)
    {
    }

    void OnCalculateBones() override
    {
        R5SkeletalVisual::OnCalculateBones();
    }
#ifdef DEBUG
    std::pair<LPCSTR, LPCSTR> LL_MotionDefName_dbg(MotionID id) override
    {
        return R5SkeletalVisual::LL_MotionDefName_dbg(id);
    }
    void LL_DumpBlends_dbg() override
    {
        R5SkeletalVisual::LL_DumpBlends_dbg();
    }
#endif
    u32 LL_PartBlendsCount(u32 part) override
    {
        return R5SkeletalVisual::LL_PartBlendsCount(part);
    }
    CBlend* LL_PartBlend(u32 part, u32 index) override
    {
        return R5SkeletalVisual::LL_PartBlend(part, index);
    }
    void LL_IterateBlends(IterateBlendsCallback& callback) override
    {
        R5SkeletalVisual::LL_IterateBlends(callback);
    }
    u16 LL_MotionsSlotCount() override
    {
        return R5SkeletalVisual::LL_MotionsSlotCount();
    }
    const shared_motions& LL_MotionsSlot(u16 index) override
    {
        return R5SkeletalVisual::LL_MotionsSlot(index);
    }
    CMotionDef* LL_GetMotionDef(MotionID id) override
    {
        return R5SkeletalVisual::LL_GetMotionDef(id);
    }
    CMotion* LL_GetRootMotion(MotionID id) override
    {
        return R5SkeletalVisual::LL_GetRootMotion(id);
    }
    CMotion* LL_GetMotion(MotionID id, u16 bone_id) override
    {
        return R5SkeletalVisual::LL_GetMotion(id, bone_id);
    }
    void LL_BuldBoneMatrixDequatize(const CBoneData* bone, u8 channel_mask,
        SKeyTable& keys) override
    {
        R5SkeletalVisual::LL_BuldBoneMatrixDequatize(bone, channel_mask, keys);
    }
    void LL_BoneMatrixBuild(u16 bone_id, CBoneInstance& instance, const Fmatrix* parent,
        const SKeyTable& keys) override
    {
        R5SkeletalVisual::LL_BoneMatrixBuild(bone_id, instance, parent, keys);
    }
    IBlendDestroyCallback* GetBlendDestroyCallback() override
    {
        return R5SkeletalVisual::GetBlendDestroyCallback();
    }
    void SetBlendDestroyCallback(IBlendDestroyCallback* callback) override
    {
        R5SkeletalVisual::SetBlendDestroyCallback(callback);
    }
    void SetUpdateTracksCalback(IUpdateTracksCallback* callback) override
    {
        R5SkeletalVisual::SetUpdateTracksCalback(callback);
    }
    IUpdateTracksCallback* GetUpdateTracksCalback() override
    {
        return R5SkeletalVisual::GetUpdateTracksCalback();
    }
    MotionID LL_MotionID(LPCSTR name) override
    {
        return R5SkeletalVisual::LL_MotionID(name);
    }
    u16 LL_PartID(LPCSTR name) override
    {
        return R5SkeletalVisual::LL_PartID(name);
    }
    CBlend* LL_PlayCycle(u16 partition, MotionID motion, BOOL mixing, float accrue, float falloff,
        float speed, BOOL no_loop, PlayCallback callback, LPVOID parameter,
        u8 channel = 0) override
    {
        return R5SkeletalVisual::LL_PlayCycle(partition, motion, mixing, accrue, falloff, speed,
            no_loop, callback, parameter, channel);
    }
    CBlend* LL_PlayCycle(u16 partition, MotionID motion, BOOL mix_in, PlayCallback callback,
        LPVOID parameter, u8 channel = 0) override
    {
        return R5SkeletalVisual::LL_PlayCycle(partition, motion, mix_in, callback, parameter,
            channel);
    }
    void LL_CloseCycle(u16 partition, u8 channel_mask = (1 << 0)) override
    {
        R5SkeletalVisual::LL_CloseCycle(partition, channel_mask);
    }
    void LL_SetChannelFactor(u16 channel, float factor) override
    {
        R5SkeletalVisual::LL_SetChannelFactor(channel, factor);
    }
    void UpdateTracks() override
    {
        R5SkeletalVisual::UpdateTracks();
    }
    void LL_UpdateTracks(float dt, bool force, bool leave_blends) override
    {
        R5SkeletalVisual::LL_UpdateTracks(dt, force, leave_blends);
    }
    MotionID ID_Cycle(LPCSTR name) override
    {
        return R5SkeletalVisual::ID_Cycle(name);
    }
    MotionID ID_Cycle_Safe(LPCSTR name) override
    {
        return R5SkeletalVisual::ID_Cycle_Safe(name);
    }
    MotionID ID_Cycle(shared_str name) override
    {
        return R5SkeletalVisual::ID_Cycle(name);
    }
    MotionID ID_Cycle_Safe(shared_str name) override
    {
        return R5SkeletalVisual::ID_Cycle_Safe(name);
    }
    CBlend* PlayCycle(LPCSTR name, BOOL mix_in = TRUE, PlayCallback callback = nullptr,
        LPVOID parameter = nullptr, u8 channel = 0) override
    {
        return R5SkeletalVisual::PlayCycle(name, mix_in, callback, parameter, channel);
    }
    CBlend* PlayCycle(MotionID motion, BOOL mix_in = TRUE, PlayCallback callback = nullptr,
        LPVOID parameter = nullptr, u8 channel = 0) override
    {
        return R5SkeletalVisual::PlayCycle(motion, mix_in, callback, parameter, channel);
    }
    CBlend* PlayCycle(u16 partition, MotionID motion, BOOL mix_in = TRUE,
        PlayCallback callback = nullptr, LPVOID parameter = nullptr, u8 channel = 0,
        float speed = 0) override
    {
        return R5SkeletalVisual::PlayCycle(partition, motion, mix_in, callback, parameter, channel,
            speed);
    }
    MotionID ID_FX(LPCSTR name) override
    {
        return R5SkeletalVisual::ID_FX(name);
    }
    MotionID ID_FX_Safe(LPCSTR name) override
    {
        return R5SkeletalVisual::ID_FX_Safe(name);
    }
    CBlend* PlayFX(LPCSTR name, float power_scale) override
    {
        return R5SkeletalVisual::PlayFX(name, power_scale);
    }
    CBlend* PlayFX(MotionID motion, float power_scale) override
    {
        return R5SkeletalVisual::PlayFX(motion, power_scale);
    }
    const CPartition& partitions() const override
    {
        return R5SkeletalVisual::partitions();
    }
    IRenderVisual* _BCL dcast_RenderVisual() override
    {
        return R5SkeletalVisual::dcast_RenderVisual();
    }
    IKinematics* _BCL dcast_PKinematics() override
    {
        return R5SkeletalVisual::dcast_PKinematics();
    }
    IKinematicsAnimated* dcast_PKinematicsAnimated() override
    {
        return this;
    }
    float get_animation_length(MotionID motion) override
    {
        return R5SkeletalVisual::get_animation_length(motion);
    }
};
