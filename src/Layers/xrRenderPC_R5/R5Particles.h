#pragma once

#include "R5ParticleDefinitions.h"

#include "../../xrParticles/psystem.h"

#include <memory>
#include <span>
#include <vector>

namespace xray::render::r5
{
// Finds the normal of the first surface of the level on a ray, and of objects if
// asked.
using ParticleRay = bool (*)(const Fvector& origin, const Fvector& direction, float distance,
    bool objects, Fvector& normal);

class ParticleGroupItem;

// CParticleEffect of R4: one action list with its particles.
class ParticleEffect final
{
public:
    explicit ParticleEffect(const ParticleEffectDefinition& definition,
        ParticleGroupItem* item = nullptr);
    ~ParticleEffect();
    ParticleEffect(const ParticleEffect&) = delete;
    ParticleEffect& operator=(const ParticleEffect&) = delete;

    void play();
    // A deferred stop only ends the birth of particles.
    void stop(bool deferred);
    void update_parent(const Fmatrix& transform, const Fvector& velocity, bool moves_particles);
    void on_frame(u32 elapsed_ms, ParticleRay ray);

    const ParticleEffectDefinition& definition() const noexcept { return definition_; }
    std::span<PAPI::Particle> particles() const;
    bool playing() const noexcept { return playing_; }
    // Invalid until the first particle, like the next one.
    const Fbox& bounds() const noexcept { return bounds_; }
    // Particles that do not move with their parent are in world space.
    bool moves_particles() const noexcept { return moves_particles_; }
    const Fmatrix& parent() const noexcept { return parent_; }

    bool hud = false;

private:
    static void born(void* effect, u32, PAPI::Particle& particle, u32 index);
    static void died(void* effect, u32, PAPI::Particle& particle, u32 index);
    void collide(ParticleRay ray);

    const ParticleEffectDefinition& definition_;
    ParticleGroupItem* const item_;
    const int particles_;
    const int actions_;
    u32 remaining_ms_ = 0;
    float time_limit_ = 0.f;
    bool playing_ = false;
    bool stopping_ = false;
    bool moves_particles_ = false;
    Fmatrix parent_ = Fidentity;
    Fvector position_ = {};
    Fbox bounds_ = {};
};

// CParticleGroup::SItem of R4: an effect, and those that its particles start.
class ParticleGroupItem final
{
public:
    ParticleGroupItem(const ParticleGroupEffect& source, const ParticleLibrary& library);
    // The effect points here.
    ParticleGroupItem(const ParticleGroupItem&) = delete;
    ParticleGroupItem& operator=(const ParticleGroupItem&) = delete;

    void stop(bool deferred);
    void on_frame(u32 elapsed_ms, ParticleRay ray, Fbox& bounds, bool& playing);
    void particle_born(const PAPI::Particle& particle);
    void particle_died(const PAPI::Particle& particle, u32 index);

    const ParticleGroupEffect& source;
    std::unique_ptr<ParticleEffect> effect;
    // One for each particle, in the same order.
    std::vector<std::unique_ptr<ParticleEffect>> related;
    std::vector<std::unique_ptr<ParticleEffect>> free;

private:
    std::unique_ptr<ParticleEffect> start_child(
        const ParticleEffectDefinition& definition, const PAPI::Particle& particle) const;

    const ParticleEffectDefinition* on_play_ = nullptr;
    const ParticleEffectDefinition* on_birth_ = nullptr;
    const ParticleEffectDefinition* on_death_ = nullptr;
};

// What the engine plays by name: a single effect or a group.
class ParticleSystem final
{
public:
    // Null for an unknown name.
    static std::unique_ptr<ParticleSystem> create(const ParticleLibrary& library, LPCSTR name);
    // Stands for an unknown name: shows nothing and soon ends.
    static std::unique_ptr<ParticleSystem> create_empty(LPCSTR name);

    void play();
    void stop(bool deferred);
    void update_parent(const Fmatrix& transform, const Fvector& velocity, bool moves_particles);
    void on_frame(u32 elapsed_ms, ParticleRay ray);

    const shared_str& name() const noexcept { return name_; }
    bool playing() const noexcept { return effect_ ? effect_->playing() : playing_; }
    const Fbox& bounds() const noexcept { return effect_ ? effect_->bounds() : bounds_; }
    // Negative for a single effect without a limit.
    float time_limit() const noexcept;
    u32 particle_count() const;
    bool hud() const noexcept;
    void set_hud(bool hud) noexcept;

    // In the order in which R4 draws them.
    template <typename Function>
    void for_each_effect(Function function) const
    {
        if (effect_)
            function(*effect_);
        for (const auto& item : items_)
        {
            function(*item->effect);
            for (const auto& child : item->related)
                function(*child);
            for (const auto& child : item->free)
                function(*child);
        }
    }

private:
    shared_str name_;
    std::unique_ptr<ParticleEffect> effect_;
    const ParticleGroupDefinition* group_ = nullptr;
    // The enabled effects of the group.
    std::vector<std::unique_ptr<ParticleGroupItem>> items_;
    float time_ = 0.f;
    bool playing_ = false;
    bool stopping_ = false;
    Fvector position_ = {};
    Fbox bounds_ = {};
};
} // namespace xray::render::r5
