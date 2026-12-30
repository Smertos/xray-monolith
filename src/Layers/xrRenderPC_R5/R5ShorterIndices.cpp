#include "R5ShorterIndices.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <iterator>
#include <map>
#include <new>
#include <numeric>
#include <queue>
#include <span>
#include <tuple>
#include <utility>

namespace xray::render::r5
{
namespace
{
using Position = std::array<float, 3>;

double dot_product(const Position& a, const Position& b)
{
    return double{a[0]} * b[0] + double{a[1]} * b[1] + double{a[2]} * b[2];
}

// The sum of the square distances to planes, with a weight for each. From Garland and
// Heckbert, Surface Simplification Using Quadric Error Metrics.
struct Quadric
{
    double a = 0, b = 0, c = 0, d = 0, e = 0, f = 0, g = 0, h = 0, i = 0, j = 0, weight = 0;
    void plane(double x, double y, double z, double w, double s)
    {
        a += s * x * x; b += s * x * y; c += s * x * z; d += s * x * w; e += s * y * y;
        f += s * y * z; g += s * y * w; h += s * z * z; i += s * z * w; j += s * w * w;
        weight += s;
    }
    void add(const Quadric& q)
    {
        a += q.a; b += q.b; c += q.c; d += q.d; e += q.e; f += q.f; g += q.g; h += q.h; i += q.i; j += q.j;
        weight += q.weight;
    }
    // The mean square distance to the planes.
    double error(const Position& p) const
    {
        const double x = p[0], y = p[1], z = p[2];
        return std::abs(a * x * x + 2 * b * x * y + 2 * c * x * z + 2 * d * x + e * y * y + 2 * f * y * z +
            2 * g * y + h * z * z + 2 * i * z + j) / std::max(weight, 1e-20);
    }
};

Position cross(const Position& a, const Position& b, const Position& c)
{
    const Position u = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, v = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
    return {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
}

// The square of the distance from a point to a triangle, after Ericson, Real-Time Collision
// Detection, 5.1.5.
double distance_squared(const Position& p, const Position& a, const Position& b, const Position& c)
{
    const auto sub = [](const Position& x, const Position& y) { return Position{x[0] - y[0], x[1] - y[1], x[2] - y[2]}; };
    const Position ab = sub(b, a), ac = sub(c, a), ap = sub(p, a), bp = sub(p, b), cp = sub(p, c);
    const auto to = [&](double s, double t) {
        const double x = ab[0] * s + ac[0] * t - ap[0];
        const double y = ab[1] * s + ac[1] * t - ap[1];
        const double z = ab[2] * s + ac[2] * t - ap[2];
        return x * x + y * y + z * z;
    };
    const double d1 = dot_product(ab, ap), d2 = dot_product(ac, ap);
    const double d3 = dot_product(ab, bp), d4 = dot_product(ac, bp);
    const double d5 = dot_product(ab, cp), d6 = dot_product(ac, cp);
    if (d1 <= 0 && d2 <= 0)
        return to(0, 0);
    if (d3 >= 0 && d4 <= d3)
        return to(1, 0);
    if (d6 >= 0 && d5 <= d6)
        return to(0, 1);
    const double va = d3 * d6 - d5 * d4, vb = d5 * d2 - d1 * d6, vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0)
        return to(d1 / (d1 - d3), 0);
    if (vb <= 0 && d2 >= 0 && d6 <= 0)
        return to(0, d2 / (d2 - d6));
    if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0)
    {
        const double w = (d4 - d3) / (d4 - d3 + d5 - d6);
        return to(1 - w, w);
    }
    return to(vb / (va + vb + vc), vc / (va + vb + vc));
}

} // namespace

std::optional<R5ShorterIndexLists> r5_shorter_index_lists(
    const R5ShorterIndexSource& source, const std::atomic<bool>& stop)
{
    const std::vector<Position>& points = source.positions;
    std::vector<std::uint32_t> index(source.indices.begin(), source.indices.end());
    if (source.texcoords.size() != points.size() || index.size() % 3 != 0 ||
        std::ranges::any_of(index, [&](std::uint32_t vertex) { return vertex >= points.size(); }) ||
        std::ranges::any_of(points, [](const Position& point) {
            return !std::ranges::all_of(point, [](float value) { return std::isfinite(value); }); }))
        return std::nullopt;
    // Vertices in the same place move together, or the seams of the texture would open.
    std::vector<std::uint32_t> place(points.size());
    std::map<Position, std::uint32_t> first;
    for (std::uint32_t v = 0; v != points.size(); ++v)
        place[v] = first.try_emplace(points[v], v).first->second;

    const std::size_t count = index.size() / 3;
    std::vector<char> gone(count);
    std::vector<std::vector<std::uint32_t>> around(points.size());
    std::vector<Quadric> quadrics(points.size());
    std::map<std::pair<std::uint32_t, std::uint32_t>, int> edges;
    const auto at = [&](std::size_t t, int corner) { return place[index[t * 3 + corner]]; };
    for (std::uint32_t t = 0; t != count; ++t)
    {
        const std::uint32_t a = at(t, 0), b = at(t, 1), c = at(t, 2);
        const Position n = cross(points[a], points[b], points[c]);
        const double size = std::sqrt(dot_product(n, n));
        if (a == b || b == c || c == a || size < 1e-12)
        {
            gone[t] = 1;
            continue;
        }
        for (const std::uint32_t v : {a, b, c})
        {
            quadrics[v].plane(n[0] / size, n[1] / size, n[2] / size, -dot_product(n, points[a]) / size, size / 2);
            around[v].push_back(t);
        }
        for (const auto& [v, w] : {std::pair(a, b), std::pair(b, c), std::pair(c, a)})
            ++edges[std::minmax(v, w)];
    }
    // An open edge keeps its line: a plane through it, upright on its triangle.
    for (std::uint32_t t = 0; t != count; ++t)
    {
        for (int k = 0; k != 3 && !gone[t]; ++k)
        {
            const std::uint32_t v = at(t, k), w = at(t, (k + 1) % 3);
            if (edges[std::minmax(v, w)] != 1)
                continue;
            const Position n = cross(points[at(t, 0)], points[at(t, 1)], points[at(t, 2)]);
            const Position tip = {points[v][0] + n[0], points[v][1] + n[1], points[v][2] + n[2]};
            const Position m = cross(points[v], points[w], tip);
            const double size = std::sqrt(dot_product(m, m));
            if (size < 1e-15)
                continue;
            const Position& p = points[v];
            const double x = points[w][0] - p[0], y = points[w][1] - p[1], z = points[w][2] - p[2];
            for (const std::uint32_t u : {v, w})
                quadrics[u].plane(m[0] / size, m[1] / size, m[2] / size, -dot_product(m, p) / size, x * x + y * y + z * z);
        }
    }

    struct Move
    {
        double cost;
        std::uint32_t from, to, age_from, age_to;
        // The cheapest one is on top. Equal ones need an order, too, or the result could
        // depend on the library.
        bool operator<(const Move& other) const
        {
            return std::tie(other.cost, other.from, other.to) < std::tie(cost, from, to);
        }
    };
    std::priority_queue<Move> moves;
    std::vector<std::uint32_t> age(points.size());
    const auto offer = [&](std::uint32_t from, std::uint32_t to) {
        Quadric q = quadrics[from];
        q.add(quadrics[to]);
        moves.push({q.error(points[to]), from, to, age[from], age[to]});
    };
    for (const auto& [edge, uses] : edges)
    {
        offer(edge.first, edge.second);
        offer(edge.second, edge.first);
    }

    // The vertices that went into this one, and itself. Each of them stays within the limit of
    // a triangle around the vertex that carries it, so the limit holds for the whole mesh.
    std::vector<std::vector<std::uint32_t>> carried(points.size());
    for (std::uint32_t v = 0; v != points.size(); ++v)
    {
        if (!around[v].empty())
            carried[v] = {v};
    }
    const auto corners_after = [&](std::uint32_t t, const Move& move) {
        std::array<std::uint32_t, 3> corners = {at(t, 0), at(t, 1), at(t, 2)};
        std::ranges::replace(corners, move.from, move.to);
        return corners;
    };
    const auto degenerate = [](const std::array<std::uint32_t, 3>& corners) {
        return corners[0] == corners[1] || corners[1] == corners[2] || corners[2] == corners[0];
    };
    // Whether the triangles that are around a vertex after a move stay near these ones.
    const auto stays_near = [&](std::initializer_list<std::uint32_t> fans, const std::vector<std::uint32_t>& vertices,
                          const Move& move, double limit) {
        return std::ranges::all_of(vertices, [&](std::uint32_t vertex) {
            for (const std::uint32_t fan : fans)
            {
                for (const std::uint32_t t : around[fan])
                {
                    if (gone[t])
                        continue;
                    const std::array<std::uint32_t, 3> corners = corners_after(t, move);
                    if (!degenerate(corners) && distance_squared(points[vertex], points[corners[0]],
                            points[corners[1]], points[corners[2]]) <= limit * limit)
                        return true;
                }
            }
            return false;
        });
    };
    // The mean error of the planes alone would let a branch shrink along its axis.
    const auto allowed = [&](const Move& move, double limit) {
        std::vector<std::uint32_t> ring;
        for (const std::uint32_t t : around[move.from])
        {
            if (gone[t])
                continue;
            for (int k = 0; k != 3; ++k)
            {
                if (at(t, k) != move.from && at(t, k) != move.to)
                    ring.push_back(at(t, k));
            }
            const std::array<std::uint32_t, 3> corners = corners_after(t, move);
            if (degenerate(corners))
                continue;
            // It must not turn over.
            const Position n = cross(points[at(t, 0)], points[at(t, 1)], points[at(t, 2)]);
            const Position m = cross(points[corners[0]], points[corners[1]], points[corners[2]]);
            if (dot_product(n, m) <= .2 * std::sqrt(dot_product(n, n) * dot_product(m, m)))
                return false;
        }
        if (!stays_near({move.from, move.to}, carried[move.from], move, limit) ||
            !stays_near({move.from, move.to}, carried[move.to], move, limit))
            return false;
        std::ranges::sort(ring);
        ring.erase(std::unique(ring.begin(), ring.end()), ring.end());
        return std::ranges::all_of(ring,
            [&](std::uint32_t vertex) { return stays_near({vertex}, carried[vertex], move, limit); });
    };
    // Which copy of the target a corner takes: one that it shares a triangle with has the
    // same piece of the texture, otherwise the one with the nearest place in it.
    std::vector<std::vector<std::uint32_t>> copies(points.size());
    for (const std::uint32_t v : index)
        copies[place[v]].push_back(v);
    for (auto& c : copies)
    {
        std::ranges::sort(c);
        c.erase(std::unique(c.begin(), c.end()), c.end());
    }
    const auto copy_for = [&](std::uint32_t corner, const Move& move) {
        std::uint32_t best = move.to;
        float nearest = 1e30f;
        for (const std::uint32_t t : around[move.from])
        {
            const auto corners = std::span(index).subspan(t * 3, 3);
            if (gone[t] || std::ranges::find(corners, corner) == corners.end())
                continue;
            const auto shared = std::ranges::find(corners, move.to,
                [&](std::uint32_t vertex) { return place[vertex]; });
            if (shared != corners.end())
                return *shared;
        }
        for (const std::uint32_t v : copies[move.to])
        {
            const float u = source.texcoords[v][0] - source.texcoords[corner][0];
            const float w = source.texcoords[v][1] - source.texcoords[corner][1];
            if (u * u + w * w < nearest)
            {
                nearest = u * u + w * w;
                best = v;
            }
        }
        return best;
    };

    R5ShorterIndexLists result;
    const auto write = [&](std::vector<std::uint16_t>& list, float limit) {
        // Loose pieces smaller than the error, like twigs, would only leave specks.
        std::vector<std::uint32_t> parent(points.size());
        std::iota(parent.begin(), parent.end(), 0u);
        const auto root = [&](std::uint32_t v) {
            while (parent[v] != v)
                v = parent[v] = parent[parent[v]];
            return v;
        };
        for (std::uint32_t t = 0; t != count; ++t)
        {
            for (int k = 1; k != 3 && !gone[t]; ++k)
                parent[root(at(t, k))] = root(at(t, 0));
        }
        std::map<std::uint32_t, std::pair<Position, Position>> boxes;
        for (std::uint32_t t = 0; t != count; ++t)
        {
            for (int k = 0; k != 3 && !gone[t]; ++k)
            {
                const Position& p = points[at(t, k)];
                auto& [low, high] = boxes.try_emplace(root(at(t, 0)), p, p).first->second;
                for (int axis = 0; axis != 3; ++axis)
                {
                    low[axis] = std::min(low[axis], p[axis]);
                    high[axis] = std::max(high[axis], p[axis]);
                }
            }
        }
        for (std::uint32_t t = 0; t != count; ++t)
        {
            if (gone[t])
                continue;
            const auto& [low, high] = boxes.at(root(at(t, 0)));
            if (std::hypot(high[0] - low[0], high[1] - low[1], high[2] - low[2]) / 2 > limit)
                list.insert(list.end(), index.begin() + t * 3, index.begin() + t * 3 + 3);
        }
    };
    std::vector<Move> later;
    for (std::size_t step = 0; step != result.size(); ++step)
    {
        const float limit = R5ShorterIndexErrors[step];
        for (const Move& move : later)
            moves.push(move);
        later.clear();
        while (!moves.empty())
        {
            if (stop.load(std::memory_order_relaxed))
                return std::nullopt;
            const Move move = moves.top();
            moves.pop();
            if (move.age_from != age[move.from] || move.age_to != age[move.to])
                continue;
            if (move.cost > double{limit} * limit || !allowed(move, limit))
            {
                later.push_back(move);
                continue;
            }
            std::ranges::copy(carried[move.from], std::back_inserter(carried[move.to]));
            carried[move.from].clear();
            // All corners choose their copy before the first one moves.
            std::vector<std::pair<std::uint32_t, std::uint32_t>> corners;
            for (const std::uint32_t t : around[move.from])
            {
                for (int k = 0; k != 3 && !gone[t]; ++k)
                {
                    if (at(t, k) == move.from)
                        corners.emplace_back(t * 3 + k, copy_for(index[t * 3 + k], move));
                }
            }
            for (const auto& [corner, vertex] : corners)
                index[corner] = vertex;
            for (const std::uint32_t t : around[move.from])
            {
                if (gone[t])
                    continue;
                gone[t] = at(t, 0) == at(t, 1) || at(t, 1) == at(t, 2) || at(t, 2) == at(t, 0);
                if (!gone[t])
                    around[move.to].push_back(t);
            }
            std::erase_if(around[move.to], [&](std::uint32_t t) { return gone[t]; });
            quadrics[move.to].add(quadrics[move.from]);
            ++age[move.from];
            ++age[move.to];
            std::vector<std::uint32_t> neighbours;
            for (const std::uint32_t t : around[move.to])
            {
                for (int k = 0; k != 3; ++k)
                {
                    if (at(t, k) != move.to)
                        neighbours.push_back(at(t, k));
                }
            }
            std::ranges::sort(neighbours);
            neighbours.erase(std::unique(neighbours.begin(), neighbours.end()), neighbours.end());
            for (const std::uint32_t neighbour : neighbours)
            {
                offer(neighbour, move.to);
                offer(move.to, neighbour);
            }
        }
        write(result[step], limit);
    }
    return result;
}

R5ShorterIndexBuilder::R5ShorterIndexBuilder(std::vector<R5ShorterIndexSource> sources)
    : sources_(std::move(sources)), lists_(sources_.size()), thread_([this] {
        try
        {
            for (std::size_t mesh = 0; mesh != sources_.size() && !stop_; ++mesh)
                lists_[mesh] = r5_shorter_index_lists(sources_[mesh], stop_);
        }
        catch (const std::bad_alloc&)
        {
            // The other trunks stay whole.
        }
        finished_.store(true, std::memory_order_release);
    })
{
}

R5ShorterIndexBuilder::~R5ShorterIndexBuilder()
{
    stop_ = true;
    thread_.join();
}
} // namespace xray::render::r5
