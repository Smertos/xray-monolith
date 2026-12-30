// Compares the bones of an animated R5 model, bit by bit, with those of the plain
// algorithm of R4. Characters, hits, sight, weapons and scripts read these bones.
#include "StdAfx.h"

#include "../r5_model_lifetime/R5TestModel.h"

#include "../../Include/xrRender/Kinematics.h"
#include "../../Include/xrRender/KinematicsAnimated.h"
#include "../../Include/xrRender/RenderVisual.h"
#include "../../Include/xrRender/animation_blend.h"
#include "../../Layers/xrRender/Animation.h"
#include "../../Layers/xrRender/AnimationKeyCalculate.h"
#include "Platform/SdlPlatformRuntime.h"
#include "R5RenderDeviceRender.h"
#include "R5RenderInterface.h"
#include "motion.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <string>
#include <vector>

namespace r5_skeleton_tests
{
using r5_test_model::TestBone;
namespace fs = std::filesystem;

constexpr u16 BoneCount = 47; // as a character
constexpr u16 BonesWithMotions = 41;
constexpr int CycleCount = 8;
constexpr int KeyCount = 24;

std::mt19937 random_numbers(20261230);

int random_int(int first, int last)
{
    return std::uniform_int_distribution<int>(first, last)(random_numbers);
}

float random_float(float first, float last)
{
    return std::uniform_real_distribution<float>(first, last)(random_numbers);
}

Fvector random_vector(float limit)
{
    return {random_float(-limit, limit), random_float(-limit, limit), random_float(-limit, limit)};
}

void require(bool condition, const std::string& message)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s\n", message.c_str());
    std::fflush(stderr);
    std::_Exit(EXIT_FAILURE);
}

std::vector<TestBone> random_bones()
{
    std::vector<TestBone> bones = {{"bone0", ""}};
    for (int index = 1; index != BoneCount; ++index)
        bones.push_back({"bone" + std::to_string(index),
            "bone" + std::to_string(random_int(std::max(0, index - 6), index - 1)),
            random_vector(1.5f), random_vector(0.4f)});
    return bones;
}

CKeyQR random_rotation()
{
    Fquaternion value = {random_float(-1.f, 1.f), random_float(-1.f, 1.f),
        random_float(-1.f, 1.f), random_float(-1.f, 1.f)};
    value.normalize();
    return {s16(value.x * KEY_Quant), s16(value.y * KEY_Quant), s16(value.z * KEY_Quant),
        s16(value.w * KEY_Quant)};
}

// Cycles for the parts "legs" and "torso" and one effect, with each kind of keys.
void write_motions(CMemoryWriter& file)
{
    file.open_chunk(OGF_S_SMPARAMS);
    file.w_u16(xrOGF_SMParamsVersion);
    file.w_u16(2);
    for (u16 part = 0; part != 2; ++part)
    {
        file.w_stringZ(part ? "torso" : "legs");
        const u16 first = part ? 17 : 0;
        const u16 end = part ? BonesWithMotions : 17;
        file.w_u16(end - first);
        for (u32 bone = first; bone != end; ++bone)
        {
            file.w_stringZ(("bone" + std::to_string(bone)).c_str());
            file.w_u32(bone);
        }
    }
    file.w_u16(CycleCount + 1);
    for (int motion = 0; motion <= CycleCount; ++motion)
    {
        const bool effect = motion == CycleCount;
        file.w_stringZ(effect ? "effect" : ("cycle" + std::to_string(motion)).c_str());
        file.w_u32(effect ? esmFX : motion % 3 == 2 ? esmStopAtEnd : 0);
        file.w_u16(effect ? 3 : motion % 2); // bone or part
        file.w_u16(u16(motion));
        file.w_float(random_float(0.5f, 1.5f)); // speed
        file.w_float(1.f); // power
        file.w_float(4.f); // accrue
        file.w_float(2.f); // falloff
        file.w_u32(0); // marks
    }
    file.close_chunk();

    file.open_chunk(OGF_S_MOTIONS);
    file.open_chunk(0);
    file.w_u32(CycleCount + 1);
    file.close_chunk();
    u32 key_file = 1;
    for (int motion = 0; motion <= CycleCount; ++motion)
    {
        file.open_chunk(motion + 1);
        file.w_stringZ("motion");
        file.w_u32(KeyCount);
        for (int bone = 0; bone != BonesWithMotions; ++bone)
        {
            const u8 flags = u8(random_int(0, 7));
            file.w_u8(flags);
            if (!(flags & flRKeyAbsent))
                file.w_u32(key_file++);
            for (int key = 0; key != ((flags & flRKeyAbsent) ? 1 : KeyCount); ++key)
            {
                const CKeyQR rotation = random_rotation();
                file.w(&rotation, sizeof(rotation));
            }
            if (flags & flTKeyPresent)
            {
                file.w_u32(key_file++);
                for (int value = 0; value != 3 * KeyCount; ++value)
                {
                    if (flags & flTKey16IsBit)
                        file.w_s16(s16(random_int(-32767, 32767)));
                    else
                        file.w_s8(s8(random_int(-127, 127)));
                }
                file.w_fvector3(random_vector(0.001f)); // size of a step
            }
            file.w_fvector3(random_vector(0.3f));
        }
        file.close_chunk();
    }
    file.close_chunk();
}

// The model under test, and the animations that each of its bones should mix.
class Model
{
public:
    Model(IRenderVisual* visual)
        : kinematics_(visual->dcast_PKinematics()), animated_(visual->dcast_PKinematicsAnimated())
    {
        require(kinematics_ && animated_, "the model is not animated");
        require(kinematics_->LL_BoneCount() == BoneCount, "the model has other bones");
    }

    void play_something()
    {
        CBlend* blend = nullptr;
        if (random_int(0, 5) == 0)
        {
            blend = animated_->PlayFX(animated_->ID_FX("effect"), random_float(0.3f, 1.f));
            if (blend)
                attach_effect(blend, 3);
            return;
        }
        const u16 part = u16(random_int(0, 1));
        if (animated_->LL_PartBlendsCount(part) > 6)
            animated_->LL_CloseCycle(part, u8(random_int(0, 1) ? 0xff : 0xfe));
        const MotionID motion = animated_->ID_Cycle(
            ("cycle" + std::to_string(random_int(0, CycleCount - 1))).c_str());
        blend = animated_->PlayCycle(part, motion, random_int(0, 3) != 0, nullptr, nullptr,
            u8(std::max(0, random_int(-4, 3))));
        if (!blend)
            return;
        forget(blend);
        for (const u32 bone : animated_->partitions().part(part)->bones)
            attach(bone, blend);
    }

    void change_visibility()
    {
        // A hidden bone hides its children.
        kinematics_->LL_SetBoneVisible(u16(random_int(1, BoneCount - 1)), random_int(0, 2) != 0, TRUE);
    }

    void compare(const std::string& step)
    {
        kinematics_->CalculateBones(TRUE);
        remove_finished();
        compare_bone(0, Fidentity, step);

        // One bone with the bones that carry it, as sight and aiming ask for it.
        const u16 bone = u16(random_int(0, BoneCount - 1));
        const u8 channels = random_int(0, 1) ? u8(-1) : u8(random_int(1, 15));
        Fmatrix position;
        kinematics_->Bone_GetAnimPos(position, bone, channels, false);
        require_equal(position, chain(bone, channels), step + ", the chain to a bone");
    }

    u64 checksum = 14695981039346656037u;
    std::size_t mixed = 0;

private:
    struct Attached
    {
        CBlend* blend;
        bool effect;
    };

    void attach(u32 bone, CBlend* blend, bool effect = false)
    {
        std::vector<Attached>& blends = blends_[bone];
        require(blends.size() < MAX_BLENDED, "the test plays too much at once");
        blends.push_back({blend, effect});
    }

    // The new animation can have the memory of one that has just ended.
    void forget(const CBlend* blend)
    {
        remove_finished();
        std::erase(effects_, blend);
        for (std::vector<Attached>& blends : blends_)
            std::erase_if(blends, [&](const Attached& attached) { return attached.blend == blend; });
    }

    void attach_effect(CBlend* blend, u16 bone)
    {
        forget(blend);
        std::vector<u16> bones = {bone};
        while (!bones.empty())
        {
            const u16 next = bones.back();
            bones.pop_back();
            attach(next, blend, true);
            for (const CBoneData* child : kinematics_->LL_GetData(next).children)
                bones.push_back(child->GetSelfID());
        }
        effects_.push_back(blend);
    }

    void remove_finished()
    {
        std::vector<const CBlend*> cycles;
        for (u32 part = 0; part != MAX_PARTS; ++part)
            for (u32 index = 0; index != animated_->LL_PartBlendsCount(part); ++index)
                cycles.push_back(animated_->LL_PartBlend(part, index));
        std::erase_if(effects_, [&](const CBlend* effect)
            { return effect->blend_state() == CBlend::eFREE_SLOT ||
                std::ranges::find(cycles, effect) != cycles.end(); });
        for (std::vector<Attached>& blends : blends_)
            std::erase_if(blends, [&](const Attached& attached)
                { return std::ranges::find(attached.effect ? effects_ : cycles, attached.blend) ==
                    (attached.effect ? effects_ : cycles).end(); });
    }

    // The plain algorithm: each key of each animation, then the channels.
    Fmatrix local(u16 bone, u8 channels)
    {
        CKey keys[MAX_CHANNELS][MAX_BLENDED];
        const CBlend* blends[MAX_CHANNELS][MAX_BLENDED];
        int counts[MAX_CHANNELS] = {};
        bool moves = false;
        for (const Attached& attached : blends_[bone])
        {
            const CBlend& blend = *attached.blend;
            const CMotion* motion = animated_->LL_GetMotion(blend.motionID, bone);
            if (!motion)
                continue;
            moves = true;
            if (!(channels & (1 << blend.channel)))
                continue;
            int& count = counts[blend.channel];
            CKey& key = keys[blend.channel][count];
            Dequantize(key, blend, *motion);
            if (blend.channel >= 2)
            {
                CKey first;
                QR2Quat(motion->_keysR[0], first.Q);
                if (!motion->test_flag(flTKeyPresent))
                    first.T = motion->_initT;
                else if (motion->test_flag(flTKey16IsBit))
                    QT16_2T(motion->_keysT16[0], *motion, first.T);
                else
                    QT8_2T(motion->_keysT8[0], *motion, first.T);
                CKey difference;
                key_sub(difference, key, first);
                key = difference;
            }
            blends[blend.channel][count++] = &blend;
            ++mixed;
        }
        if (!moves)
            return kinematics_->LL_GetData(bone).bind_transform;

        CKey channel_keys[MAX_CHANNELS];
        animation::channel_def definitions[MAX_CHANNELS];
        int used = 0;
        for (u32 channel = 0; channel != MAX_CHANNELS; ++channel)
        {
            if (channel != 0 && counts[channel] == 0)
                continue;
            definitions[used].factor = 1.f;
            definitions[used].rule.intern_ = animation::lerp;
            definitions[used].rule.extern_ = channel < 2 ? animation::lerp : animation::add;
            process_single_channel(channel_keys[used], definitions[used], keys[channel],
                blends[channel], counts[channel]);
            ++used;
        }
        CKey mixture;
        MixChannels(mixture, channel_keys, definitions, used);
        Fmatrix result;
        result.mk_xform(mixture.Q, mixture.T);
        return result;
    }

    // A hidden bone is at the place of its parent, but keeps its old directions.
    Fmatrix place(u16 bone, const Fmatrix& parent, u8 channels, Fmatrix& hidden)
    {
        hidden.mul_43(parent, local(bone, channels));
        if (kinematics_->LL_GetBoneVisible(bone))
            return hidden;
        Fmatrix result = kinematics_->LL_GetBoneInstance(bone).mTransform;
        result.c = parent.c;
        return result;
    }

    Fmatrix chain(u16 bone, u8 channels)
    {
        const u16 parent = kinematics_->LL_GetData(bone).GetParentID();
        Fmatrix hidden;
        return place(bone, parent == BI_NONE ? Fidentity : chain(parent, channels), channels, hidden);
    }

    void compare_bone(u16 bone, const Fmatrix& parent, const std::string& step)
    {
        const CBoneInstance& instance = kinematics_->LL_GetBoneInstance(bone);
        Fmatrix hidden;
        const Fmatrix expected = place(bone, parent, u8(-1), hidden);
        const std::string name = step + ", bone " + std::to_string(bone);
        require_equal(instance.mTransform, expected, name);
        require_equal(instance.mTransformHidden, hidden, name + ", hidden");
        const CBoneData& data = kinematics_->LL_GetData(bone);
        require_equal(instance.mRenderTransform, Fmatrix().mul_43(expected, data.m2b_transform),
            name + ", for drawing");
        for (const CBoneData* child : data.children)
            compare_bone(child->GetSelfID(), expected, step);
    }

    void require_equal(const Fmatrix& actual, const Fmatrix& expected, const std::string& name)
    {
        unsigned char bytes[sizeof(Fmatrix)];
        std::memcpy(bytes, &actual, sizeof(bytes));
        for (const unsigned char byte : bytes)
            checksum = (checksum ^ byte) * 1099511628211u;
        require(std::memcmp(&actual, &expected, sizeof(Fmatrix)) == 0, name + " differs");
    }

    IKinematics* kinematics_;
    IKinematicsAnimated* animated_;
    std::vector<Attached> blends_[BoneCount];
    std::vector<const CBlend*> effects_;
};

IRenderVisual* create_model(R5RenderInterface& render, const std::vector<TestBone>& bones, LPCSTR name)
{
    CMemoryWriter model;
    r5_test_model::write_model(model, MT_SKELETON_ANIM, bones);
    model.open_chunk(OGF_S_MOTION_REFS);
    model.w_stringZ("test_motions");
    model.close_chunk();
    IReader reader(model.pointer(), static_cast<int>(model.size()));
    return render.model_Create(name, &reader);
}
} // namespace r5_skeleton_tests

int R5SkeletonTests(int, char**)
{
    using namespace r5_skeleton_tests;

    const fs::path root = fs::temp_directory_path() /
        ("R5 skeleton " + std::to_string(std::chrono::system_clock::now().time_since_epoch().count()));
    fs::create_directories(root / "meshes");
    fs::current_path(root);
    std::ofstream("fsgame.ltx", std::ios::binary) <<
        "$app_data_root$ = true| false| $fs_root$| appdata\\\n"
        "$logs$ = true| false| $fs_root$| logs\\\n"
        "$level$ = false| false| $fs_root$| level\\\n"
        "$game_config$ = true| false| $fs_root$| configs\\\n"
        "$game_meshes$ = true| true| $fs_root$| meshes\\\n";
    CMemoryWriter motions;
    write_motions(motions);
    std::ofstream("meshes/test_motions.omf", std::ios::binary)
        .write(reinterpret_cast<const char*>(motions.pointer()), motions.size());
    Core._initialize("r5_skeleton", nullptr, TRUE, "fsgame.ltx");
    {
        // Opens no window and no Vulkan device.
        const auto platform = xray::platform::create_sdl_platform_runtime();
        R5RenderDeviceRender device{*platform};
        R5RenderInterface render{device};
        const std::vector<TestBone> bones = random_bones();
        // This model loads the motions. So the next one has bones without a motion.
        create_model(render, {bones.begin(), bones.begin() + BonesWithMotions}, "actors\\first");
        Model model(create_model(render, bones, "actors\\second"));

        for (int step = 0; step != 4000; ++step)
        {
            Device.dwTimeGlobal += random_int(0, 40);
            ++Device.dwFrame;
            if (random_int(0, 7) == 0)
                model.play_something();
            if (random_int(0, 40) == 0)
                model.change_visibility();
            model.compare("step " + std::to_string(step));
        }
        std::printf("r5 skeleton: ok, %zu keys, checksum %016llx\n", model.mixed,
            static_cast<unsigned long long>(model.checksum));
    }
    std::fflush(stdout);
    fs::current_path("/");
    std::error_code still_open; // Windows keeps the open log
    fs::remove_all(root, still_open);
    // The engine globals are not made to be destroyed without a full shutdown.
    std::_Exit(EXIT_SUCCESS);
}
