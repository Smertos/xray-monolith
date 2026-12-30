// Plays effects and groups like those of particles.xr, and compares what happens
// with CParticleEffect and CParticleGroup of R4.
#include "stdafx.h"

#include "R5Particles.h"
#include "particle_core.h"
#include "particle_actions.h"
#include "particle_actions_collection.h"

#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>

namespace r5_particle_tests
{
using namespace xray::render::r5;
using enum ParticleGroupEffect::Flag;

void Require(bool condition, const std::string& message)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s\n", message.c_str());
    std::fflush(stderr);
    std::_Exit(EXIT_FAILURE);
}

bool Close(float left, float right) { return std::abs(left - right) < 1e-4f; }
bool Close(const PAPI::pVector& left, const Fvector& right)
{
    return Close(left.x, right.x) && Close(left.y, right.y) && Close(left.z, right.z);
}

// Powers of two, so that times and counts are exact.
constexpr u32 StepMs = 125;
constexpr float Step = .125f;

struct Source
{
    int particles = 1;
    // Particles for each step.
    float rate = 1.f;
    Fvector velocity = {};
    float lifetime = 100.f;
    u32 flags = 0;
};

ParticleEffectDefinition Effect(const char* name, const Source& source)
{
    ParticleEffectDefinition definition;
    definition.name = name;
    definition.flags.assign(ParticleEffectDefinition::Sprite | source.flags);
    definition.max_particles = source.particles;
    definition.update_step_ms = StepMs;

    using namespace PAPI;
    const auto point = [](const Fvector& value) {
        return pDomain(PDPoint, value.x, value.y, value.z);
    };
    PASource birth;
    birth.type = PASourceID;
    birth.m_Flags.assign(static_cast<u32>(PASource::flVertexB_tracks) |
        static_cast<u32>(ParticleAction::ALLOW_ROTATE));
    birth.position = point({0.f, 0.f, 0.f});
    birth.velocity = point(source.velocity);
    birth.rot = point({0.f, 0.f, 0.f});
    birth.size = point({.1f, .1f, .1f});
    birth.color = point({1.f, 1.f, 1.f});
    birth.alpha = 1.f;
    birth.particle_rate = source.rate / Step;
    birth.age = birth.age_sigma = 0.f;
    birth.parent_vel = pVector(0.f, 0.f, 0.f);
    birth.parent_motion = 0.f;
    PAKillOld death;
    death.type = PAKillOldID;
    death.m_Flags.zero();
    death.age_limit = source.lifetime;
    death.kill_less_than = FALSE;
    PAMove move;
    move.type = PAMoveID;
    move.m_Flags.zero();
    CMemoryWriter actions;
    actions.w_u32(3);
    for (ParticleAction* action : std::initializer_list<ParticleAction*>{&birth, &death, &move})
    {
        actions.w_u32(action->type);
        action->Save(actions);
    }
    definition.actions.assign(actions.pointer(), actions.pointer() + actions.size());
    return definition;
}

ParticleGroupEffect Entry(const char* effect, float start, float stop, u32 flags = 0,
    const char* child = "")
{
    ParticleGroupEffect entry;
    entry.effect_name = effect;
    entry.start_time = start;
    entry.stop_time = stop;
    entry.flags.assign(Enabled | flags);
    if (flags & OnPlayChild)
        entry.on_play_child_name = child;
    if (flags & OnBirthChild)
        entry.on_birth_child_name = child;
    if (flags & OnDeadChild)
        entry.on_death_child_name = child;
    return entry;
}

std::vector<ParticleGroupDefinition> Group(
    std::vector<ParticleGroupEffect> effects, float time_limit = 0.f)
{
    ParticleGroupDefinition group;
    group.name = "group";
    group.effects = std::move(effects);
    group.time_limit = time_limit;
    return {std::move(group)};
}

std::unique_ptr<ParticleSystem> Create(const ParticleLibrary& library, const char* name = "group")
{
    auto system = ParticleSystem::create(library, name);
    Require(system != nullptr, std::string(name) + " was not created");
    return system;
}

// The particles of all live effects with this name.
std::vector<PAPI::Particle> Particles(const ParticleSystem& system, const char* name)
{
    std::vector<PAPI::Particle> result;
    system.for_each_effect([&](const ParticleEffect& effect) {
        const auto particles = effect.particles();
        if (effect.playing() && effect.definition().name == name)
            result.insert(result.end(), particles.begin(), particles.end());
    });
    return result;
}

void GroupsFollowTheirTimeTable()
{
    const ParticleLibrary library({Effect("early", {}), Effect("late", {}), Effect("off", {})},
        [] {
            auto group = Group({Entry("early", 0.f, 1.f), Entry("late", .5f, 5.f, DeferredStop),
                Entry("off", 0.f, 5.f)}, 1.5f);
            group[0].effects[2].flags.set(Enabled, FALSE);
            return group;
        }());
    const auto system = Create(library);
    Require(system->time_limit() == 1.5f, "a group must report its time limit");
    system->on_frame(StepMs, nullptr);
    Require(!system->playing() && system->particle_count() == 0,
        "a group must wait until it is played");
    system->play();
    for (int step = 1; step <= 16; ++step)
    {
        system->on_frame(StepMs, nullptr);
        const float time = step * Step;
        const std::string when = " after " + std::to_string(time) + " s";
        Require(Particles(*system, "early").size() == (time < 1.f ? 1U : 0U),
            "the first effect must play until its stop time," + when);
        Require(Particles(*system, "late").size() == (time >= .5f ? 1U : 0U),
            "the second effect must wait for its start time," + when);
        Require(Particles(*system, "off").empty(), "a disabled effect must not play");
        Require(system->playing(), "a group plays while a particle lives");
    }
    system->stop(false);
    Require(!system->playing() && system->particle_count() == 0,
        "an immediate stop must remove everything");
    system->play();
    system->on_frame(StepMs, nullptr);
    Require(Particles(*system, "early").size() == 1U, "a group must start again");

    // The time limit ends the births, and the group ends with its last particle.
    const ParticleLibrary fading({Effect("fades", {.particles = 9, .lifetime = .5f})},
        Group({Entry("fades", 0.f, 9.f)}, 1.f));
    const auto fades = Create(fading);
    fades->play();
    int steps = 0;
    for (; fades->playing() && steps != 100; ++steps)
        fades->on_frame(StepMs, nullptr);
    Require(steps > 9 && steps < 16, "the time limit must end a group softly, but it took " +
        std::to_string(steps) + " steps");
}

void ParticlesStartOtherEffects()
{
    const Fvector velocity = {8.f, 0.f, 0.f};
    const Source parent = {.velocity = velocity, .lifetime = .5f};
    // Free children live on their own where the particle was.
    for (const u32 when : {static_cast<u32>(OnBirthChild), static_cast<u32>(OnDeadChild)})
    {
        auto child = Effect("child", {.lifetime = .25f,
            .flags = ParticleEffectDefinition::TimeLimit});
        child.time_limit = .25f;
        const ParticleLibrary library({Effect("parent", parent), child},
            Group({Entry("parent", 0.f, 9.f, when, "child")}));
        const auto system = Create(library);
        Fmatrix place;
        place.translate(100.f, 0.f, 0.f);
        system->update_parent(place, {}, false);
        system->set_hud(true);
        system->play();
        std::vector<float> starts;
        for (int step = 0; step != 12; ++step)
        {
            system->on_frame(StepMs, nullptr);
            for (const PAPI::Particle& particle : Particles(*system, "child"))
            {
                if (starts.empty() || starts.back() != particle.pos.x)
                    starts.push_back(particle.pos.x);
            }
            system->for_each_effect([](const ParticleEffect& effect) {
                Require(effect.hud, "a child must be drawn with the hands like its parent");
            });
        }
        // A particle lives four steps of one metre, and one more until it is removed.
        const float place_of_child = when == OnBirthChild ? 100.f : 104.f;
        Require(!starts.empty() && std::ranges::all_of(starts, [&](float start) {
                return Close(start, place_of_child); }),
            "a free child started at " + std::to_string(starts.empty() ? -1.f : starts[0]) +
                " instead of " + std::to_string(place_of_child));
        system->stop(true);
        for (int step = 0; step != 20; ++step)
            system->on_frame(StepMs, nullptr);
        std::size_t effects = 0;
        system->for_each_effect([&](const ParticleEffect&) { ++effects; });
        Require(!system->playing() && effects == 1U, "finished children must be removed");
    }

    // A related child follows its particle, and stops with it.
    const ParticleLibrary library({Effect("parent", {.particles = 3, .velocity = velocity,
            .lifetime = 1.f}), Effect("trail", {.particles = 50, .lifetime = .5f})},
        Group({Entry("parent", 0.f, 9.f, OnPlayChild, "trail")}));
    const auto system = Create(library);
    system->play();
    for (int step = 0; step != 40; ++step)
    {
        system->on_frame(StepMs, nullptr);
        const auto parents = Particles(*system, "parent");
        Require(!parents.empty(), "the parents died out");
        // The children of living particles come first, in the order of the particles.
        std::vector<std::vector<PAPI::Particle>> trails;
        system->for_each_effect([&](const ParticleEffect& effect) {
            if (effect.definition().name == "trail" && !effect.particles().empty())
                trails.emplace_back(effect.particles().begin(), effect.particles().end());
        });
        Require(trails.size() >= parents.size(), "each particle needs its own child");
        for (std::size_t index = 0; index != parents.size(); ++index)
        {
            // The parent moves by one metre per step, and the trail stays.
            for (const PAPI::Particle& particle : trails[index])
            {
                Require(Close(parents[index].pos.x - particle.pos.x, particle.age / Step - 1.f),
                    "a related child must keep its own particle when others die");
            }
        }
    }

    // A child that ends before its particle starts again only with the rewind flag.
    for (const u32 rewind : {0U, static_cast<u32>(OnPlayChildRewind)})
    {
        auto flash = Effect("flash", {.particles = 5, .lifetime = .125f,
            .flags = ParticleEffectDefinition::TimeLimit});
        flash.time_limit = .125f;
        const ParticleLibrary flashes({Effect("parent", {}), flash},
            Group({Entry("parent", 0.f, 99.f, OnPlayChild | rewind, "flash")}));
        const auto flashing = Create(flashes);
        flashing->play();
        int lit = 0;
        int dark = 0;
        for (int step = 0; step != 40; ++step)
        {
            flashing->on_frame(StepMs, nullptr);
            if (step > 10)
                ++(Particles(*flashing, "flash").empty() ? dark : lit);
        }
        // It starts again when its last particle is gone, not before.
        Require(dark != 0 && (lit != 0) == (rewind != 0), "the rewind flag was not followed");
    }
}

void BoundsHoldOnlyParticles()
{
    // A child that is born in a frame shorter than its step has no particle yet.
    auto child = Effect("child", {.flags = ParticleEffectDefinition::TimeLimit});
    child.time_limit = 1.f;
    const ParticleLibrary library({Effect("parent", {.particles = 9}), child},
        Group({Entry("parent", 0.f, 9.f, OnBirthChild, "child")}));
    for (const char* name : {"group", "parent"})
    {
        const auto system = Create(library, name);
        Fbox bounds = system->bounds();
        Require(!bounds.is_valid(), "a system must start without bounds");
        Fmatrix place;
        place.translate(100.f, 20.f, 300.f);
        system->update_parent(place, {}, false);
        system->play();
        for (int frame = 0; frame != 40; ++frame)
        {
            system->on_frame(StepMs / 2 + 1, nullptr);
            bounds = system->bounds();
            Require(bounds.is_valid() == (system->particle_count() != 0),
                "the bounds must appear with the first particle");
            if (!bounds.is_valid())
                continue;
            Fvector center;
            Fvector size;
            bounds.get_CD(center, size);
            Require(center.distance_to(place.c) < 1.f && size.magnitude() < 1.f,
                "the bounds hold more than the particles");
        }
    }
}

void ChildrenWithoutAnEndAreSkipped()
{
    for (const u32 when : {static_cast<u32>(OnBirthChild), static_cast<u32>(OnDeadChild)})
    {
        const ParticleLibrary library(
            {Effect("parent", {.particles = 9, .lifetime = .25f}), Effect("endless", {})},
            Group({Entry("parent", 0.f, 99.f, when, "endless")}));
        const auto system = Create(library);
        system->play();
        for (int step = 0; step != 40; ++step)
            system->on_frame(StepMs, nullptr);
        std::size_t effects = 0;
        system->for_each_effect([&](const ParticleEffect&) { ++effects; });
        Require(effects == 1U && !Particles(*system, "parent").empty(),
            "children without a time limit must not pile up");
    }
}

// A floor at the height 0, and a request for objects.
bool asked_for_objects = false;
bool Floor(const Fvector& origin, const Fvector& direction, float distance, bool objects,
    Fvector& normal)
{
    asked_for_objects = objects;
    if (direction.y >= 0.f || origin.y < 0.f || origin.y + direction.y * distance > 0.f)
        return false;
    normal.set(0.f, 1.f, 0.f);
    return true;
}

void ParticlesCollideWithTheLevel()
{
    constexpr u32 Collision = ParticleEffectDefinition::Collision;
    const auto run = [](u32 flags, const Fvector& velocity, float height, int steps) {
        auto definition = Effect("falls", {.velocity = velocity, .flags = flags});
        definition.collision_one_minus_friction = .5f;
        definition.collision_resilience = .25f;
        definition.collision_square_cutoff = 4.f;
        const ParticleLibrary library({definition}, {});
        const auto system = Create(library, "falls");
        Fmatrix place;
        place.translate(0.f, height, 0.f);
        system->update_parent(place, {}, false);
        system->play();
        std::vector<std::vector<PAPI::Particle>> states;
        for (int step = 0; step != steps; ++step)
        {
            system->on_frame(StepMs, Floor);
            states.push_back(Particles(*system, "falls"));
        }
        return states;
    };
    // One metre per step: the third step would end at -0.5 m.
    const Fvector falling = {8.f, -8.f, 0.f};
    auto states = run(Collision, falling, 2.5f, 3);
    Require(Close(states[1][0].pos, {2.f, .5f, 0.f}), "a particle must fall freely above ground");
    Require(!asked_for_objects, "only some effects collide with objects");
    // R4 reflects from the start of the step, not from the ground.
    Require(Close(states[2][0].vel, {4.f, 2.f, 0.f}) && Close(states[2][0].pos, {2.5f, .75f, 0.f}),
        "a particle must bounce with friction and resilience");
    states = run(Collision, {1.f, -8.f, 0.f}, 2.5f, 3);
    Require(Close(states[2][0].vel, {1.f, 2.f, 0.f}), "slow particles slide without friction");
    states = run(0, falling, 2.5f, 3);
    Require(Close(states[2][0].pos, {3.f, -.5f, 0.f}), "other effects fall through the ground");
    states = run(Collision | ParticleEffectDefinition::CollisionDelete, falling, 2.5f, 3);
    Require(states[1].size() == 1U && states[2].empty(), "a hit must remove these particles");
    run(Collision | ParticleEffectDefinition::DynamicCollision, falling, 2.5f, 1);
    Require(asked_for_objects, "the effect must collide with objects");
}

void ParticlesStartWithRandomFrames()
{
    const auto run = [](u32 flags) {
        auto definition = Effect("sheet", {.particles = 400, .rate = 400.f,
            .flags = ParticleEffectDefinition::Framed | flags});
        definition.frame.frame_count = 4;
        // Half a frame for each step.
        definition.frame.speed = 4.f;
        const ParticleLibrary library({definition}, {});
        const auto system = Create(library, "sheet");
        system->play();
        system->on_frame(StepMs, nullptr);
        std::multiset<int> frames;
        for (const PAPI::Particle& particle : Particles(*system, "sheet"))
            frames.insert(particle.frame);
        Require(frames.size() == 400U, "the particles were not born");
        return frames;
    };
    using enum ParticleEffectDefinition::Flag;
    std::multiset<int> frames = run(0);
    Require(frames.count(0) == 400U, "without a flag all particles start with the first frame");
    frames = run(RandomFrame);
    for (int frame = 0; frame != 4; ++frame)
        Require(frames.count(frame * 255) > 50U, "each frame must be a start");
    frames = run(Animated);
    Require(frames.count(127) == 400U, "an animation must run forwards");
    frames = run(Animated | RandomPlayback);
    Require(frames.count(127) > 120U && frames.count(892) > 120U,
        "half of the particles must run backwards");
}
// The game goes on without an effect that does not exist.
void UnknownEffectsShowNothingAndEnd()
{
    const ParticleLibrary library({}, {});
    Require(!ParticleSystem::create(library, "a\\typo"), "an unknown effect was found");
    const auto system = ParticleSystem::create_empty("a\\typo");
    // The game searches for running effects by name, and removes those with a limit.
    Require(system->name() == "a\\typo" && system->time_limit() > 0.f && !system->playing(),
        "wrong state before the start");
    const auto end = [&] {
        for (int step = 0; step != 10; ++step)
            system->on_frame(StepMs, nullptr);
        Require(!system->playing(), "the effect did not end");
    };
    Fmatrix place;
    place.translate(1.f, 2.f, 3.f);
    system->update_parent(place, {}, true);
    system->set_hud(true);
    system->play();
    Require(system->playing() && system->particle_count() == 0U, "wrong state after the start");
    end();
    Fbox bounds = system->bounds();
    Require(bounds.is_valid() && bounds.contains(place.c), "wrong place");
    system->play();
    system->stop(true);
    end();
    system->play();
    system->stop(false);
    Require(!system->playing(), "the effect did not stop");
}
} // namespace r5_particle_tests

int R5ParticleTests(int, char**)
{
    using namespace r5_particle_tests;
    Core._initialize("r5_particle_tests", nullptr, FALSE);
    GroupsFollowTheirTimeTable();
    ParticlesStartOtherEffects();
    BoundsHoldOnlyParticles();
    ChildrenWithoutAnEndAreSkipped();
    ParticlesCollideWithTheLevel();
    ParticlesStartWithRandomFrames();
    UnknownEffectsShowNothingAndEnd();
    return EXIT_SUCCESS;
}
