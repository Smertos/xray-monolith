#ifdef XR_MODULES
#include <math.h>
#include "xrModules.h"
#include "macros/imgui.h"
import std.compat;
import xr.cdb2;
import xr.core;
import xr.r53;
#endif
#ifndef XR_MODULES
#include "../../xrEngine/stdafx.h"
#include "R5ParticleDefinitions.h"

#include "../../xrParticles/psystem.h"
#endif

#include <algorithm>
#include <cmath>
#include <limits>

extern float ps_particle_update_coeff;

namespace xray::render::r5
{
namespace
{
constexpr u16 particle_library_version = 1;
constexpr u16 particle_effect_version = 1;
constexpr u16 particle_group_version = 3;

constexpr u32 library_version_chunk = 1;
constexpr u32 effect_library_chunk = 3;
constexpr u32 group_library_chunk = 4;

constexpr u32 effect_version_chunk = 1;
constexpr u32 effect_name_chunk = 2;
constexpr u32 effect_data_chunk = 3;
constexpr u32 effect_actions_chunk = 4;
constexpr u32 effect_flags_chunk = 5;
constexpr u32 effect_frame_chunk = 6;
constexpr u32 effect_sprite_chunk = 7;
constexpr u32 effect_time_limit_chunk = 8;
constexpr u32 effect_collision_chunk = 0x21;
constexpr u32 effect_velocity_scale_chunk = 0x22;
constexpr u32 effect_align_to_path_chunk = 0x25;

constexpr u32 group_version_chunk = 1;
constexpr u32 group_name_chunk = 2;
constexpr u32 group_flags_chunk = 3;
constexpr u32 group_effects_chunk = 4;
constexpr u32 group_time_limit_chunk = 5;

template <typename Definition>
bool definition_name_less(const Definition& left, const Definition& right) noexcept
{
    return xr_strcmp(left.name.c_str(), right.name.c_str()) < 0;
}

template <typename Definition>
const Definition* find_definition(
    const std::vector<Definition>& definitions, LPCSTR name) noexcept
{
    if (!name)
        return nullptr;
    const auto found = std::lower_bound(definitions.begin(), definitions.end(), name,
        [](const Definition& definition, LPCSTR candidate)
        { return xr_strcmp(definition.name.c_str(), candidate) < 0; });
    return found != definitions.end() && xr_strcmp(found->name.c_str(), name) == 0
        ? &*found : nullptr;
}
} // namespace

void ParticleFrame::calculate_texcoords(
    int frame_index, Fvector2& top_left, Fvector2& bottom_right) const noexcept
{
    const int columns = std::max(frame_columns, 1);
    const int frames = std::max(frame_count, 1);
    frame_index = std::clamp(frame_index, 0, frames - 1);
    top_left.x = static_cast<float>(frame_index % columns) * texture_size.x;
    top_left.y = static_cast<float>(frame_index / columns) * texture_size.y;
    bottom_right.x = top_left.x + texture_size.x;
    bottom_right.y = top_left.y + texture_size.y;
}

bool ParticleEffectDefinition::load(IReader& reader) noexcept
{
    try
    {
        if (!reader.find_chunk(effect_version_chunk) ||
            reader.r_u16() != particle_effect_version ||
            !reader.find_chunk(effect_name_chunk))
        {
            return false;
        }
        reader.r_stringZ(name);
        if (!reader.find_chunk(effect_data_chunk))
            return false;
        max_particles = static_cast<int>(reader.r_u32());

        const u32 action_size = reader.find_chunk(effect_actions_chunk);
        if (action_size == 0 || action_size > static_cast<u32>(std::numeric_limits<int>::max()))
            return false;
        actions.resize(action_size);
        reader.r(actions.data(), static_cast<int>(action_size));

        if (!reader.r_chunk(effect_flags_chunk, &flags))
            return false;
        if (flags.is(Sprite))
        {
            if (!reader.find_chunk(effect_sprite_chunk))
                return false;
            reader.r_stringZ(shader_name);
            reader.r_stringZ(texture_name);
        }
        if (flags.is(Framed))
        {
            const u32 frame_size = reader.find_chunk(effect_frame_chunk);
            if (frame_size != sizeof(frame))
                return false;
            reader.r(&frame, sizeof(frame));
        }
        if (flags.is(TimeLimit))
        {
            if (!reader.find_chunk(effect_time_limit_chunk))
                return false;
            time_limit = reader.r_float();
        }
        if (flags.is(Collision))
        {
            if (!reader.find_chunk(effect_collision_chunk))
                return false;
            collision_one_minus_friction = reader.r_float();
            collision_resilience = reader.r_float();
            collision_square_cutoff = reader.r_float();
        }
        if (flags.is(VelocityScale))
        {
            if (!reader.find_chunk(effect_velocity_scale_chunk))
                return false;
            reader.r_fvector3(velocity_scale);
        }
        if (flags.is(AlignToPath) && reader.find_chunk(effect_align_to_path_chunk))
            reader.r_fvector3(align_default_rotation);
        return max_particles >= 0 && std::isfinite(time_limit) &&
               frame.frame_columns > 0 && frame.frame_count > 0;
    }
    catch (...)
    {
        return false;
    }
}

u32 ParticleEffectDefinition::step_ms() const noexcept
{
    return std::max(1u, static_cast<u32>(update_step_ms * ps_particle_update_coeff));
}

float ParticleEffectDefinition::step_seconds() const noexcept
{
    return static_cast<float>(update_step_ms) / 1000.f * ps_particle_update_coeff;
}

void ParticleEffectDefinition::animate(
    PAPI::Particle* particles, u32 count, float elapsed_seconds) const noexcept
{
    if (!particles || frame.frame_count <= 0)
        return;
    const float speed = frame.speed * elapsed_seconds;
    for (u32 index = 0; index != count; ++index)
    {
        PAPI::Particle& particle = particles[index];
        float value = static_cast<float>(particle.frame) / 255.f +
            (particle.flags.is(PAPI::Particle::ANIMATE_CCW) ? -speed : speed);
        value = std::fmod(value, static_cast<float>(frame.frame_count));
        if (value < 0.f)
            value += static_cast<float>(frame.frame_count);
        particle.frame = static_cast<u16>(iFloor(value * 255.f));
    }
}

bool ParticleGroupDefinition::load(IReader& reader) noexcept
{
    try
    {
        if (!reader.find_chunk(group_version_chunk) ||
            reader.r_u16() != particle_group_version ||
            !reader.find_chunk(group_name_chunk))
        {
            return false;
        }
        reader.r_stringZ(name);
        if (!reader.r_chunk(group_flags_chunk, &flags))
            flags.zero();
        if (reader.find_chunk(group_time_limit_chunk))
            time_limit = reader.r_float();

        if (!reader.find_chunk(group_effects_chunk))
            return true;
        const u32 count = reader.r_u32();
        if (count > 4096u)
            return false;
        effects.resize(count);
        const bool authored_time_limit = time_limit > 0.f;
        for (ParticleGroupEffect& effect : effects)
        {
            reader.r_stringZ(effect.effect_name);
            reader.r_stringZ(effect.on_play_child_name);
            reader.r_stringZ(effect.on_birth_child_name);
            reader.r_stringZ(effect.on_death_child_name);
            effect.start_time = reader.r_float();
            effect.stop_time = reader.r_float();
            effect.flags.assign(reader.r_u32());
            if (!authored_time_limit)
                time_limit = std::max(time_limit, effect.stop_time);
        }
        return std::isfinite(time_limit);
    }
    catch (...)
    {
        return false;
    }
}

ParticleLibrary::ParticleLibrary(std::vector<ParticleEffectDefinition> effects,
    std::vector<ParticleGroupDefinition> groups)
    : effects_(std::move(effects)), groups_(std::move(groups))
{
    std::sort(effects_.begin(), effects_.end(), definition_name_less<ParticleEffectDefinition>);
    std::sort(groups_.begin(), groups_.end(), definition_name_less<ParticleGroupDefinition>);
    // Such children would pile up in a group that never ends. R4 ends the game.
    const auto remove_looped = [this](const ParticleGroupDefinition& group,
                                   ParticleGroupEffect& source, ParticleGroupEffect::Flag flag,
                                   const shared_str& child) {
        const ParticleEffectDefinition* effect =
            source.flags.is(flag) ? find_effect(child.c_str()) : nullptr;
        if (!effect || effect->flags.is(ParticleEffectDefinition::TimeLimit))
            return;
        Msg("! R5 particles: group '%s' does not start '%s', which has no time limit",
            group.name.c_str(), child.c_str());
        source.flags.set(flag, FALSE);
    };
    for (ParticleGroupDefinition& group : groups_)
    {
        for (ParticleGroupEffect& source : group.effects)
        {
            remove_looped(group, source, ParticleGroupEffect::OnBirthChild,
                source.on_birth_child_name);
            remove_looped(group, source, ParticleGroupEffect::OnDeadChild,
                source.on_death_child_name);
        }
    }
}

bool ParticleLibrary::load() noexcept
{
    clear();
    IReader* library = FS.r_open("$game_data$", "particles.xr");
    if (!library)
    {
        Msg("! R5 particles: particles.xr is unavailable");
        return false;
    }

    bool success = true;
    try
    {
        if (!library->find_chunk(library_version_chunk) ||
            library->r_u16() != particle_library_version)
        {
            success = false;
        }
        if (success)
        {
            IReader* records = library->open_chunk(effect_library_chunk);
            if (records)
            {
                for (u32 index = 0;; ++index)
                {
                    IReader* record = records->open_chunk(index);
                    if (!record)
                        break;
                    ParticleEffectDefinition definition;
                    const bool loaded = definition.load(*record);
                    record->close();
                    if (!loaded)
                    {
                        success = false;
                        break;
                    }
                    effects_.push_back(std::move(definition));
                }
                records->close();
            }
        }
        if (success)
        {
            IReader* records = library->open_chunk(group_library_chunk);
            if (records)
            {
                for (u32 index = 0;; ++index)
                {
                    IReader* record = records->open_chunk(index);
                    if (!record)
                        break;
                    ParticleGroupDefinition definition;
                    const bool loaded = definition.load(*record);
                    record->close();
                    if (!loaded)
                    {
                        success = false;
                        break;
                    }
                    groups_.push_back(std::move(definition));
                }
                records->close();
            }
        }
    }
    catch (...)
    {
        success = false;
    }
    FS.r_close(library);
    if (!success)
    {
        clear();
        Msg("! R5 particles: invalid particles.xr");
        return false;
    }
    *this = ParticleLibrary(std::move(effects_), std::move(groups_));
    Msg("* R5 particles: loaded %zu effects and %zu groups", effects_.size(), groups_.size());
    return true;
}

void ParticleLibrary::clear() noexcept
{
    effects_.clear();
    groups_.clear();
}

const ParticleEffectDefinition* ParticleLibrary::find_effect(LPCSTR name) const noexcept
{
    return find_definition(effects_, name);
}

const ParticleGroupDefinition* ParticleLibrary::find_group(LPCSTR name) const noexcept
{
    return find_definition(groups_, name);
}
} // namespace xray::render::r5
