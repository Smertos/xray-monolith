#pragma once

#include <cstdint>
#include <memory>
#include <vector>

class IReader;

namespace PAPI
{
struct Particle;
}

namespace xray::render::r5
{
class SampledOpaqueMaterialRecord;

struct ParticleFrame
{
    Fvector2 texture_size = {32.f / 256.f, 64.f / 128.f};
    Fvector2 reserved = {};
    int frame_columns = 8;
    int frame_count = 16;
    float speed = 24.f;

    void calculate_texcoords(int frame, Fvector2& top_left, Fvector2& bottom_right) const noexcept;
};

struct ParticleEffectDefinition
{
    enum Flag : std::uint32_t
    {
        Sprite = 1u << 0u,
        Framed = 1u << 10u,
        Animated = 1u << 11u,
        RandomFrame = 1u << 12u,
        RandomPlayback = 1u << 13u,
        TimeLimit = 1u << 14u,
        AlignToPath = 1u << 15u,
        Collision = 1u << 16u,
        CollisionDelete = 1u << 17u,
        VelocityScale = 1u << 18u,
        DynamicCollision = 1u << 19u,
        WorldAlign = 1u << 20u,
        FaceAlign = 1u << 21u,
        Culling = 1u << 22u,
        CullCounterClockwise = 1u << 23u,
    };

    shared_str name;
    Flags32 flags;
    shared_str shader_name;
    shared_str texture_name;
    ParticleFrame frame;
    std::vector<std::uint8_t> actions;
    u32 update_step_ms = 33;
    float time_limit = 0.f;
    int max_particles = 0;
    Fvector velocity_scale = {};
    Fvector align_default_rotation = {-PI_DIV_2, 0.f, 0.f};
    float collision_one_minus_friction = 1.f;
    float collision_resilience = 0.f;
    float collision_square_cutoff = 0.f;
    // Of the last frame that showed the effect. It does not keep the material.
    mutable std::weak_ptr<const SampledOpaqueMaterialRecord> material;

    bool load(IReader& reader) noexcept;
    // The length of a step after the console setting particle_update_mod.
    u32 step_ms() const noexcept;
    float step_seconds() const noexcept;
    void animate(PAPI::Particle* particles, u32 count, float elapsed_seconds) const noexcept;
};

struct ParticleGroupEffect
{
    enum Flag : std::uint32_t
    {
        DeferredStop = 1u << 0u,
        OnPlayChild = 1u << 1u,
        Enabled = 1u << 2u,
        OnPlayChildRewind = 1u << 4u,
        OnBirthChild = 1u << 5u,
        OnDeadChild = 1u << 6u,
    };

    Flags32 flags;
    shared_str effect_name;
    shared_str on_play_child_name;
    shared_str on_birth_child_name;
    shared_str on_death_child_name;
    float start_time = 0.f;
    float stop_time = 0.f;
};

struct ParticleGroupDefinition
{
    shared_str name;
    Flags32 flags;
    float time_limit = 0.f;
    std::vector<ParticleGroupEffect> effects;

    bool load(IReader& reader) noexcept;
};

class ParticleLibrary final
{
public:
    ParticleLibrary() = default;
    // Drops the children that start with or after a particle but never end.
    ParticleLibrary(std::vector<ParticleEffectDefinition> effects,
        std::vector<ParticleGroupDefinition> groups);

    bool load() noexcept;
    void clear() noexcept;

    const ParticleEffectDefinition* find_effect(LPCSTR name) const noexcept;
    const ParticleGroupDefinition* find_group(LPCSTR name) const noexcept;

    std::size_t effect_count() const noexcept { return effects_.size(); }
    std::size_t group_count() const noexcept { return groups_.size(); }

private:
    std::vector<ParticleEffectDefinition> effects_;
    std::vector<ParticleGroupDefinition> groups_;
};
} // namespace xray::render::r5
