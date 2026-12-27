#!/usr/bin/env python3
"""Build the reproducible R4 shader inventory and tracked R4-to-R5 ledger.

This is a deliberately disposable, standard-library-only migration script.  It
does not compile shaders or infer pipeline compatibility.  It preserves the
archive/overlay distinction and emits evidence that humans can audit before
R5 family authoring starts.
"""

from __future__ import annotations

import csv
import hashlib
import json
import re
import shutil
from collections import Counter, defaultdict
from pathlib import Path


REPO = Path(__file__).resolve().parents[1]
WORK = REPO / "_build/r5-shader-migration"
ARCHIVE_DISPLAY = "~/.local/share/xray-shared/Anomaly/db/shaders.db0"
ARCHIVE = Path(ARCHIVE_DISPLAY).expanduser()
ARCHIVE_R3 = WORK / "r4-reference/shaders/r3"
ARCHIVE_SHADERS = WORK / "r4-reference/shaders"
ARCHIVE_SHARED = ARCHIVE_SHADERS / "shared"
OVERLAY_R3 = REPO / "gamedata/shaders/r3"
OVERLAY_SNAPSHOT = WORK / "tracked-overlays/shaders/r3"
ANALYSIS = WORK / "analysis"
LEDGER = REPO / "docs/rendering/r5-r4-gameplay-shader-ledger.csv"
REPORT = REPO / "docs/rendering/r5-r4-gameplay-shader-corpus.md"
STAGES = {".vs", ".ps", ".gs", ".hs", ".ds", ".cs"}

INCLUDE_RE = re.compile(r'^\s*#\s*include\s*["<]([^">]+)[">]', re.M)
DEFINE_RE = re.compile(r'^\s*#\s*define\s+([A-Za-z_]\w*)', re.M)
CONDITIONAL_RE = re.compile(
    r'^\s*#\s*(?:ifn?def\s+|if\s+defined\s*\(?\s*|elif\s+defined\s*\(?\s*)([A-Za-z_]\w*)',
    re.M,
)
FUNCTION_RE = re.compile(r'^\s*function\s+([A-Za-z_]\w*)', re.M)
BEGIN_CALL_RE = re.compile(r'shader\s*:\s*begin\s*(\()', re.S)
RECIPE_CALL_RE = re.compile(r'(?:shader\s*)?:\s*(\w+)\s*\((.*?)\)', re.S)
QUALIFIED_CALL_RE = re.compile(r'\b([A-Za-z_]\w*(?:\.[A-Za-z_]\w*)+)\s*\((.*?)\)', re.S)
RESOURCE_RE = re.compile(
    r'\b(?:RW)?(?:Texture\w*|Buffer|StructuredBuffer|ByteAddressBuffer|SamplerState|SamplerComparisonState)\s*(?:<[^;]+?>)?\s+([A-Za-z_]\w*)'
)
SEMANTIC_RE = re.compile(r':\s*(SV_Target\d*|SV_Depth\w*|SV_Position|COLOR\d*|TEXCOORD\d*)\b', re.I)


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def line_at(text: str, offset: int) -> int:
    return text.count("\n", 0, offset) + 1


def clean_arg(value: str) -> str:
    return " ".join(value.replace("\n", " ").replace("\t", " ").split())


def family_for(name: str) -> tuple[str, str, str]:
    lower = name.lower().replace("\\", "/")
    stem = Path(lower).stem
    excluded = {
        "editor": "editor-only shader; ordinary editor rendering is outside the gameplay corpus",
        "font2": "ordinary 2D font shader; graph-owned fonts are outside this rewrite",
        "hud_font": "ordinary 2D font shader; graph-owned fonts are outside this rewrite",
        "hud_font2": "ordinary 2D font recipe; graph-owned fonts are outside this rewrite",
        "hud_movie": "ordinary 2D video/UI recipe; graph-owned UI is outside this rewrite",
        "yuv2rgb": "video color-conversion shader; ordinary 2D UI/video is outside this rewrite",
        "friendly_indicator": "ordinary 2D HUD indicator recipe; graph-owned UI is outside this rewrite",
        "hud_crosshair": "ordinary 2D crosshair recipe; graph-owned UI is outside this rewrite",
    }
    if stem in excluded:
        return "excluded", "", excluded[stem]
    if stem.startswith("ssfx"):
        return "excluded", "", "SSFX is explicitly deferred to the later separate shader-mod corpus"
    if stem.startswith("fluid"):
        return "fluid", f"fluid/{stem}", "retain fluid simulation/raymarch algorithm; share only ABI and helpers"
    if stem.startswith(("shadow", "depth_", "create_minmax")):
        return "depth-shadow", f"shadow/{stem}", "dedicated depth/shadow family with pulled geometry where applicable"
    if stem.startswith(("deffer", "lod")) or stem in {"details_lod", "gbuffer_stage", "sload", "skin", "hmodel"}:
        return "geometry", f"geometry/{stem}", "consolidate compatible surface features behind material flags; preserve transform/output variants"
    if stem.startswith(("accum", "lmodel", "ssao", "ssdo", "rain_apply", "rain_patch", "mark_msaa")):
        return "lighting", f"lighting/{stem}", "modern graph lighting/AO entry with R4 response and setting semantics"
    if stem.startswith(("sky", "cloud", "ogse_sunshafts", "rain_layer")):
        return "atmosphere", f"atmosphere/{stem}", "retain visible atmosphere/weather algorithm in graph-owned family"
    if stem.startswith(("combine", "bloom", "bokeh", "post", "pp_", "lut", "mblur", "tonemapping", "img_corrections", "hdr10")):
        return "post", f"post/{stem}", "graph-local postprocess entry; algorithm variants remain explicit"
    if stem.startswith(("water", "particle", "effects_", "model", "models_", "wmark", "portal", "distort", "gasmask", "nightvision", "pda", "hud3d", "selflight", "base_lplanes", "lmape")):
        return "forward", f"forward/{stem}", "bindless forward/effect family preserving blend, depth, and gameplay behavior"
    if Path(lower).suffix == ".h" or stem.startswith(("common", "reflections", "anomaly_shaders")):
        return "common", f"common/{stem}", "rewrite semantic helper into the versioned R5 shader ABI"
    return "utility", f"effects/{stem}", "retain as a graph utility or shared fullscreen/geometry executor until parity proves consolidation"


def parity_for(family: str, stem: str) -> str:
    if family == "geometry":
        return "static level; actor NPC; tree wind; terrain detail; alpha-tested foliage"
    if family == "depth-shadow":
        return "sun cascade edges; local-light shadow; foliage alpha silhouette; HUD depth"
    if family == "lighting":
        return "indoor point light; flashlight; dawn sun; wet surface; AO contact edges"
    if family == "atmosphere":
        return "clear noon sky; overcast clouds; rain; sunrise shafts"
    if family == "forward":
        return "water shoreline; particles; wallmarks; scope/PDA/NVG; first-person weapon"
    if family == "post":
        return "bright exterior; dark interior; bloom; DOF; motion; AA; HDR toggle"
    if family == "fluid":
        return "scripted fire/smoke volume from fixed camera"
    if family == "excluded":
        return "outside approved gameplay corpus"
    return "representative caller plus final-frame delta capture"


def structural_variants(macros: list[str], family: str) -> str:
    candidates = [
        macro for macro in macros
        if any(token in macro.upper() for token in ("MSAA", "ALPHA", "ATOC", "PARALLAX", "STEEP", "TESS", "SKIN", "SAMPLE"))
    ]
    base = {
        "geometry": ["transform-kind", "opaque-or-masked", "surface-output"],
        "depth-shadow": ["transform-kind", "opaque-or-masked", "shadow-kind"],
        "lighting": ["light-kind", "shadowed", "sample-count"],
        "forward": ["blend-depth-mode", "transform-kind"],
        "post": ["algorithm", "sample-count"],
        "fluid": ["simulation-or-raymarch-stage"],
    }.get(family, [])
    return ";".join(dict.fromkeys(base + candidates))


def split_args(raw: str) -> list[str]:
    # Recipe arguments contain no function literals; this modest splitter keeps
    # nested option calls together and is more auditable than a Lua parser here.
    args: list[str] = []
    start = 0
    depth = 0
    quote = ""
    for index, char in enumerate(raw):
        if quote:
            if char == quote and (index == 0 or raw[index - 1] != "\\"):
                quote = ""
        elif char in "\"'":
            quote = char
        elif char == "(":
            depth += 1
        elif char == ")":
            depth = max(depth - 1, 0)
        elif char == "," and depth == 0:
            args.append(clean_arg(raw[start:index]))
            start = index + 1
    args.append(clean_arg(raw[start:]))
    return [arg for arg in args if arg]


def strip_cpp_comments(text: str) -> str:
    def blank(match: re.Match[str]) -> str:
        return "".join("\n" if char == "\n" else " " for char in match.group(0))

    text = re.sub(r'/\*.*?\*/', blank, text, flags=re.S)
    return re.sub(r'//[^\n]*', blank, text)


def strip_lua_comments(text: str) -> str:
    def blank(match: re.Match[str]) -> str:
        return "".join("\n" if char == "\n" else " " for char in match.group(0))

    text = re.sub(r'--\[\[.*?\]\]', blank, text, flags=re.S)
    return re.sub(r'--[^\n]*', blank, text)


def balanced_call_arguments(text: str, open_paren: int) -> tuple[str, int] | None:
    depth = 0
    quote = ""
    for index in range(open_paren, len(text)):
        char = text[index]
        if quote:
            if char == quote and text[index - 1] != "\\":
                quote = ""
            continue
        if char in "\"'":
            quote = char
        elif char == "(":
            depth += 1
        elif char == ")":
            depth -= 1
            if depth == 0:
                return text[open_paren + 1:index], index + 1
    return None


def main() -> None:
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    OVERLAY_SNAPSHOT.mkdir(parents=True, exist_ok=True)
    for old in OVERLAY_SNAPSHOT.iterdir():
        if old.is_file():
            old.unlink()
    for source in sorted(OVERLAY_R3.iterdir(), key=lambda p: p.name.casefold()):
        if source.is_file():
            shutil.copy2(source, OVERLAY_SNAPSHOT / source.name)

    archive_files = {path.name.casefold(): path for path in ARCHIVE_R3.iterdir() if path.is_file()}
    overlay_files = {path.name.casefold(): path for path in OVERLAY_R3.iterdir() if path.is_file()}
    keys = sorted(set(archive_files) | set(overlay_files))
    selected = {key: overlay_files[key] if key in overlay_files else archive_files[key] for key in keys}

    text_by_key: dict[str, str] = {}
    for key, path in selected.items():
        text_by_key[key] = path.read_text(encoding="utf-8", errors="replace")

    shared_files = {
        f"shared/{path.name.casefold()}": path for path in ARCHIVE_SHARED.iterdir() if path.is_file()
    }
    corpus_text = dict(text_by_key)
    corpus_text.update({key: path.read_text(encoding="utf-8", errors="replace") for key, path in shared_files.items()})

    def resolve_include(source_key: str, include: str) -> str | None:
        normalized = include.replace("\\", "/").casefold()
        if normalized.startswith("shared/") and normalized in shared_files:
            return normalized
        basename = Path(normalized).name
        if source_key.startswith("shared/"):
            shared_candidate = f"shared/{basename}"
            if shared_candidate in shared_files:
                return shared_candidate
        if basename in selected:
            return basename
        shared_candidate = f"shared/{basename}"
        if shared_candidate in shared_files:
            return shared_candidate
        return None

    direct_includes: dict[str, list[str]] = {}
    resolved_includes: dict[str, list[str]] = {}
    unresolved_includes: dict[str, list[str]] = {}
    for key, text in corpus_text.items():
        includes = [item.replace("\\", "/") for item in INCLUDE_RE.findall(text)]
        direct_includes[key] = includes
        resolved_includes[key] = [target for item in includes if (target := resolve_include(key, item)) is not None]
        unresolved_includes[key] = [item for item in includes if resolve_include(key, item) is None]

    def closure_ids_for(root: str) -> list[str]:
        seen: set[str] = set()

        def visit(key: str) -> None:
            for target in resolved_includes.get(key, []):
                if target not in seen:
                    seen.add(target)
                    visit(target)

        visit(root)
        return sorted(seen)

    closure_ids = {key: closure_ids_for(key) for key in keys}
    closures = {
        key: [item if item.startswith("shared/") else selected[item].name for item in closure_ids[key]]
        for key in keys
    }
    file_macros: dict[str, list[str]] = {}
    resources: dict[str, list[str]] = {}
    outputs: dict[str, list[str]] = {}
    for key, text in text_by_key.items():
        all_text = "\n".join([text] + [corpus_text[item] for item in closure_ids[key]])
        file_macros[key] = list(dict.fromkeys(DEFINE_RE.findall(text) + CONDITIONAL_RE.findall(all_text)))
        resources[key] = sorted(set(RESOURCE_RE.findall(all_text)))
        outputs[key] = sorted(set(match.upper() for match in SEMANTIC_RE.findall(text)))

    hashes: dict[str, list[str]] = defaultdict(list)
    for key, path in selected.items():
        hashes[sha256(path)].append(path.name)
    duplicate_group: dict[str, str] = {}
    duplicate_index = 0
    for digest, names in sorted(hashes.items()):
        if len(names) > 1:
            duplicate_index += 1
            group = f"exact-{duplicate_index:03d}:{digest[:12]}"
            for name in names:
                duplicate_group[name.casefold()] = group

    recipe_associations: list[dict[str, object]] = []
    state_methods = {
        "blend", "zb", "fog", "sorting", "aref", "dx10stencil", "dx10stencil_ref",
        "dx10zfunc", "dx10atoc", "dx10color_write_enable", "dx10cullmode",
    }
    resource_methods = {"dx10texture", "dx10sampler", "dx10constant", "dx10uav"}
    for key in keys:
        if Path(key).suffix != ".s":
            continue
        text = strip_lua_comments(text_by_key[key])
        functions = [(match.start(), match.group(1)) for match in FUNCTION_RE.finditer(text)]
        calls = [(match.start(), match.group(1), split_args(match.group(2))) for match in RECIPE_CALL_RE.finditer(text)]
        begins: list[tuple[re.Match[str], list[str]]] = []
        for begin in BEGIN_CALL_RE.finditer(text):
            parsed = balanced_call_arguments(text, begin.start(1))
            if parsed:
                begins.append((begin, split_args(parsed[0])))
        for association_index, (begin, stage_arguments) in enumerate(begins, 1):
            function_name = "<top-level>"
            for offset, candidate in functions:
                if offset <= begin.start():
                    function_name = candidate
                else:
                    break
            next_begin = begins[association_index][0].start() if association_index < len(begins) else len(text)
            scoped = [call for call in calls if begin.start() <= call[0] < next_begin]
            state = [f"{method}({','.join(args)})" for _, method, args in scoped if method in state_methods]
            helper_state = [
                f"helper:{match.group(1)}({clean_arg(match.group(2))})"
                for match in QUALIFIED_CALL_RE.finditer(text, begin.end(), next_begin)
                if not match.group(1).startswith("shader.")
            ]
            bound = [f"{method}({','.join(args)})" for _, method, args in scoped if method in resource_methods]
            recipe_associations.append({
                "recipe": selected[key].name,
                "function": function_name,
                "line": line_at(text, begin.start()),
                "association_index": association_index,
                "stage_arguments": stage_arguments,
                "state": state + helper_state,
                "resources": bound,
            })

    runtime_identities: list[dict[str, object]] = []
    cpp_roots = [REPO / "src/Layers/xrRenderPC_R4", REPO / "src/Layers/xrRender"]
    pass_re = re.compile(r'\b(r_(?:Pass|TessPass|ComputePass))\s*(\()')
    for root in cpp_roots:
        for path in sorted(root.rglob("*")):
            if path.suffix.lower() not in {".cpp", ".h"}:
                continue
            text = strip_cpp_comments(path.read_text(encoding="utf-8", errors="replace"))
            for match in pass_re.finditer(text):
                parsed = balanced_call_arguments(text, match.start(2))
                if not parsed:
                    continue
                raw_args, _ = parsed
                args = split_args(raw_args)
                if args and args[0].startswith("LPCSTR"):
                    continue
                stage_count = {"r_Pass": 2, "r_TessPass": 5, "r_ComputePass": 1}[match.group(1)]
                if match.group(1) == "r_Pass" and len(args) >= 4 and all(arg.startswith(('"', "'")) for arg in args[:3]):
                    stage_count = 3
                runtime_identities.append({
                    "source": str(path.relative_to(REPO)),
                    "line": line_at(text, match.start()),
                    "call": match.group(1),
                    "stage_arguments": args[:stage_count],
                    "fixed_state_arguments": args[stage_count:],
                })

    console_path = REPO / "src/Layers/xrRender/xrRender_console.cpp"
    console_text = console_path.read_text(encoding="utf-8", errors="replace")
    settings: list[dict[str, object]] = []
    uncommented_console_text = re.sub(r'//[^\n]*', '', console_text)
    setting_re = re.compile(
        r'CMD\d+\s*\(\s*(CCC_[A-Za-z0-9_]+)\s*,\s*"([^"]+)"(?:\s*,\s*&?([A-Za-z_]\w*))?(.*?)\);',
        re.S,
    )
    cpp_texts = {
        path: path.read_text(encoding="utf-8", errors="replace")
        for root in cpp_roots for path in root.rglob("*.cpp")
    }
    for match in setting_re.finditer(uncommented_console_text):
        command_class, name, symbol, accepted = match.groups()
        if name.startswith("r") and not name.startswith("r5_"):
            consumers: list[str] = []
            if symbol:
                symbol_re = re.compile(rf'\b{re.escape(symbol)}\b')
                for path, text in cpp_texts.items():
                    if symbol_re.search(text):
                        consumers.append(str(path.relative_to(REPO)))
            lower_name = name.lower()
            if any(token in lower_name for token in ("msaa", "smap_size", "resolution", "sunshafts_mode", "ssao_mode")):
                representation = "graph-resource or structural pipeline variant"
            elif any(token in lower_name for token in ("quality", "mode", "enable", "_on", "_aa", "atoc")):
                representation = "specialization or pipeline-family key"
            else:
                representation = "frame/settings constants consumed without per-draw rebinding"
            settings.append({
                "name": name,
                "command_class": command_class,
                "symbol": symbol or "",
                "registration_line": line_at(uncommented_console_text, match.start()),
                "accepted_arguments": clean_arg(accepted).lstrip(", "),
                "r4_consumers": sorted(set(consumers)),
                "status": "mapped",
                "r5_representation": representation,
            })

    rows: list[dict[str, str]] = []
    for key in keys:
        chosen = selected[key]
        family, target, rationale = family_for(chosen.name)
        archive = archive_files.get(key)
        overlay = overlay_files.get(key)
        status = "excluded-with-evidence" if family == "excluded" else "mapped"
        evidence = rationale if status.startswith("excluded") else "selected layered source is assigned to an R5 family before authoring"
        rows.append({
            "row_kind": "source",
            "original_path": f"shaders/r3/{chosen.name}",
            "archive_sha256": sha256(archive) if archive else "",
            "overlay_sha256": sha256(overlay) if overlay else "",
            "selected_layer": "tracked-overlay" if overlay else "canonical-archive",
            "selected_sha256": sha256(chosen),
            "stage_entry": chosen.suffix.lstrip(".") if chosen.suffix in STAGES else ("recipe" if chosen.suffix == ".s" else "include"),
            "include_closure": ";".join(closures[key]),
            "recipe_association": "",
            "ordered_macros": ";".join(file_macros[key]),
            "fixed_function_state": "",
            "resources": ";".join(resources[key]),
            "outputs": ";".join(outputs[key]),
            "setting_dependencies": ";".join(macro for macro in file_macros[key] if macro.startswith(("USE_", "ALLOW_", "MSAA", "SUN_", "SSAO", "HDAO", "GBUFFER", "SKY_", "SM_"))),
            "duplicate_or_wrapper_group": duplicate_group.get(key, "include-wrapper" if len(direct_includes[key]) == 1 and len(text_by_key[key].splitlines()) <= 8 else ""),
            "target_r5_family_entry": target,
            "distinguishing_behavior": rationale,
            "structural_variants": structural_variants(file_macros[key], family),
            "parity_scenes": parity_for(family, chosen.stem),
            "status": status,
            "evidence": evidence,
        })

    for association in recipe_associations:
        recipe_key = str(association["recipe"]).casefold()
        family, target, rationale = family_for(str(association["recipe"]))
        status = "excluded-with-evidence" if family == "excluded" else "mapped"
        chosen = selected[recipe_key]
        rows.append({
            "row_kind": "recipe-association",
            "original_path": f"shaders/r3/{association['recipe']}",
            "archive_sha256": sha256(archive_files[recipe_key]) if recipe_key in archive_files else "",
            "overlay_sha256": sha256(overlay_files[recipe_key]) if recipe_key in overlay_files else "",
            "selected_layer": "tracked-overlay" if recipe_key in overlay_files else "canonical-archive",
            "selected_sha256": sha256(chosen),
            "stage_entry": "+".join(str(value).strip('"\'') for value in association["stage_arguments"]),
            "include_closure": "",
            "recipe_association": f"{association['recipe']}:{association['line']}:{association['function']}#{association['association_index']}",
            "ordered_macros": "runtime recipe option branches require source review",
            "fixed_function_state": ";".join(association["state"]),
            "resources": ";".join(association["resources"]),
            "outputs": "recipe-defined render targets are reconciled during graph integration",
            "setting_dependencies": "dx10Options branches retained as structural configuration inputs",
            "duplicate_or_wrapper_group": duplicate_group.get(recipe_key, ""),
            "target_r5_family_entry": target,
            "distinguishing_behavior": rationale,
            "structural_variants": structural_variants([], family),
            "parity_scenes": parity_for(family, Path(str(association["recipe"])).stem),
            "status": status,
            "evidence": rationale if status.startswith("excluded") else "recipe pass association and ordered fixed state captured from layered source",
        })

    for setting in settings:
        setting_is_ssfx = "ssfx" in str(setting["name"]).lower()
        rows.append({
            "row_kind": "renderer-setting",
            "original_path": f"src/Layers/xrRender/xrRender_console.cpp:{setting['registration_line']}",
            "archive_sha256": "",
            "overlay_sha256": "",
            "selected_layer": "tracked-engine-source",
            "selected_sha256": sha256(console_path),
            "stage_entry": f"setting:{setting['name']}",
            "include_closure": "",
            "recipe_association": "",
            "ordered_macros": "",
            "fixed_function_state": "",
            "resources": "",
            "outputs": "visible renderer behavior under the registered value",
            "setting_dependencies": str(setting["name"]),
            "duplicate_or_wrapper_group": str(setting["symbol"]),
            "target_r5_family_entry": "" if setting_is_ssfx else f"settings/{setting['name']}",
            "distinguishing_behavior": f"{setting['command_class']}; accepted registration arguments: {setting['accepted_arguments']}",
            "structural_variants": str(setting["r5_representation"]),
            "parity_scenes": "same save and fixed camera at minimum, default, maximum, and every token value",
            "status": "excluded-with-evidence" if setting_is_ssfx else "mapped",
            "evidence": "SSFX is explicitly deferred to the later separate shader-mod corpus" if setting_is_ssfx else "R4 consumers: " + (";".join(setting["r4_consumers"]) or "registration-only or indirect consumer; retain console identity pending Phase 2 wiring"),
        })

    for identity in runtime_identities:
        stage_arguments = [str(value) for value in identity["stage_arguments"]]
        literal_names = [value.strip('"\'') for value in stage_arguments if value.startswith(('"', "'"))]
        classifications = [family_for(name) for name in literal_names]
        excluded_classification = next((item for item in classifications if item[0] == "excluded"), None)
        family_probe = next((name for name in reversed(literal_names) if name not in {"null", "dumb"}), literal_names[0] if literal_names else "runtime")
        family, target, rationale = excluded_classification or family_for(family_probe)
        resolved_sources = sorted({
            selected[key].name for key in keys
            if selected[key].stem.casefold() in {name.casefold() for name in literal_names}
        })
        status = "excluded-with-evidence" if family == "excluded" else "mapped"
        rows.append({
            "row_kind": "runtime-pass-identity",
            "original_path": f"{identity['source']}:{identity['line']}",
            "archive_sha256": "",
            "overlay_sha256": "",
            "selected_layer": "tracked-engine-source",
            "selected_sha256": sha256(REPO / str(identity["source"])),
            "stage_entry": f"{identity['call']}({';'.join(stage_arguments)})",
            "include_closure": "",
            "recipe_association": "",
            "ordered_macros": "runtime C++ branch and generated shader-name suffixes retained",
            "fixed_function_state": ";".join(str(value) for value in identity["fixed_state_arguments"]),
            "resources": "resolved selected sources: " + (";".join(resolved_sources) or "dynamic/builtin/source-gap identity retained for Phase 2 reconciliation"),
            "outputs": "R4 pass target at the cited call site",
            "setting_dependencies": "R4 C++ conditions at the cited call site",
            "duplicate_or_wrapper_group": f"runtime:{identity['call']}:{'|'.join(stage_arguments)}",
            "target_r5_family_entry": target or "",
            "distinguishing_behavior": rationale,
            "structural_variants": "literal and dynamically constructed stage identities remain distinct until Phase 2 compile/reflection reconciliation",
            "parity_scenes": parity_for(family, family_probe),
            "status": status,
            "evidence": rationale if status.startswith("excluded") else "reachable R4/shared renderer pass construction site retained with stage and fixed-state arguments",
        })

    fieldnames = list(rows[0])
    with LEDGER.open("w", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=fieldnames, lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)

    extracted_outputs = sorted(path for path in ARCHIVE_SHADERS.rglob("*") if path.is_file())
    manifest = {
        "schema": 1,
        "canonical_archive": str(ARCHIVE),
        "canonical_archive_sha256": sha256(ARCHIVE),
        "layering": "tracked gamedata/shaders/r3 path wins over same-name canonical archive path",
        "archive_file_count": len(archive_files),
        "all_extracted_shader_file_count": len(extracted_outputs),
        "tracked_overlay_file_count": len(overlay_files),
        "selected_file_count": len(selected),
        "files": [
            {
                "logical_path": f"shaders/r3/{selected[key].name}",
                "archive_sha256": sha256(archive_files[key]) if key in archive_files else None,
                "tracked_overlay_sha256": sha256(overlay_files[key]) if key in overlay_files else None,
                "selected_layer": "tracked-overlay" if key in overlay_files else "canonical-archive",
                "selected_sha256": sha256(selected[key]),
            }
            for key in keys
        ],
        "all_extracted_outputs": [
            {
                "path": str(path.relative_to(WORK / "r4-reference")),
                "sha256": sha256(path),
            }
            for path in extracted_outputs
        ],
    }
    (WORK / "r4-reference/extraction-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    inventory = {
        "schema": 1,
        "file_counts_by_suffix": dict(sorted(Counter(path.suffix or "<none>" for path in selected.values()).items())),
        "include_closures": {selected[key].name: closures[key] for key in keys},
        "unresolved_includes": {selected[key].name: values for key, values in unresolved_includes.items() if values},
        "recipe_associations": recipe_associations,
        "exact_duplicate_groups": {digest: sorted(names) for digest, names in hashes.items() if len(names) > 1},
        "runtime_pass_identities": runtime_identities,
        "renderer_settings": settings,
    }
    (ANALYSIS / "semantic-inventory.json").write_text(json.dumps(inventory, indent=2) + "\n", encoding="utf-8")

    status_counts = Counter(row["status"] for row in rows)
    row_kind_counts = Counter(row["row_kind"] for row in rows)
    family_counts = Counter((row["target_r5_family_entry"].split("/", 1)[0] or "excluded") for row in rows)
    unresolved_count = sum(len(values) for values in unresolved_includes.values())
    report = f"""# R5 R4 Gameplay Shader Corpus Census

Generated from the immutable canonical R4 archive and the tracked engine R3
overlay. The CSV ledger is an audit and migration artifact, not a runtime
manifest or a declaration that two pipelines are compatible.

## Provenance

- Canonical archive: `{ARCHIVE_DISPLAY}`
- Archive SHA-256: `{sha256(ARCHIVE)}`
- All extracted shader files (R1/R2/R3/shared): {len(extracted_outputs)}
- Archive R3 files: {len(archive_files)}
- Tracked overlay files: {len(overlay_files)}
- Layered selected files: {len(selected)}
- Recipe pass associations: {len(recipe_associations)}
- Runtime `r_Pass`/`r_TessPass`/`r_ComputePass` identities: {len(runtime_identities)}
- Shader-affecting renderer settings inventoried: {len(settings)}

The ignored extraction manifest records both archive and overlay hashes. A
tracked overlay wins only for the selected layered view; the archive bytes and
hash remain separately recorded.

## Closure gate

- Ledger rows: {len(rows)}
- Row kinds: {json.dumps(dict(sorted(row_kind_counts.items())), sort_keys=True)}
- Mapped: {status_counts['mapped']}
- Excluded with evidence: {status_counts['excluded-with-evidence']}
- Unclassified: {status_counts['unclassified']}
- Unresolved include references: {unresolved_count}

Target-family row counts: {json.dumps(dict(sorted(family_counts.items())), sort_keys=True)}

Every selected source and every parsed recipe `shader:begin` association has a
terminal Phase-1 classification. Exclusion is limited to ordinary 2D UI,
fonts/video, crosshair/indicator, editor paths, and explicit SSFX runtime pass
identities already outside the approved gameplay rewrite. HUD-world, scope,
PDA, night-vision, weapon, and non-SSFX gameplay overlay paths remain mapped.

## Evidence and limitations

- `docs/rendering/r5-r4-gameplay-shader-ledger.csv` is the tracked row-level map.
- `_build/r5-shader-migration/r4-reference/extraction-manifest.json` records byte provenance.
- `_build/r5-shader-migration/analysis/semantic-inventory.json` records include closures, recipes, exact duplicates, C++ pass identities, and console settings.
- `tools/r5_shader_corpus_inventory.py` regenerates the inventory and ledger from the extracted snapshot and tracked overlay.
- Regex extraction preserves source spelling and line evidence but does not execute Lua recipes or the HLSL preprocessor. Ordered runtime recipe branches are therefore explicitly marked for source review rather than guessed.
- Unresolved include references can be compiler/system includes or source gaps; they are listed verbatim in ignored evidence and must be resolved before the affected representative shader passes Phase 2.
- Family assignment is architectural intent. Pipeline merging remains gated by reflected ABI, fixed state, topology, attachment/output, sample-count, and parity evidence.

Regenerate after refreshing the serialized archive extraction:

```text
python3 tools/r5_shader_corpus_inventory.py
```
"""
    REPORT.write_text(report, encoding="utf-8")

    print(json.dumps({
        "selected_files": len(selected),
        "recipe_associations": len(recipe_associations),
        "runtime_identities": len(runtime_identities),
        "settings": len(settings),
        "ledger_rows": len(rows),
        "status_counts": status_counts,
        "family_counts": family_counts,
        "row_kind_counts": row_kind_counts,
        "unresolved_include_references": unresolved_count,
    }, indent=2, default=dict))


if __name__ == "__main__":
    main()
