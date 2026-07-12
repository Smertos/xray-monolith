#pragma once

#include "xra137/result.hpp"

#include <string_view>

namespace xra137 {

inline constexpr std::string_view kR3Vulkan11Sm6StaticLane =
    "xra137-r3-vulkan11-sm6-static";

enum class RendererLane { r3, r2, r1 };
enum class ShaderStage { vs, ps, gs, hs, ds, cs };
enum class ScanProfile { vs_6_0, ps_6_0, gs_6_0, hs_6_0, ds_6_0, cs_6_0 };
enum class DiscoveryKind { stage_candidate, header_input, recipe_input };
enum class RunTerminalAxis { preflight, snapshot, admission, control };
enum class AttemptTerminalAxis { materialization, trace, compiler, validation, facts };
enum class CheckpointState { not_started, passed, failed, not_applicable };
enum class CacheEvent {
    not_checked,
    cache_hit,
    cache_miss_absent,
    cache_rejected_incomplete,
    cache_rejected_corrupt,
    cache_rejected_identity_conflict,
};
enum class AdmissionPhase { r2, r1 };
enum class RunFinalOutcome {
    run_completed,
    preflight_tool_missing,
    preflight_tool_mismatch,
    snapshot_path_non_ascii,
    logical_path_case_collision,
    snapshot_changed,
    phase_admission_failed,
    interrupted,
    cancelled,
    run_failed,
};
enum class AttemptFinalOutcome {
    stage_unresolved,
    materialization_record_invalid,
    entrypoint_unresolved,
    macro_profile_unfrozen,
    target_unfrozen,
    include_missing,
    include_cycle,
    include_path_invalid,
    resolver_failed,
    dxc_invocation_failed,
    dxc_compile_failed,
    spirv_validation_failed,
    reflection_failed,
    reflection_schema_invalid,
    facts_parser_failed,
    facts_schema_invalid,
    static_facts_recorded,
};

[[nodiscard]] Result<std::string_view> to_string(RendererLane value);
[[nodiscard]] Result<std::string_view> to_string(ShaderStage value);
[[nodiscard]] Result<std::string_view> to_string(ScanProfile value);
[[nodiscard]] Result<std::string_view> to_string(DiscoveryKind value);
[[nodiscard]] Result<std::string_view> to_string(RunTerminalAxis value);
[[nodiscard]] Result<std::string_view> to_string(AttemptTerminalAxis value);
[[nodiscard]] Result<std::string_view> to_string(CheckpointState value);
[[nodiscard]] Result<std::string_view> to_string(CacheEvent value);
[[nodiscard]] Result<std::string_view> to_string(AdmissionPhase value);
[[nodiscard]] Result<std::string_view> to_string(RunFinalOutcome value);
[[nodiscard]] Result<std::string_view> to_string(AttemptFinalOutcome value);

[[nodiscard]] Result<RendererLane> parse_renderer_lane(std::string_view token);
[[nodiscard]] Result<ShaderStage> parse_shader_stage(std::string_view token);
[[nodiscard]] Result<ScanProfile> parse_scan_profile(std::string_view token);
[[nodiscard]] Result<DiscoveryKind> parse_discovery_kind(std::string_view token);
[[nodiscard]] Result<RunTerminalAxis> parse_run_terminal_axis(std::string_view token);
[[nodiscard]] Result<AttemptTerminalAxis> parse_attempt_terminal_axis(std::string_view token);
[[nodiscard]] Result<CheckpointState> parse_checkpoint_state(std::string_view token);
[[nodiscard]] Result<CacheEvent> parse_cache_event(std::string_view token);
[[nodiscard]] Result<AdmissionPhase> parse_admission_phase(std::string_view token);
[[nodiscard]] Result<RunFinalOutcome> parse_run_final_outcome(std::string_view token);
[[nodiscard]] Result<AttemptFinalOutcome> parse_attempt_final_outcome(std::string_view token);

[[nodiscard]] Result<ShaderStage> stage_for_profile(ScanProfile profile);
[[nodiscard]] Result<ScanProfile> profile_for_stage(ShaderStage stage);

} // namespace xra137
