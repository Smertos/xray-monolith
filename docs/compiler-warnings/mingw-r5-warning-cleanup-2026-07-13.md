# MinGW R5 warning cleanup — bounded batch 1

## Baseline

| Field | Value |
|---|---|
| Linear issue | XRA-177 |
| Source log | `_build/validation-logs/r5-mingw-vulkan-build-final2.log` |
| Build result | Success (`EXIT_CODE=0`) |
| Preset | `mingw-r5-vulkan`, Release, Ninja |
| Compiler | MinGW GNU C/C++ 16.1.0 |
| Baseline revision associated with this cleanup | `d7a11c76141e4b9c8458dae2ae24d22f55206bfa` |
| Literal `: warning:` lines | 25,165 |
| Source-located warning emissions parsed | 25,163 |
| Reproducible canonical sites | 749 (`path:line:column:warning-option`) |

The parser intentionally counts only diagnostics with a source `path:line:column`; two driver-level `cc1plus` warnings are excluded from its source-site census. The build log does not embed its Git revision, so the revision above identifies the branch used for this cleanup rather than a cryptographic identity carried by the historical log. Emission counts are dominated by shared-header warnings repeated once per translation unit.

## Selected first batch

Only 18 canonical sites are targeted. Four additional warnings in `game_location_selector_inline.h` remain explicitly deferred.

| Source | Targeted warning | Before emissions | Before sites | Code correction |
|---|---|---:|---:|---|
| `src/xrGame/game_location_selector_inline.h` | Value returned from `void` getter | 403 | 1 | Return the existing `ESelectionType` |
| `src/xrCore/xr_ini.h` | Extra in-class qualification | 16 | 1 | Remove `CInifile::` from the declaration |
| `src/xrGame/Weapon.h` | Extra in-class qualification | 450 | 1 | Remove `CWeapon::` from the declaration |
| `src/xrGame/patrol_path.h` | Extra in-class qualification | 435 | 1 | Remove `CPatrolPath::` from the declaration |
| `src/xrGame/PHMovementControl.h` | Extra in-class qualification | 423 | 1 | Remove `CPHMovementControl::` from the declaration |
| `src/xrPhysics/PHItemList.h` | Dependent-base `size` not found | 758 | 1 | Use `this->size` |
| `src/xrServerEntities/object_cloner.h` | Missing dependent `typename` plus parser cascades | 2,324 | 4 | Add the two required `typename` keywords |
| `src/xrGame/graph_edge_inline.h` | Dependent-base calls not found | 2,928 | 6 | Use `this->vertex()` and `this->weight()` |
| `src/xrServerEntities/PropertiesListTypes.h` | Dependent-base `GetValue()` not found | 1,726 | 2 | Use `this->GetValue()` |
| **Total targeted** |  | **9,463** | **18** |  |

Expected residual in `game_location_selector_inline.h`: 700 emissions / 4 sites from incomplete `CLevelGraph` and non-dependent `ai()` lookup. Those require include/dependency analysis and are not part of this batch.

## After validation

The final R5 build recompiled 1,800 steps and linked successfully. The same parser and canonicalization rules were applied to both logs. The historical baseline executed 1,913 steps, so aggregate whole-log counts are recorded as observed values rather than a coverage-equivalent global reduction.

| Metric | Before | After | Change |
|---|---:|---:|---:|
| Literal `: warning:` lines observed | 25,165 | 15,694 | -9,471 |
| Source-located emissions parsed | 25,163 | 15,692 | -9,471 |
| Canonical sites observed | 749 | 723 | -26 |
| Warning emissions in changed source files | 10,163 | 700 | -9,463 |
| Canonical sites in changed source files | 22 | 4 | -18 |
| Targeted emissions | 9,463 | 0 | -9,463 |
| Targeted canonical sites | 18 | 0 | -18 |
| New canonical sites in changed files | 0 | 0 | 0 |

All 18 allowlisted sites disappeared. The four remaining changed-file sites are exactly the predeclared `CLevelGraph` incomplete-type and non-dependent `ai()` warnings in `game_location_selector_inline.h` (700 emissions total). The eight other absent sites are seven ReShade attribute diagnostics and one SDK Theora diagnostic from 113 baseline-only build actions; they are omitted compilation coverage, not fixes or compiler variance. This does not affect the selected-site result because all changed-header dependents were rebuilt and no changed file introduced a new site.

Validation evidence:

- Native CTest: 12/12 passed.
- MinGW profiled DX11: 1,798/1,798 steps, exit 0.
- MinGW R5 Vulkan: 1,800/1,800 steps, exit 0.
- Final census: `_build/validation-logs/warning-cleanup-r5-batch1/final-census.json`.

## Hard and deferred warnings

These counts are emission counts from the baseline and can overlap where a diagnostic belongs to both a compiler family and a named subsystem.

| Disposition | Warning family | Emissions | Unique sites | Representative paths | Why deferred | Revisit prerequisite |
|---|---|---:|---:|---|---|---|
| Defer | Broad template lookup / `-fpermissive` | 19,496 total; 14,164 after excluding `associative_vector` and `ISpatial`; 4,701 after also removing this batch’s 9,463 targeted emissions | Many | `src/xrGame/*_inline.h`, `src/xrServerEntities/*` | Cross-cutting dependent-name and parser debt; global mechanical edits can change overload lookup | Separate bounded issue with per-template instantiation tests |
| Defer, high value | `associative_vector` identifier and iterator defects | 4,740 | Multiple | `src/xrServerEntities/associative_vector_inline.h` | Apparent real defects, but hinted insertion and relational operators need a focused container test and boundary analysis | Add isolated container tests before editing |
| Defer | Incomplete-type and include-order warnings | 2,169 | Many | `memory_manager_inline.h`, `abstract_location_selector_inline.h`, `game_location_selector_inline.h` | Fixes may introduce include cycles or move template definitions | Dedicated include-boundary investigation |
| Defer, correctness-sensitive | `ISpatial` pointer truncation | 592 | 4+ | `src/xrCDB/ISpatial.h:151-154` | Encodes 32/64-bit representation and possibly serialization/tagging assumptions | Define node representation and compatibility contract |
| Defer | ABI/layout attributes and exception specifications | 140 | Multiple | `_vector4.h`, `Model.cpp`, `xrMemory.h` | Alignment, packing, allocation, TLS, and ABI consequences | Cross-compiler `sizeof`/`alignof` and binary-boundary audit |
| Exclude | Third-party, generated, SDK, and system headers | 88 | 18 | `src/3rd party`, `sdk`, MinGW headers | Different ownership and upstream provenance | Explicit upstream update or vendoring approval |
| Defer | Mutable string APIs | 446 | Many | `script_ini_file_script.cpp`, `x_ray.cpp` | Requires mutability and ownership analysis across call chains | Dedicated `char*`/`const char*` API migration |
| Defer | Unclear missing returns | 1,715 | Multiple | `MathUtils.h`, `WeaponKnife.h`, `xrCDB.h` | Choosing a value may hide a logic defect or alter an unreachable contract | Call-site and runtime-path investigation |
| Defer | Cross-translation-unit `IC` / inline ownership | 887 | 11 | `UIWindow.h`, `stalker_movement_manager_base.h` | Linkage changes need both compiler families and full links | Focused symbol/linkage issue |
| Defer | Scalar `NULL` | 43 | About 40 | `ISpatial.cpp`, `Actor.cpp`, `IGame_Persistent.cpp` | Usually easy, but each API’s sentinel semantics must be checked | Per-site contract triage |
| Defer, possible bug | Ignored `std::unique` result | 1 | 1 | `UIDragDropListEx.cpp:855` | Likely behavior-changing deduplication bug, not cosmetic cleanup | Focused UI-container behavior test |
| Defer | Narrowing and bitfield overflow | 8 | 8 | `dxConsoleRender.cpp`, `ai_sounds.cpp`, `HWCaps.cpp` | Some sites represent actual data loss and need domain ranges | Range and representation validation |
| Defer | Preprocessor compatibility warnings | 171 | Multiple | `Physics.h`, `xrCDB.h`, `PHFracture.h` | May encode compiler/platform compatibility policy | Cross-compiler macro audit |

## Scope guarantees

- No warning flags or warning levels are changed.
- No suppression pragmas are introduced.
- No third-party/generated/system source is edited.
- No packing, alignment, allocator, serialization, or public ABI work is included.
- No additional warning family enters batch 1 during validation.
