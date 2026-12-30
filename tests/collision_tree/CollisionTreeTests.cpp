// The collision tree of a level must be the same for any number of threads, and the
// same as the one that OPCODE makes from its generic tree: a ray reports its hits in
// the order of the nodes.
//
// Without arguments the test builds small levels. To check the levels of a game, name
// its fsgame.ltx and the levels, and start the program in the folder of that file:
//   xray_engine_tests CollisionTreeTests fsgame.ltx l01_escape l07_military
#include "xrCDB/StdAfx.h"

#include "Layers/xrRender/cl_intersect.h"
#include "xrCDB/xrCDB.h"
#include "xrEngine/xrLevel.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <memory>
#include <random>
#include <string>
#include <vector>

namespace Opcode
{
#include "xrCDB/OPC_TreeBuilders.h"
}

namespace collision_tree_tests
{
using namespace Opcode;

void require(bool condition, const std::string& message)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s\n", message.c_str());
    std::fflush(stderr);
    std::_Exit(EXIT_FAILURE);
}

struct Mesh
{
    std::string name;
    std::vector<Point> vertices;
    std::vector<udword> indices;

    void add(const Point& a, const Point& b, const Point& c)
    {
        for (const Point& corner : {a, b, c})
        {
            indices.push_back(static_cast<udword>(vertices.size()));
            vertices.push_back(corner);
        }
    }
    udword triangles() const { return static_cast<udword>(indices.size() / 3); }
};

std::unique_ptr<OPCODE_Model> build(const Mesh& mesh, bool generic, udword helpers, double& milliseconds)
{
    OPCODECREATE create;
    create.NbTris = mesh.triangles();
    create.NbVerts = static_cast<udword>(mesh.vertices.size());
    create.Tris = mesh.indices.data();
    create.Verts = mesh.vertices.data();
    create.Rules = SPLIT_COMPLETE | SPLIT_SPLATTERPOINTS | SPLIT_GEOMCENTER;
    create.NoLeaf = true;
    create.Quantized = false;
    create.KeepOriginal = generic;
    create.Helpers = helpers;
    auto model = std::make_unique<OPCODE_Model>();
    const auto begin = std::chrono::steady_clock::now();
    require(model->Build(create), mesh.name + ": the tree was not built");
    milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
    return model;
}

void check(const Mesh& mesh, bool print = false)
{
    double time = 0.;
    const auto expected_model = build(mesh, true, 0, time);
    const auto& expected = static_cast<const AABBNoLeafTree&>(*expected_model->GetTree());
    if (print)
        std::printf("%s: %u triangles, generic tree %.0f ms", mesh.name.c_str(), mesh.triangles(), time);
    for (const udword helpers : {0u, 1u, 2u, 3u, 7u})
    {
        const auto model = build(mesh, false, helpers, time);
        const auto& tree = static_cast<const AABBNoLeafTree&>(*model->GetTree());
        if (print)
            std::printf(", %u threads %.0f ms", helpers + 1, time);
        const std::string place = mesh.name + " with " + std::to_string(helpers + 1) + " threads: ";
        require(tree.GetNbNodes() == expected.GetNbNodes(), place + "wrong number of nodes");
        // A child is a triangle or the address of another node.
        const auto child = [](const AABBNoLeafTree& owner, uintptr_t data) {
            return data & 1 ? data : data - reinterpret_cast<uintptr_t>(owner.GetNodes()); };
        for (udword index = 0; index != tree.GetNbNodes(); ++index)
        {
            const AABBNoLeafNode& left = tree.GetNodes()[index];
            const AABBNoLeafNode& right = expected.GetNodes()[index];
            require(std::memcmp(&left.mAABB, &right.mAABB, sizeof(left.mAABB)) == 0 &&
                    child(tree, left.mData) == child(expected, right.mData) &&
                    child(tree, left.mData2) == child(expected, right.mData2),
                place + "node " + std::to_string(index) + " is different");
        }
    }
    if (print)
        std::puts("");
}

float between(std::mt19937& engine, float low, float high)
{
    // The distributions of the standard library differ between compilers.
    return low + (high - low) * static_cast<float>(engine() >> 8) / static_cast<float>(1 << 24);
}

// Ground, and houses with walls of very different sizes.
Mesh village(udword triangles, unsigned seed)
{
    Mesh mesh{"village " + std::to_string(triangles)};
    std::mt19937 engine(seed);
    const int side = std::max(1, static_cast<int>(std::sqrt(triangles / 4.)));
    const auto ground = [](int x, int z) {
        return Point(x * 2.f, std::sin(x * .1f) * std::cos(z * .07f) * 9.f, z * 2.f); };
    for (int x = 0; x != side; ++x)
        for (int z = 0; z != side && mesh.triangles() + 2 <= triangles; ++z)
        {
            mesh.add(ground(x, z), ground(x + 1, z), ground(x, z + 1));
            mesh.add(ground(x + 1, z), ground(x + 1, z + 1), ground(x, z + 1));
        }
    while (mesh.triangles() < triangles)
    {
        const Point corner(between(engine, 0.f, side * 2.f), between(engine, 0.f, 30.f), between(engine, 0.f, side * 2.f));
        const float size = std::exp(between(engine, -4.f, 3.f));
        const auto near_corner = [&] {
            return corner + Point(between(engine, 0.f, size), between(engine, 0.f, size), between(engine, 0.f, size)); };
        mesh.add(corner, near_corner(), near_corner());
    }
    return mesh;
}

void trees_are_the_same_for_any_number_of_threads()
{
    for (const udword triangles : {2u, 3u, 5u, 100u, 4095u, 8192u, 30000u, 150000u})
        check(village(triangles, triangles));

    // No plane divides them, so the tree divides their list.
    Mesh same{"equal triangles"};
    for (int triangle = 0; triangle != 20000; ++triangle)
        same.add(Point(1.f, 2.f, 3.f), Point(2.f, 2.f, 3.f), Point(1.f, 2.f, 4.f));
    check(same);

    // Each step cuts only a few off.
    Mesh deep{"a deep tree"};
    for (int triangle = 0; triangle != 20000; ++triangle)
    {
        const float at = std::pow(1.004f, static_cast<float>(triangle));
        deep.add(Point(at, 0.f, 0.f), Point(at, 1.f, 0.f), Point(at, 0.f, 1.f));
    }
    check(deep);

    Mesh damaged = village(20000, 7);
    damaged.name = "damaged corners";
    std::mt19937 engine(8);
    const float values[] = {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
        -0.f, 0.f, std::numeric_limits<float>::denorm_min(), std::numeric_limits<float>::max()};
    for (int corner = 0; corner != 200; ++corner)
        damaged.vertices[engine() % damaged.vertices.size()].x = values[corner % std::size(values)];
    check(damaged);
}

// The rays of the game find the same triangles as a look at each triangle.
void rays_hit_what_is_there()
{
    const Mesh mesh = village(40000, 3);
    std::vector<Fvector> vertices;
    for (const Point& vertex : mesh.vertices)
        vertices.push_back(Fvector().set(vertex.x, vertex.y, vertex.z));
    std::vector<CDB::TRI> triangles(mesh.triangles());
    for (udword index = 0; index != mesh.triangles(); ++index)
    {
        std::copy_n(&mesh.indices[index * 3], 3, triangles[index].verts);
        triangles[index].dummy = index;
    }
    CDB::MODEL model;
    model.build(vertices.data(), static_cast<int>(vertices.size()), triangles.data(), static_cast<int>(triangles.size()));

    std::mt19937 engine(4);
    CDB::COLLIDER collider;
    collider.ray_options(0);
    std::size_t hits = 0;
    int blocked_rays = 0, free_rays = 0;
    for (int ray = 0; ray != 200; ++ray)
    {
        const Fvector start = Fvector().set(between(engine, 0.f, 200.f), 60.f, between(engine, 0.f, 200.f));
        const Fvector direction = Fvector().set(between(engine, -.5f, .5f), -1.f, between(engine, -.5f, .5f)).normalize();
        collider.ray_query(&model, start, direction, 200.f);
        std::vector<int> found;
        for (int index = 0; index != collider.r_count(); ++index)
            found.push_back(collider.r_begin()[index].id);
        std::ranges::sort(found);
        std::vector<int> expected;
        for (udword index = 0; index != mesh.triangles(); ++index)
        {
            Fvector corners[3];
            for (int corner = 0; corner != 3; ++corner)
                corners[corner] = vertices[triangles[index].verts[corner]];
            float u = 0.f, v = 0.f, distance = 0.f;
            if (CDB::TestRayTri(start, direction, corners, u, v, distance, FALSE) && distance > 0.f && distance < 200.f)
                expected.push_back(static_cast<int>(index));
        }
        require(found == expected, "ray " + std::to_string(ray) + " reports " + std::to_string(found.size()) +
                " triangles and hits " + std::to_string(expected.size()));
        hits += found.size();

        // The sight of the AI stops at the first opaque triangle.
        collider.ray_options(CDB::OPT_CULL);
        collider.ray_query(&model, start, direction, 200.f);
        const auto ids = [&collider] {
            std::vector<int> result;
            for (int index = 0; index != collider.r_count(); ++index)
                result.push_back(collider.r_begin()[index].id);
            return result;
        };
        const auto opaque = [](void*, int triangle) { return triangle % 3 == 0; };
        const std::vector<int> all = ids();
        const auto first = std::ranges::find_if(all, [&](int triangle) { return opaque(nullptr, triangle); });
        const bool blocked = collider.ray_query_until(&model, start, direction, 200.f, opaque, nullptr);
        require(blocked == (first != all.end()), "ray " + std::to_string(ray) + " is blocked by nothing or by too little");
        require(ids() == std::vector<int>(all.begin(), blocked ? first + 1 : first), "a stopped ray has other hits");
        (blocked ? blocked_rays : free_rays)++;
        collider.ray_options(0);
    }
    require(hits > 200, "the rays hit nothing");
    require(blocked_rays > 20 && free_rays > 20, "the rays do not test both cases");
}

void check_level(const char* name)
{
    FS.get_path("$level$")->_set((std::string(name) + "\\").c_str());
    IReader* file = FS.r_open("$level$", "level.cform");
    require(file, std::string(name) + " does not exist");
    hdrCFORM header;
    file->r(&header, sizeof(header));
    Mesh mesh{name};
    mesh.vertices.resize(header.vertcount);
    file->r(mesh.vertices.data(), static_cast<int>(header.vertcount * sizeof(Point)));
    for (u32 triangle = 0; triangle != header.facecount; ++triangle)
    {
        CDB::TRI value;
        file->r(&value, sizeof(value));
        mesh.indices.insert(mesh.indices.end(), value.verts, value.verts + 3);
    }
    FS.r_close(file);
    check(mesh, true);
    std::fflush(stdout);
}
} // namespace collision_tree_tests

int CollisionTreeTests(int argument_count, char** arguments)
{
    using namespace collision_tree_tests;
    if (argument_count > 2)
        Core._initialize("collision_tree", nullptr, TRUE, arguments[1]);
    else
        Core._initialize("collision_tree", nullptr, FALSE);
    for (int argument = 2; argument < argument_count; ++argument)
        check_level(arguments[argument]);
    if (argument_count <= 2)
    {
        trees_are_the_same_for_any_number_of_threads();
        rays_hit_what_is_there();
    }
    std::puts("collision tree: ok");
    std::fflush(stdout);
    // The engine globals are not made to be destroyed without a full shutdown.
    std::_Exit(EXIT_SUCCESS);
}
