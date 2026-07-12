#include "xra137/vocabulary.hpp"

#include <array>
#include <cstddef>
#include <string_view>
#include <utility>

namespace xra137 {
namespace {

template <typename Enum, std::size_t Size>
using Vocabulary = std::array<std::pair<Enum, std::string_view>, Size>;

template <typename Enum, std::size_t Size>
Result<std::string_view> format_token(Enum value, const Vocabulary<Enum, Size>& vocabulary) {
    for (const auto& entry : vocabulary) {
        if (entry.first == value) {
            return Result<std::string_view>::success(entry.second);
        }
    }
    return Result<std::string_view>::failure(
        make_error(ErrorCode::invalid_vocabulary, "invalid vocabulary enum value"));
}

template <typename Enum, std::size_t Size>
Result<Enum> parse_token(std::string_view token, const Vocabulary<Enum, Size>& vocabulary) {
    for (const auto& entry : vocabulary) {
        if (entry.second == token) {
            return Result<Enum>::success(entry.first);
        }
    }
    return Result<Enum>::failure(
        make_error(ErrorCode::invalid_vocabulary, "unknown vocabulary token"));
}

constexpr Vocabulary<RendererLane, 3> kRendererLanes{{
    {RendererLane::r3, "r3"},
    {RendererLane::r2, "r2"},
    {RendererLane::r1, "r1"},
}};

constexpr Vocabulary<ShaderStage, 6> kShaderStages{{
    {ShaderStage::vs, "vs"},
    {ShaderStage::ps, "ps"},
    {ShaderStage::gs, "gs"},
    {ShaderStage::hs, "hs"},
    {ShaderStage::ds, "ds"},
    {ShaderStage::cs, "cs"},
}};

constexpr Vocabulary<ScanProfile, 6> kScanProfiles{{
    {ScanProfile::vs_6_0, "vs_6_0"},
    {ScanProfile::ps_6_0, "ps_6_0"},
    {ScanProfile::gs_6_0, "gs_6_0"},
    {ScanProfile::hs_6_0, "hs_6_0"},
    {ScanProfile::ds_6_0, "ds_6_0"},
    {ScanProfile::cs_6_0, "cs_6_0"},
}};

constexpr Vocabulary<DiscoveryKind, 3> kDiscoveryKinds{{
    {DiscoveryKind::stage_candidate, "stage_candidate"},
    {DiscoveryKind::header_input, "header_input"},
    {DiscoveryKind::recipe_input, "recipe_input"},
}};

constexpr Vocabulary<RunTerminalAxis, 4> kRunTerminalAxes{{
    {RunTerminalAxis::preflight, "preflight"},
    {RunTerminalAxis::snapshot, "snapshot"},
    {RunTerminalAxis::admission, "admission"},
    {RunTerminalAxis::control, "control"},
}};

constexpr Vocabulary<AttemptTerminalAxis, 5> kAttemptTerminalAxes{{
    {AttemptTerminalAxis::materialization, "materialization"},
    {AttemptTerminalAxis::trace, "trace"},
    {AttemptTerminalAxis::compiler, "compiler"},
    {AttemptTerminalAxis::validation, "validation"},
    {AttemptTerminalAxis::facts, "facts"},
}};

constexpr Vocabulary<CheckpointState, 4> kCheckpointStates{{
    {CheckpointState::not_started, "not_started"},
    {CheckpointState::passed, "passed"},
    {CheckpointState::failed, "failed"},
    {CheckpointState::not_applicable, "not_applicable"},
}};

constexpr Vocabulary<CacheEvent, 6> kCacheEvents{{
    {CacheEvent::not_checked, "not_checked"},
    {CacheEvent::cache_hit, "cache_hit"},
    {CacheEvent::cache_miss_absent, "cache_miss_absent"},
    {CacheEvent::cache_rejected_incomplete, "cache_rejected_incomplete"},
    {CacheEvent::cache_rejected_corrupt, "cache_rejected_corrupt"},
    {CacheEvent::cache_rejected_identity_conflict, "cache_rejected_identity_conflict"},
}};

constexpr Vocabulary<AdmissionPhase, 2> kAdmissionPhases{{
    {AdmissionPhase::r2, "r2"},
    {AdmissionPhase::r1, "r1"},
}};

constexpr Vocabulary<RunFinalOutcome, 10> kRunFinalOutcomes{{
    {RunFinalOutcome::run_completed, "run_completed"},
    {RunFinalOutcome::preflight_tool_missing, "preflight_tool_missing"},
    {RunFinalOutcome::preflight_tool_mismatch, "preflight_tool_mismatch"},
    {RunFinalOutcome::snapshot_path_non_ascii, "snapshot_path_non_ascii"},
    {RunFinalOutcome::logical_path_case_collision, "logical_path_case_collision"},
    {RunFinalOutcome::snapshot_changed, "snapshot_changed"},
    {RunFinalOutcome::phase_admission_failed, "phase_admission_failed"},
    {RunFinalOutcome::interrupted, "interrupted"},
    {RunFinalOutcome::cancelled, "cancelled"},
    {RunFinalOutcome::run_failed, "run_failed"},
}};

constexpr Vocabulary<AttemptFinalOutcome, 17> kAttemptFinalOutcomes{{
    {AttemptFinalOutcome::stage_unresolved, "stage_unresolved"},
    {AttemptFinalOutcome::materialization_record_invalid, "materialization_record_invalid"},
    {AttemptFinalOutcome::entrypoint_unresolved, "entrypoint_unresolved"},
    {AttemptFinalOutcome::macro_profile_unfrozen, "macro_profile_unfrozen"},
    {AttemptFinalOutcome::target_unfrozen, "target_unfrozen"},
    {AttemptFinalOutcome::include_missing, "include_missing"},
    {AttemptFinalOutcome::include_cycle, "include_cycle"},
    {AttemptFinalOutcome::include_path_invalid, "include_path_invalid"},
    {AttemptFinalOutcome::resolver_failed, "resolver_failed"},
    {AttemptFinalOutcome::dxc_invocation_failed, "dxc_invocation_failed"},
    {AttemptFinalOutcome::dxc_compile_failed, "dxc_compile_failed"},
    {AttemptFinalOutcome::spirv_validation_failed, "spirv_validation_failed"},
    {AttemptFinalOutcome::reflection_failed, "reflection_failed"},
    {AttemptFinalOutcome::reflection_schema_invalid, "reflection_schema_invalid"},
    {AttemptFinalOutcome::facts_parser_failed, "facts_parser_failed"},
    {AttemptFinalOutcome::facts_schema_invalid, "facts_schema_invalid"},
    {AttemptFinalOutcome::static_facts_recorded, "static_facts_recorded"},
}};

} // namespace

Result<std::string_view> to_string(RendererLane value) { return format_token(value, kRendererLanes); }
Result<std::string_view> to_string(ShaderStage value) { return format_token(value, kShaderStages); }
Result<std::string_view> to_string(ScanProfile value) { return format_token(value, kScanProfiles); }
Result<std::string_view> to_string(DiscoveryKind value) { return format_token(value, kDiscoveryKinds); }
Result<std::string_view> to_string(RunTerminalAxis value) { return format_token(value, kRunTerminalAxes); }
Result<std::string_view> to_string(AttemptTerminalAxis value) { return format_token(value, kAttemptTerminalAxes); }
Result<std::string_view> to_string(CheckpointState value) { return format_token(value, kCheckpointStates); }
Result<std::string_view> to_string(CacheEvent value) { return format_token(value, kCacheEvents); }
Result<std::string_view> to_string(AdmissionPhase value) { return format_token(value, kAdmissionPhases); }
Result<std::string_view> to_string(RunFinalOutcome value) { return format_token(value, kRunFinalOutcomes); }
Result<std::string_view> to_string(AttemptFinalOutcome value) { return format_token(value, kAttemptFinalOutcomes); }

Result<RendererLane> parse_renderer_lane(std::string_view token) { return parse_token(token, kRendererLanes); }
Result<ShaderStage> parse_shader_stage(std::string_view token) { return parse_token(token, kShaderStages); }
Result<ScanProfile> parse_scan_profile(std::string_view token) { return parse_token(token, kScanProfiles); }
Result<DiscoveryKind> parse_discovery_kind(std::string_view token) { return parse_token(token, kDiscoveryKinds); }
Result<RunTerminalAxis> parse_run_terminal_axis(std::string_view token) { return parse_token(token, kRunTerminalAxes); }
Result<AttemptTerminalAxis> parse_attempt_terminal_axis(std::string_view token) { return parse_token(token, kAttemptTerminalAxes); }
Result<CheckpointState> parse_checkpoint_state(std::string_view token) { return parse_token(token, kCheckpointStates); }
Result<CacheEvent> parse_cache_event(std::string_view token) { return parse_token(token, kCacheEvents); }
Result<AdmissionPhase> parse_admission_phase(std::string_view token) { return parse_token(token, kAdmissionPhases); }
Result<RunFinalOutcome> parse_run_final_outcome(std::string_view token) { return parse_token(token, kRunFinalOutcomes); }
Result<AttemptFinalOutcome> parse_attempt_final_outcome(std::string_view token) { return parse_token(token, kAttemptFinalOutcomes); }

Result<ShaderStage> stage_for_profile(ScanProfile profile) {
    switch (profile) {
    case ScanProfile::vs_6_0: return Result<ShaderStage>::success(ShaderStage::vs);
    case ScanProfile::ps_6_0: return Result<ShaderStage>::success(ShaderStage::ps);
    case ScanProfile::gs_6_0: return Result<ShaderStage>::success(ShaderStage::gs);
    case ScanProfile::hs_6_0: return Result<ShaderStage>::success(ShaderStage::hs);
    case ScanProfile::ds_6_0: return Result<ShaderStage>::success(ShaderStage::ds);
    case ScanProfile::cs_6_0: return Result<ShaderStage>::success(ShaderStage::cs);
    }
    return Result<ShaderStage>::failure(
        make_error(ErrorCode::invalid_vocabulary, "invalid scan profile"));
}

Result<ScanProfile> profile_for_stage(ShaderStage stage) {
    switch (stage) {
    case ShaderStage::vs: return Result<ScanProfile>::success(ScanProfile::vs_6_0);
    case ShaderStage::ps: return Result<ScanProfile>::success(ScanProfile::ps_6_0);
    case ShaderStage::gs: return Result<ScanProfile>::success(ScanProfile::gs_6_0);
    case ShaderStage::hs: return Result<ScanProfile>::success(ScanProfile::hs_6_0);
    case ShaderStage::ds: return Result<ScanProfile>::success(ScanProfile::ds_6_0);
    case ShaderStage::cs: return Result<ScanProfile>::success(ScanProfile::cs_6_0);
    }
    return Result<ScanProfile>::failure(
        make_error(ErrorCode::invalid_vocabulary, "invalid shader stage"));
}

} // namespace xra137
