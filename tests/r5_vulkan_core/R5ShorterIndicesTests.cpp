#include "R5ShorterIndices.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numbers>
#include <random>
#include <set>
#include <stdexcept>
#include <string>

namespace r5_shorter_indices_tests
{
using namespace xray::render::r5;
using Point = std::array<float, 3>;

void Require(bool condition, const std::string& message)
{
    if (!condition)
        throw std::runtime_error(message);
}

// A bent pipe with a seam in the texture, open at both ends.
void AddPipe(R5ShorterIndexSource& mesh, int rings, int sides, float radius, Point from, Point to, float bend)
{
    const auto first = static_cast<std::uint16_t>(mesh.positions.size());
    const Point along = {to[0] - from[0], to[1] - from[1], to[2] - from[2]};
    // Two directions across it. No pipe here runs along z.
    const float length = std::hypot(along[0], along[1]);
    const Point side = {-along[1] / length, along[0] / length, 0.f};
    for (int ring = 0; ring <= rings; ++ring)
    {
        const float part = static_cast<float>(ring) / rings;
        const float thickness = radius * (1.f - .6f * part);
        for (int corner = 0; corner <= sides; ++corner)
        {
            const float angle = 2.f * std::numbers::pi_v<float> * static_cast<float>(corner % sides) / sides;
            const float across = std::cos(angle) * thickness, up = std::sin(angle) * thickness;
            mesh.positions.push_back({from[0] + along[0] * part + side[0] * across + bend * std::sin(part * 3.f),
                from[1] + along[1] * part + side[1] * across, from[2] + along[2] * part + up});
            mesh.texcoords.push_back({static_cast<float>(corner) / sides * 2.f, part * 10.f});
        }
    }
    for (int ring = 0; ring != rings; ++ring)
    {
        for (int corner = 0; corner != sides; ++corner)
        {
            const int a = first + ring * (sides + 1) + corner, b = a + sides + 1;
            for (const int vertex : {a, b, a + 1, a + 1, b, b + 1})
                mesh.indices.push_back(static_cast<std::uint16_t>(vertex));
        }
    }
}

// A trunk with thin branches, and a twig that touches nothing.
R5ShorterIndexSource Tree(unsigned seed)
{
    std::mt19937 random(seed);
    const auto number = [&](float low, float high) {
        return low + (high - low) * static_cast<float>(random()) / static_cast<float>(std::mt19937::max());
    };
    R5ShorterIndexSource mesh;
    AddPipe(mesh, 40, 12, number(.2f, .4f), {0.f, 0.f, 0.f}, {0.f, 18.f, 0.f}, number(-.5f, .5f));
    for (int branch = 0; branch != 12; ++branch)
    {
        const float height = number(5.f, 17.f);
        AddPipe(mesh, 6, 5, number(.02f, .05f), {0.f, height, 0.f},
            {number(1.5f, 3.f) * (branch % 2 ? 1.f : -1.f), height + number(-.5f, 1.f), number(-1.f, 1.f)}, 0.f);
    }
    AddPipe(mesh, 1, 3, .01f, {5.f, 5.f, 0.f}, {5.f, 5.02f, 0.f}, 0.f);
    return mesh;
}
constexpr std::size_t TwigVertices = 8;

using Vector = std::array<double, 3>;
Vector Sub(const Point& a, const Point& b) { return {double{a[0]} - b[0], double{a[1]} - b[1], double{a[2]} - b[2]}; }
double Dot(const Vector& a, const Vector& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vector Cross(const Vector& a, const Vector& b)
{
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

// Not the way of the source: the plane if the point lies over the triangle, else the edges.
double DistanceToTriangle(const Point& p, const std::array<Point, 3>& corners)
{
    const Vector normal = Cross(Sub(corners[1], corners[0]), Sub(corners[2], corners[0]));
    double nearest = std::numeric_limits<double>::max();
    bool over = Dot(normal, normal) > 0.;
    for (int k = 0; k != 3; ++k)
    {
        const Vector edge = Sub(corners[(k + 1) % 3], corners[k]), to = Sub(p, corners[k]);
        over = over && Dot(Cross(edge, to), normal) >= 0.;
        const double part = std::clamp(Dot(to, edge) / std::max(Dot(edge, edge), 1e-30), 0., 1.);
        const Vector rest = {to[0] - edge[0] * part, to[1] - edge[1] * part, to[2] - edge[2] * part};
        nearest = std::min(nearest, std::sqrt(Dot(rest, rest)));
    }
    return over ? std::abs(Dot(normal, Sub(p, corners[0]))) / std::sqrt(Dot(normal, normal)) : nearest;
}

void ListsKeepTheShape()
{
    for (const unsigned seed : {1u, 2u, 3u})
    {
        const R5ShorterIndexSource mesh = Tree(seed);
        const std::set<std::uint16_t> vertices(mesh.indices.begin(), mesh.indices.end());
        const R5ShorterIndexLists lists = r5_shorter_index_lists(mesh, false).value();
        std::size_t before = mesh.indices.size();
        for (std::size_t step = 0; step != lists.size(); ++step)
        {
            const std::vector<std::uint16_t>& list = lists[step];
            const std::string name = "seed " + std::to_string(seed) + ", list " + std::to_string(step) + ": ";
            Require(!list.empty() && list.size() % 3 == 0 && list.size() < before, name + "not shorter");
            before = list.size();
            // So nothing can lie outside of the bounds.
            Require(std::ranges::all_of(list, [&](std::uint16_t vertex) { return vertices.contains(vertex); }),
                name + "a vertex that the mesh does not use");
            for (std::size_t t = 0; t != list.size(); t += 3)
            {
                Require(mesh.positions[list[t]] != mesh.positions[list[t + 1]] &&
                        mesh.positions[list[t + 1]] != mesh.positions[list[t + 2]] &&
                        mesh.positions[list[t + 2]] != mesh.positions[list[t]], name + "a triangle without area");
            }
            // Also the tips of the branches. Only the loose twig may be missing.
            double farthest = 0.;
            for (std::size_t vertex = 0; vertex != mesh.positions.size() - TwigVertices; ++vertex)
            {
                double nearest = std::numeric_limits<double>::max();
                for (std::size_t t = 0; t != list.size(); t += 3)
                {
                    nearest = std::min(nearest, DistanceToTriangle(mesh.positions[vertex],
                        {mesh.positions[list[t]], mesh.positions[list[t + 1]], mesh.positions[list[t + 2]]}));
                }
                farthest = std::max(farthest, nearest);
            }
            std::printf("%s%zu of %zu triangles, farthest vertex %.3f of %.3f\n", name.c_str(),
                list.size() / 3, mesh.indices.size() / 3, farthest, R5ShorterIndexErrors[step]);
            Require(farthest <= R5ShorterIndexErrors[step], name + "farther than the limit");
        }
        Require(lists.back().size() * 5 < mesh.indices.size(), "hardly shorter");
    }
}

void TheResultIsAlwaysTheSame()
{
    const R5ShorterIndexSource mesh = Tree(4);
    const R5ShorterIndexLists lists = r5_shorter_index_lists(mesh, false).value();
    for (int run = 0; run != 3; ++run)
        Require(r5_shorter_index_lists(mesh, false) == lists, "another result for the same mesh");
}

// "No lists" keeps the whole mesh, but an empty list draws nothing.
void BadMeshesHaveNoLists()
{
    R5ShorterIndexSource mesh = Tree(5);
    mesh.positions[7][1] = std::numeric_limits<float>::quiet_NaN();
    Require(!r5_shorter_index_lists(mesh, false), "a position that is not a number");
    mesh = Tree(5);
    mesh.indices[5] = static_cast<std::uint16_t>(mesh.positions.size());
    Require(!r5_shorter_index_lists(mesh, false), "an index without a vertex");
    Require(!r5_shorter_index_lists(Tree(5), true), "lists after the stop");
    // All corners in one place.
    mesh = {{{1.f, 1.f, 1.f}, {1.f, 1.f, 1.f}, {1.f, 1.f, 1.f}}, {{}, {}, {}}, {0, 1, 2}};
    Require(r5_shorter_index_lists(mesh, false) == R5ShorterIndexLists{}, "a triangle without area");
}

void TheChoiceDoesNotFlip()
{
    std::uint8_t choice = 0;
    // Slowly away and back again, with a camera that trembles.
    std::mt19937 random(6);
    int changes = 0;
    for (int frame = 0; frame != 4000; ++frame)
    {
        const float way = 1.f - std::abs(static_cast<float>(frame) / 2000.f - 1.f);
        const float allowed = way * .3f * (1.f + .04f * (static_cast<float>(random()) / std::mt19937::max() - .5f));
        const std::uint8_t next = r5_choose_shorter_indices(choice, allowed);
        Require(next == 0 || R5ShorterIndexErrors[next - 1U] <= allowed, "an error above the limit");
        // The passes of a frame ask one after the other.
        Require(r5_choose_shorter_indices(next, allowed) == next, "another choice in the same frame");
        changes += next != choice ? 1 : 0;
        choice = next;
    }
    Require(changes == 2 * static_cast<int>(R5ShorterIndexErrors.size()), "the choice flips at a limit: " +
        std::to_string(changes) + " changes");
    Require(r5_choose_shorter_indices(5, 0.f) == 0, "a near trunk is not whole");
}

void TheThreadStopsAtOnce()
{
    std::vector<R5ShorterIndexSource> sources(3000, Tree(7));
    const auto start = std::chrono::steady_clock::now();
    {
        const R5ShorterIndexBuilder builder(std::move(sources));
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        Require(!builder.finished(), "too little work for this test");
    }
    Require(std::chrono::steady_clock::now() - start < std::chrono::seconds(2), "the thread went on");

    R5ShorterIndexBuilder builder({Tree(8), Tree(9)});
    while (!builder.finished())
        std::this_thread::yield();
    Require(builder.lists()[1] == r5_shorter_index_lists(Tree(9), false), "the thread has another result");
}
} // namespace r5_shorter_indices_tests

int R5ShorterIndicesTests(int, char**)
{
    using namespace r5_shorter_indices_tests;
    try
    {
        ListsKeepTheShape();
        TheResultIsAlwaysTheSame();
        BadMeshesHaveNoLists();
        TheChoiceDoesNotFlip();
        TheThreadStopsAtOnce();
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
