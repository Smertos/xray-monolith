// Writes small models in the file format of the game.
#pragma once

#include "Fmesh.h"
#include "SkeletonMotions.h"
#include "bone.h"

#include <string>
#include <vector>

namespace r5_test_model
{
inline ogf_header model_header(u8 type)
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

struct TestBone
{
    std::string name;
    std::string parent;
    Fvector rotation = {0.f, 0.f, 0.f};
    Fvector translation = {0.f, 0.f, 0.f};
};

// A model without surfaces. The default is like a weapon: a root bone with one child.
inline void write_model(CMemoryWriter& model, u8 type = MT_SKELETON_RIGID,
    const std::vector<TestBone>& bones = {{"root", ""}, {"barrel", "root"}})
{
    const ogf_header header = model_header(type);
    model.open_chunk(OGF_HEADER);
    model.w(&header, sizeof(header));
    model.close_chunk();

    Fobb box = {};
    model.open_chunk(OGF_S_BONE_NAMES);
    model.w_u32(static_cast<u32>(bones.size()));
    for (const TestBone& bone : bones)
    {
        model.w_stringZ(bone.name.c_str());
        model.w_stringZ(bone.parent.c_str());
        model.w(&box, sizeof(box));
    }
    model.close_chunk();

    const SBoneShape shape;
    const SJointLimit limits[3] = {};
    const Fvector zero = {0.f, 0.f, 0.f};
    model.open_chunk(OGF_S_IKDATA);
    for (const TestBone& bone : bones)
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
        model.w_fvector3(bone.rotation);
        model.w_fvector3(bone.translation);
        model.w_float(1.f); // mass
        model.w_fvector3(zero); // center of mass
    }
    model.close_chunk();
}

// A motion file for the bones of write_model() with one cycle, in which they rest.
inline void write_motions(CMemoryWriter& motions, LPCSTR cycle)
{
    motions.open_chunk(OGF_S_SMPARAMS);
    motions.w_u16(xrOGF_SMParamsVersion);
    motions.w_u16(1); // parts of the body
    motions.w_stringZ("body");
    motions.w_u16(2);
    motions.w_stringZ("root");
    motions.w_u32(0);
    motions.w_stringZ("barrel");
    motions.w_u32(1);
    motions.w_u16(1); // motions
    motions.w_stringZ(cycle);
    motions.w_u32(0); // flags
    motions.w_u16(0); // part
    motions.w_u16(0); // motion
    for (int value = 0; value != 4; ++value)
        motions.w_float(1.f); // speed, power, accrue, falloff
    motions.w_u32(0); // marks
    motions.close_chunk();

    motions.open_chunk(OGF_S_MOTIONS);
    motions.open_chunk(0);
    motions.w_u32(1);
    motions.close_chunk();
    motions.open_chunk(1);
    motions.w_stringZ(cycle);
    motions.w_u32(1); // keys
    for (int bone = 0; bone != 2; ++bone)
    {
        const CKeyQR rest = {0, 0, 0, 32767};
        motions.w_u8(flRKeyAbsent);
        motions.w(&rest, sizeof(rest));
        motions.w_fvector3(Fvector().set(0.f, 0.f, 0.f));
    }
    motions.close_chunk();
    motions.close_chunk();
}
} // namespace r5_test_model
