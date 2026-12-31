// Compares the culling tests, which look at four planes at once, with the plain
// ones. The game, the sight of characters and the renderer rely on the same answers.
#include "stdafx.h"

#include "../../src/xrCDB/Frustum.h"
#include "../../src/xrCDB/ISpatial.h"

#include <cstdlib>
#include <iostream>
#include <memory>
#include <random>
#include <string>
#include <vector>

extern Fvector c_spatial_offset[8];

namespace frustum_culling_tests
{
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
    std::cerr << "FAIL: " << message << std::endl;
    std::_Exit(EXIT_FAILURE);
}

// The plain tests: one plane after the other.
EFC_Visible sphere_and_plane(const Fplane& plane, const Fvector& center, float radius)
{
    const float distance = plane.classify(center);
    return distance > radius ? fcvNone : _abs(distance) >= radius ? fcvFully : fcvPartial;
}

EFC_Visible box_and_plane(const Fplane& plane, const Fbox& box)
{
    const auto corner = [&](bool far_side)
    {
        return Fvector{(plane.n.x >= 0) == far_side ? box.max.x : box.min.x,
            (plane.n.y >= 0) == far_side ? box.max.y : box.min.y,
            (plane.n.z >= 0) == far_side ? box.max.z : box.min.z};
    };
    if (plane.classify(corner(false)) > 0)
        return fcvNone;
    return plane.classify(corner(true)) <= 0 ? fcvFully : fcvPartial;
}

template <typename Test>
EFC_Visible all_planes(const CFrustum& frustum, u32& mask, const Test& test)
{
    for (int plane = 0; plane != frustum.p_count; ++plane)
    {
        if (!(mask & 1u << plane))
            continue;
        const EFC_Visible visible = test(frustum.planes[plane]);
        if (visible == fcvNone)
        {
            mask = 0;
            return fcvNone;
        }
        if (visible == fcvFully)
            mask &= ~(1u << plane);
    }
    return mask ? fcvPartial : fcvFully;
}

EFC_Visible plain_sphere(const CFrustum& frustum, const Fsphere& sphere, u32& mask)
{
    return all_planes(frustum, mask,
        [&](const Fplane& plane) { return sphere_and_plane(plane, sphere.P, sphere.R); });
}

EFC_Visible plain_box(const CFrustum& frustum, const Fbox& box, u32& mask)
{
    return all_planes(frustum, mask, [&](const Fplane& plane) { return box_and_plane(plane, box); });
}

EFC_Visible plain_sphere_and_box(const CFrustum& frustum, const Fsphere& sphere, const Fbox& box, u32& mask)
{
    return all_planes(frustum, mask, [&](const Fplane& plane)
        {
            const EFC_Visible visible = sphere_and_plane(plane, sphere.P, sphere.R);
            return visible == fcvPartial ? box_and_plane(plane, box) : visible;
        });
}

CFrustum random_frustum()
{
    CFrustum frustum;
    if (random_int(0, 1))
    {
        // A camera, a lamp or the eyes of a character.
        Fmatrix view, projection, full;
        Fvector direction = random_vector(1.f);
        direction.normalize_safe();
        view.build_camera_dir(random_vector(200.f), direction, Fvector().set(0.f, 1.f, 0.f));
        projection.build_projection(random_float(0.3f, 2.f), random_float(0.5f, 1.f), 0.1f,
            random_float(5.f, 400.f));
        full.mul(projection, view);
        frustum.CreateFromMatrix(full, random_int(0, 3) ? FRUSTUM_P_ALL : random_int(1, 63));
        return frustum;
    }
    // A portal has up to 12 planes. Some are exactly on an axis.
    Fplane planes[FRUSTUM_MAXPLANES];
    const int count = random_int(0, FRUSTUM_MAXPLANES);
    for (int index = 0; index != count; ++index)
    {
        Fvector normal = random_vector(1.f);
        if (random_int(0, 3) == 0)
            normal.set(0.f, random_int(0, 1) ? 1.f : -1.f, random_int(0, 1) ? 0.f : -0.f);
        planes[index].n = normal;
        planes[index].d = random_int(0, 3) ? random_float(-150.f, 20.f) : float(random_int(-50, 5));
    }
    frustum.CreateFromPlanes(planes, count);
    return frustum;
}

void the_answers_are_the_same()
{
    int counts[3] = {};
    for (int round = 0; round != 20000; ++round)
    {
        CFrustum frustum = random_frustum();
        for (int object = 0; object != 50; ++object)
        {
            Fsphere sphere = {random_vector(250.f), random_float(0.f, random_int(0, 1) ? 5.f : 100.f)};
            if (random_int(0, 3) == 0) // touches planes exactly
                sphere = {{float(random_int(-60, 60)), float(random_int(-60, 60)),
                    float(random_int(-60, 60))}, float(random_int(0, 20))};
            const Fvector half = {random_float(0.f, 1.f), random_float(0.f, 1.f), random_float(0.f, 1.f)};
            Fbox box;
            box.min.mad(sphere.P, half, -sphere.R);
            box.max.mad(sphere.P, half, sphere.R);

            // Some callers set bits for planes that do not exist.
            const u32 first_mask = random_int(0, 3) ? frustum.getMask() : u32(random_int(0, 0xffff));
            const std::string name = "round " + std::to_string(round) + ", object " + std::to_string(object);
            const auto compare = [&](EFC_Visible actual, u32 actual_mask, EFC_Visible expected,
                                     u32 expected_mask, const char* test)
            {
                require(actual == expected && actual_mask == expected_mask, name + ": " + test);
            };
            u32 actual_mask = first_mask, expected_mask = first_mask;
            EFC_Visible actual = frustum.testSphere(sphere.P, sphere.R, actual_mask);
            EFC_Visible expected = plain_sphere(frustum, sphere, expected_mask);
            compare(actual, actual_mask, expected, expected_mask, "sphere");

            actual_mask = expected_mask = first_mask;
            actual = frustum.testAABB(box.data(), actual_mask);
            expected = plain_box(frustum, box, expected_mask);
            compare(actual, actual_mask, expected, expected_mask, "box");

            actual_mask = expected_mask = first_mask;
            actual = frustum.testSAABB(sphere.P, sphere.R, box.data(), actual_mask);
            expected = plain_sphere_and_box(frustum, sphere, box, expected_mask);
            compare(actual, actual_mask, expected, expected_mask, "sphere and box");
            ++counts[actual];

            expected_mask = frustum.getMask();
            require(!!frustum.testSphere_dirty(sphere.P, sphere.R) ==
                    (plain_sphere(frustum, sphere, expected_mask) != fcvNone), name + ": quick sphere");
        }
    }
    require(counts[fcvNone] > 1000 && counts[fcvPartial] > 1000 && counts[fcvFully] > 1000,
        "the test objects do not cover all answers");
}

class TestObject final : public ISpatial
{
public:
    TestObject(ISpatial_DB* space, const Fsphere& sphere, u32 type) : ISpatial(space)
    {
        spatial.sphere = sphere;
        spatial.type = type;
        spatial_register();
    }

    void move(const Fvector& position)
    {
        spatial.sphere.P = position;
        spatial_move();
    }
};

// The walk through the tree that tests everything, in the order of the tree.
void plain_walk(const CFrustum& frustum, u32 type, ISpatial_NODE* node, const Fvector& center, float radius,
    u32 mask, xr_vector<ISpatial*>& result)
{
    Fbox box;
    box.setb(center, Fvector().set(2 * radius, 2 * radius, 2 * radius));
    if (plain_box(frustum, box, mask) == fcvNone)
        return;
    for (ISpatial* object : node->items)
    {
        u32 object_mask = mask;
        if ((object->spatial.type & type) &&
            plain_sphere(frustum, object->spatial.sphere, object_mask) != fcvNone)
            result.push_back(object);
    }
    for (int octant = 0; octant != 8; ++octant)
    {
        if (node->children[octant])
            plain_walk(frustum, type, node->children[octant],
                Fvector().mad(center, c_spatial_offset[octant], radius / 2), radius / 2, mask, result);
    }
}

void a_search_finds_the_same_objects_in_the_same_order()
{
    ISpatial_DB space;
    Fbox unused;
    unused.set(-1.f, -1.f, -1.f, 1.f, 1.f, 1.f);
    space.initialize(unused);
    std::vector<std::unique_ptr<TestObject>> objects;
    for (int index = 0; index != 3000; ++index)
        objects.push_back(std::make_unique<TestObject>(&space,
            Fsphere{random_vector(random_int(0, 2) ? 250.f : 30.f), random_float(0.1f, random_int(0, 9) ? 2.f : 60.f)},
            u32(1 << random_int(0, 4) | 1 << random_int(0, 4))));

    std::size_t found = 0;
    for (int round = 0; round != 3000; ++round)
    {
        objects[random_int(0, int(objects.size()) - 1)]->move(random_vector(250.f));
        const CFrustum frustum = random_frustum();
        const u32 type = u32(1 << random_int(0, 4));
        xr_vector<ISpatial*> actual, expected;
        space.q_frustum(actual, 0, type, frustum);
        plain_walk(frustum, type, space.m_root, space.m_center, space.m_bounds, frustum.getMask(), expected);
        require(actual == expected, "search " + std::to_string(round) + " found other objects");
        found += actual.size();
    }
    require(found > 10000, "the searches found almost nothing");
}
} // namespace frustum_culling_tests

int FrustumCullingTests(int, char**)
{
    using namespace frustum_culling_tests;
    the_answers_are_the_same();
    a_search_finds_the_same_objects_in_the_same_order();
    std::cout << "frustum culling: ok\n";
    return EXIT_SUCCESS;
}
