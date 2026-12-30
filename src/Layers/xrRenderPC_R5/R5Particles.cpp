#include "../../xrEngine/stdafx.h"
#include "R5Particles.h"

#include <algorithm>
#include <utility>

namespace xray::render::r5
{
namespace
{
void set_empty_bounds(Fbox& bounds, const Fvector& position)
{
    bounds.set(position, position);
    bounds.grow(EPS_L);
}
} // namespace

ParticleEffect::ParticleEffect(
    const ParticleEffectDefinition& definition, ParticleGroupItem* item)
    : definition_(definition), item_(item),
      particles_(PAPI::ParticleManager()->CreateEffect(1)),
      actions_(PAPI::ParticleManager()->CreateActionList()), time_limit_(definition.time_limit)
{
    IReader reader(const_cast<std::uint8_t*>(definition.actions.data()),
        static_cast<int>(definition.actions.size()));
    PAPI::ParticleManager()->LoadActions(actions_, reader);
    PAPI::ParticleManager()->SetMaxParticles(particles_, definition.max_particles);
    PAPI::ParticleManager()->SetCallback(particles_, born, died, this, 0);
    bounds_.invalidate();
}

ParticleEffect::~ParticleEffect()
{
    PAPI::ParticleManager()->DestroyEffect(particles_);
    PAPI::ParticleManager()->DestroyActionList(actions_);
}

void ParticleEffect::play()
{
    stopping_ = false;
    playing_ = true;
    PAPI::ParticleManager()->PlayEffect(particles_, actions_);
}

void ParticleEffect::stop(bool deferred)
{
    PAPI::ParticleManager()->StopEffect(particles_, actions_, deferred);
    if (deferred)
        stopping_ = true;
    else
        playing_ = false;
}

void ParticleEffect::update_parent(
    const Fmatrix& transform, const Fvector& velocity, bool moves_particles)
{
    moves_particles_ = moves_particles;
    if (moves_particles)
        parent_ = transform;
    else
    {
        position_ = transform.c;
        PAPI::ParticleManager()->Transform(actions_, transform, velocity);
    }
}

std::span<PAPI::Particle> ParticleEffect::particles() const
{
    PAPI::Particle* particles = nullptr;
    u32 count = 0;
    PAPI::ParticleManager()->GetParticles(particles_, particles, count);
    return {particles, count};
}

void ParticleEffect::on_frame(u32 elapsed_ms, ParticleRay ray)
{
    if (!playing_)
    {
        set_empty_bounds(bounds_, position_);
        return;
    }
    const u32 step_ms = definition_.step_ms();
    const float step_seconds = definition_.step_seconds();
    remaining_ms_ += elapsed_ms;
    // More steps would slow the game down further after a long frame.
    int steps = static_cast<int>(std::min(remaining_ms_ / step_ms, 3u));
    remaining_ms_ %= step_ms;
    for (; steps != 0; --steps)
    {
        if (definition_.flags.is(ParticleEffectDefinition::TimeLimit) && !stopping_)
        {
            time_limit_ -= step_seconds;
            if (time_limit_ < 0.f)
            {
                time_limit_ = definition_.time_limit;
                stop(true);
                break;
            }
        }
        PAPI::ParticleManager()->Update(particles_, actions_, step_seconds);
        if (definition_.flags.is(
                ParticleEffectDefinition::Framed | ParticleEffectDefinition::Animated))
        {
            const auto animated = particles();
            definition_.animate(animated.data(), static_cast<u32>(animated.size()),
                step_seconds);
        }
        if (ray && definition_.flags.is(ParticleEffectDefinition::Collision))
            collide(ray);

        const auto alive = particles();
        if (!alive.empty())
        {
            bounds_.invalidate();
            float size = 0.f;
            for (const PAPI::Particle& particle : alive)
            {
                bounds_.modify(Fvector{particle.pos.x, particle.pos.y, particle.pos.z});
                size = std::max({size, particle.size.x, particle.size.y, particle.size.z});
            }
            bounds_.grow(size);
        }
        else if (stopping_)
        {
            playing_ = stopping_ = false;
            break;
        }
    }
}

// OnEffectParticleBirth and OnGroupParticleBirth of R4.
void ParticleEffect::born(void* effect, u32, PAPI::Particle& particle, u32)
{
    const ParticleEffect& self = *static_cast<ParticleEffect*>(effect);
    const ParticleEffectDefinition& definition = self.definition_;
    using enum ParticleEffectDefinition::Flag;
    if (definition.flags.is(RandomFrame))
    {
        particle.frame =
            static_cast<u16>(iFloor(::Random.randI(definition.frame.frame_count) * 255.f));
    }
    if (definition.flags.is(Animated) && definition.flags.is(RandomPlayback) && ::Random.randI(2))
        particle.flags.set(PAPI::Particle::ANIMATE_CCW, TRUE);
    if (self.item_)
        self.item_->particle_born(particle);
}

void ParticleEffect::died(void* effect, u32, PAPI::Particle& particle, u32 index)
{
    if (ParticleGroupItem* item = static_cast<ParticleEffect*>(effect)->item_)
        item->particle_died(particle, index);
}

// CPEDef::ExecuteCollision of R4.
void ParticleEffect::collide(ParticleRay ray)
{
    const bool objects = definition_.flags.is(ParticleEffectDefinition::DynamicCollision);
    const std::span<PAPI::Particle> all = particles();
    // Backwards, because the last particle takes the place of a removed one.
    for (std::size_t index = all.size(); index-- != 0;)
    {
        PAPI::Particle& particle = all[index];
        // A particle that bounces can hit a second surface in the same step.
        for (int pick = 0; pick != 2; ++pick)
        {
            const Fvector origin = {particle.posB.x, particle.posB.y, particle.posB.z};
            Fvector direction = {particle.pos.x, particle.pos.y, particle.pos.z};
            direction.sub(origin);
            const float distance = direction.magnitude();
            if (distance < EPS)
            {
                particle.pos = particle.posB;
                break;
            }
            direction.div(distance);
            Fvector surface;
            if (!ray(origin, direction, distance, objects, surface))
                break;
            if (definition_.flags.is(ParticleEffectDefinition::CollisionDelete))
            {
                PAPI::ParticleManager()->RemoveParticle(particles_, static_cast<int>(index));
                break;
            }
            const PAPI::pVector normal(surface.x, surface.y, surface.z);
            const PAPI::pVector across(normal * (particle.vel * normal));
            const PAPI::pVector along(particle.vel - across);
            // Slow particles slide without friction.
            const float friction = along.length2() <= definition_.collision_square_cutoff ?
                1.f : definition_.collision_one_minus_friction;
            particle.vel = along * friction - across * definition_.collision_resilience;
            particle.pos = particle.posB + particle.vel * definition_.step_seconds();
        }
    }
}

ParticleGroupItem::ParticleGroupItem(
    const ParticleGroupEffect& source, const ParticleLibrary& library)
    : source(source)
{
    const auto child = [&](ParticleGroupEffect::Flag flag, const shared_str& name) {
        return source.flags.is(flag) ? library.find_effect(name.c_str()) : nullptr;
    };
    on_play_ = child(ParticleGroupEffect::OnPlayChild, source.on_play_child_name);
    on_birth_ = child(ParticleGroupEffect::OnBirthChild, source.on_birth_child_name);
    on_death_ = child(ParticleGroupEffect::OnDeadChild, source.on_death_child_name);
    if (const ParticleEffectDefinition* definition =
            library.find_effect(source.effect_name.c_str()))
    {
        effect = std::make_unique<ParticleEffect>(*definition, this);
    }
}

std::unique_ptr<ParticleEffect> ParticleGroupItem::start_child(
    const ParticleEffectDefinition& definition, const PAPI::Particle& particle) const
{
    auto child = std::make_unique<ParticleEffect>(definition);
    child->hud = effect->hud;
    Fvector velocity = {particle.pos.x - particle.posB.x, particle.pos.y - particle.posB.y,
        particle.pos.z - particle.posB.z};
    velocity.div(definition.step_seconds());
    Fmatrix transform = Fidentity;
    Fvector position = {particle.pos.x, particle.pos.y, particle.pos.z};
    if (effect->moves_particles())
    {
        transform = effect->parent();
        transform.transform_dir(velocity);
        transform.transform_tiny(position);
    }
    transform.c = position;
    child->play();
    child->update_parent(transform, velocity, false);
    return child;
}

void ParticleGroupItem::particle_born(const PAPI::Particle& particle)
{
    if (on_birth_)
        free.push_back(start_child(*on_birth_, particle));
    if (on_play_)
        related.push_back(start_child(*on_play_, particle));
}

void ParticleGroupItem::particle_died(const PAPI::Particle& particle, u32 index)
{
    if (on_play_)
    {
        // The particles close the gap in the same way.
        std::swap(related[index], related.back());
        related.back()->stop(true);
        free.push_back(std::move(related.back()));
        related.pop_back();
    }
    if (on_death_)
        free.push_back(start_child(*on_death_, particle));
}

void ParticleGroupItem::stop(bool deferred)
{
    effect->stop(deferred);
    if (!deferred)
    {
        related.clear();
        free.clear();
        return;
    }
    for (const auto& child : related)
        child->stop(true);
    for (const auto& child : free)
        child->stop(true);
}

void ParticleGroupItem::on_frame(u32 elapsed_ms, ParticleRay ray, Fbox& bounds, bool& playing)
{
    const auto advance = [&](ParticleEffect& advanced) {
        advanced.on_frame(elapsed_ms, ray);
        if (!advanced.playing())
            return false;
        playing = true;
        // An effect can play for some frames before its first particle.
        if (Fbox box = advanced.bounds(); box.is_valid())
            bounds.merge(box);
        return true;
    };
    if (advance(*effect) && on_play_)
    {
        const auto particles = effect->particles();
        VERIFY(particles.size() == related.size());
        for (std::size_t index = 0; index != related.size(); ++index)
        {
            const PAPI::Particle& particle = particles[index];
            Fmatrix transform;
            transform.translate(particle.pos.x, particle.pos.y, particle.pos.z);
            Fvector velocity = {particle.pos.x - particle.posB.x,
                particle.pos.y - particle.posB.y, particle.pos.z - particle.posB.z};
            velocity.div(on_play_->step_seconds());
            related[index]->update_parent(transform, velocity, false);
        }
    }
    for (const auto& child : related)
    {
        if (!advance(*child) && source.flags.is(ParticleGroupEffect::OnPlayChildRewind))
            child->play();
    }
    std::erase_if(free, [&](const auto& child) { return !advance(*child); });
}

std::unique_ptr<ParticleSystem> ParticleSystem::create(
    const ParticleLibrary& library, LPCSTR name)
{
    auto system = std::make_unique<ParticleSystem>();
    if (const ParticleEffectDefinition* effect = library.find_effect(name))
    {
        system->name_ = effect->name;
        system->effect_ = std::make_unique<ParticleEffect>(*effect);
        return system;
    }
    system->group_ = library.find_group(name);
    if (!system->group_)
        return nullptr;
    system->name_ = system->group_->name;
    for (const ParticleGroupEffect& source : system->group_->effects)
    {
        if (!source.flags.is(ParticleGroupEffect::Enabled))
            continue;
        auto item = std::make_unique<ParticleGroupItem>(source, library);
        if (!item->effect)
            return nullptr;
        system->items_.push_back(std::move(item));
    }
    system->bounds_.invalidate();
    return system;
}

std::unique_ptr<ParticleSystem> ParticleSystem::create_empty(LPCSTR name)
{
    // The game removes an effect only if it has a limit.
    static const ParticleGroupDefinition nothing = {.time_limit = .1f};
    auto system = std::make_unique<ParticleSystem>();
    system->name_ = name;
    system->group_ = &nothing;
    system->bounds_.invalidate();
    return system;
}

void ParticleSystem::play()
{
    if (effect_)
        return effect_->play();
    // The effects start when their time comes.
    time_ = 0.f;
    stopping_ = false;
    playing_ = true;
}

void ParticleSystem::stop(bool deferred)
{
    if (effect_)
        return effect_->stop(deferred);
    if (deferred)
        stopping_ = true;
    else
        playing_ = false;
    for (const auto& item : items_)
        item->stop(deferred);
}

void ParticleSystem::update_parent(
    const Fmatrix& transform, const Fvector& velocity, bool moves_particles)
{
    if (effect_)
        return effect_->update_parent(transform, velocity, moves_particles);
    position_ = transform.c;
    for (const auto& item : items_)
        item->effect->update_parent(transform, velocity, moves_particles);
}

// CParticleGroup::OnFrame of R4.
void ParticleSystem::on_frame(u32 elapsed_ms, ParticleRay ray)
{
    if (effect_)
        return effect_->on_frame(elapsed_ms, ray);
    if (!playing_)
    {
        set_empty_bounds(bounds_, position_);
        return;
    }
    const float next = time_ + static_cast<float>(elapsed_ms) / 1000.f;
    const auto reached = [&](float moment) { return time_ <= moment && next >= moment; };
    for (const auto& item : items_)
    {
        if (item->effect->playing())
        {
            if (reached(item->source.stop_time))
                item->stop(item->source.flags.is(ParticleGroupEffect::DeferredStop));
        }
        else if (!stopping_ && reached(item->source.start_time))
            item->effect->play();
    }
    time_ = next;
    if (group_->time_limit > 0.f && time_ > group_->time_limit && !stopping_)
        stop(true);

    bool playing = false;
    Fbox bounds;
    bounds.invalidate();
    for (const auto& item : items_)
        item->on_frame(elapsed_ms, ray, bounds, playing);
    if (stopping_ && !playing)
        playing_ = stopping_ = false;
    if (bounds.is_valid())
        bounds_ = bounds;
}

float ParticleSystem::time_limit() const noexcept
{
    if (!effect_)
        return group_->time_limit;
    const ParticleEffectDefinition& definition = effect_->definition();
    return definition.flags.is(ParticleEffectDefinition::TimeLimit) ? definition.time_limit : -1.f;
}

u32 ParticleSystem::particle_count() const
{
    u32 count = 0;
    for_each_effect([&](const ParticleEffect& effect) {
        count += static_cast<u32>(effect.particles().size());
    });
    return count;
}

bool ParticleSystem::hud() const noexcept
{
    return effect_ ? effect_->hud : !items_.empty() && items_.front()->effect->hud;
}

void ParticleSystem::set_hud(bool hud) noexcept
{
    if (effect_)
        effect_->hud = hud;
    for (const auto& item : items_)
        item->effect->hud = hud;
}
} // namespace xray::render::r5
