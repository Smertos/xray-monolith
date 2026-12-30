#include "R5OrderedDraws.h"
#include "R5WorldQueue.h"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <string_view>
#include <vector>

namespace r5_world_queue_tests
{
using namespace xray::render::r5;

struct Draw
{
    std::string_view name;
    // Only some draws have one, as the buffers of a skinned draw.
    std::optional<int> extra;
};
using Queue = R5WorldQueue<Draw>;

struct Object
{
    std::string_view name;
    R5OptimizedGeometry geometry;
    bool no_shadow = false;
    std::optional<int> extra = {};
    // A part of it that casts no shadow.
    std::string_view glass = {};
};

constexpr Object House{"house", {.volume = 6000, .distance = 30, .is_static = true}};
constexpr Object Lamp{"lamp", {.volume = 1, .distance = 5}, true};
constexpr Object Stalker{"stalker", {.volume = 5, .distance = 100}, false, 7};
constexpr Object Bottle{"bottle", {.volume = .5f, .distance = 45}};
constexpr Object Car{"car", {.volume = 20, .distance = 10}, false, {}, "window"};

struct Expected
{
    std::string_view name;
    R5GeometryUse use;
    std::optional<int> extra;
    bool operator==(const Expected&) const = default;
};
constexpr R5GeometryUse Both{true, true};
constexpr R5GeometryUse Camera{true, false};
constexpr R5GeometryUse Shadows{false, true};

struct Frame
{
    const char* name;
    std::vector<Object> seen;
    std::vector<Object> unseen;
    std::vector<Expected> expected;
};

// As the renderer walks an object and its parts.
template <class Parts>
void collect_part(Queue& queue, const R5GeometryUse& own_use, Parts&& parts)
{
    const Queue::UseScope scope(queue, own_use);
    if (queue.use().camera || queue.use().shadows)
        parts();
}

void collect(Queue& queue, const Object& object)
{
    R5GeometryUse own_use = r5_geometry_use({}, object.geometry);
    own_use.limit({.shadows = !object.no_shadow});
    collect_part(queue, own_use, [&] {
        if (!object.glass.empty())
            collect_part(queue, {.shadows = false}, [&] { queue.push({object.glass, {}}); });
        queue.push({object.name, object.extra});
    });
}

std::vector<Expected> run(Queue& queue, const Frame& frame)
{
    for (const Object& object : frame.seen)
        collect(queue, object);
    {
        const Queue::UseScope only_shadows(queue, {.camera = false});
        for (const Object& object : frame.unseen)
            collect(queue, object);
    }
    std::vector<Expected> result;
    for (const Queue::Entry& draw : queue)
        result.push_back({draw.name, draw.use, draw.extra});
    queue.clear();
    return result;
}

bool every_frame_starts_anew()
{
    // The player turns around and back, so that the same places of the queue
    // hold seen draws, unseen ones, and ones without a shadow in turn.
    const std::vector<Frame> frames = {
        {"ahead", {House, Lamp, Car}, {Stalker, Bottle},
            {{"house", Both, {}}, {"lamp", Camera, {}}, {"window", Camera, {}},
                {"car", Both, {}}, {"bottle", Shadows, {}}}},
        {"behind", {Stalker, Bottle}, {House, Lamp, Car},
            {{"stalker", Camera, 7}, {"bottle", Shadows, {}}, {"house", Shadows, {}},
                {"car", Shadows, {}}}},
        {"only casters", {}, {Car, House, Bottle},
            {{"car", Shadows, {}}, {"house", Shadows, {}}, {"bottle", Shadows, {}}}},
        {"only seen ones", {Car, House}, {},
            {{"window", Camera, {}}, {"car", Both, {}}, {"house", Both, {}}}},
        {"nothing", {}, {}, {}},
    };
    Queue queue(16);
    for (int round = 0; round != 3; ++round)
    {
        for (const Frame& frame : frames)
        {
            if (run(queue, frame) != frame.expected)
            {
                std::cerr << "FAIL: wrong draws in the frame '" << frame.name << "', round "
                          << round << '\n';
                return false;
            }
        }
    }
    return true;
}

bool only_the_glowing_parts_cast_no_shadow()
{
    struct Part
    {
        std::string_view name;
        std::string_view shader;
    };
    // Of komp_monitor, transiver, table_lamp_01, and light_white_glass, which is a bulb alone.
    const std::vector<Part> parts = {{"monitor", "models\\model"}, {"screen", "models\\selflightl"},
        {"transceiver", "models\\model"}, {"dial", "models\\selflightl"},
        {"table lamp", "models\\model"}, {"its light", "models\\selflight"},
        {"detector", "models\\model"}, {"its display", "models\\selflight_det"},
        {"bulb", "models\\selflight"}};
    Queue queue(16);
    const auto collect_all = [&] {
        for (const Part& part : parts)
        {
            collect_part(queue, {.shadows = !r4_emissive_recipe(part.shader)},
                [&] { queue.push({part.name, {}}); });
        }
        std::vector<Expected> result;
        for (const Queue::Entry& draw : queue)
            result.push_back({draw.name, draw.use, draw.extra});
        queue.clear();
        return result;
    };
    const std::vector<Expected> seen = {{"monitor", Both, {}}, {"screen", Camera, {}},
        {"transceiver", Both, {}}, {"dial", Camera, {}}, {"table lamp", Both, {}},
        {"its light", Camera, {}}, {"detector", Both, {}}, {"its display", Camera, {}},
        {"bulb", Camera, {}}};
    // What is not in view comes in for the shadow maps alone, so nothing of the bulb is left
    // that could move there.
    const std::vector<Expected> unseen = {{"monitor", Shadows, {}}, {"transceiver", Shadows, {}},
        {"table lamp", Shadows, {}}, {"detector", Shadows, {}}};
    const bool in_view = collect_all() == seen;
    const Queue::UseScope only_shadows(queue, {.camera = false});
    if (in_view && collect_all() == unseen)
        return true;
    std::cerr << "FAIL: a glowing part casts a shadow, or takes that of its model away\n";
    return false;
}

bool a_full_queue_takes_no_more()
{
    Queue queue(2);
    const bool taken = queue.push({"a", {}}) && !queue.full() && queue.push({"b", {}});
    const Draw* const first = &queue[0];
    if (!taken || !queue.full() || queue.push({"c", {}}) || queue.size() != 2 ||
        queue.back().name != "b")
    {
        std::cerr << "FAIL: the queue does not keep its limit\n";
        return false;
    }
    queue.clear();
    // The renderer keeps references while it collects.
    if (queue.full() || queue.size() != 0 || !queue.push({"d", {}}) || &queue[0] != first)
    {
        std::cerr << "FAIL: a cleared queue is not usable\n";
        return false;
    }
    return true;
}
} // namespace r5_world_queue_tests

int R5WorldQueueTests(int, char**)
{
    using namespace r5_world_queue_tests;
    return every_frame_starts_anew() && only_the_glowing_parts_cast_no_shadow() &&
            a_full_queue_takes_no_more() ? EXIT_SUCCESS : EXIT_FAILURE;
}
