# R5 Full R4 Lighting Design

## Objective

Reimplement the complete R4 lighting system in R5 using Vulkan 1.3 while
reusing the existing R4 HLSL shader corpus as the shader authority.

This is one lighting-parity milestone. Its implementation may proceed through
internal evidence gates, but it is not complete merely because one scene looks
convincing.

## Parity Boundary

The required denominator is every R4 lighting and shadow behavior reachable
in the canonical Anomaly snapshot. This includes relevant shader variants,
renderer options, and MSAA branches.

Each lighting capability must finish as either:

- `parity-proven`; or
- `excluded-with-evidence` because the canonical snapshot cannot select it.

R4 defines observable behavior and shader equations. R5 owns the Vulkan
resource model, synchronization, descriptor organization, pipeline creation,
and scheduling.

## Approach

R5 will reproduce R4's deferred lighting dataflow in Vulkan rather than:

- building a general D3D11 state-machine emulator; or
- replacing R4 lighting with new clustered, forward+, or otherwise rewritten
  lighting equations.

The chosen flow is:

```text
R4 HLSL and includes
        |
        v
      DXC
        |
        v
      SPIR-V
        |
        v
semantic resource and pipeline recipes
        |
        v
Vulkan 1.3 frame execution
```

The existing runtime DXC and shader-cache path remains the compilation
authority. R5 maps R4 constants, textures, samplers, render targets, and
pipeline state onto Vulkan resources. Compatibility changes to shared HLSL are
allowed only when required by Vulkan or SPIR-V and when they preserve the R4
equations. Every such change must retain shader provenance.

No replacement lighting or composition shader may be introduced as a visual
approximation.

## Frame Dataflow

### 1. Surface Production

R5 produces the complete surface contract consumed by reachable R4 lighting:

- depth and coverage;
- view-space position;
- normal and material identity;
- albedo and gloss;
- hemisphere and ambient terms;
- any additional channel consumed by a reachable lighting, shadow,
  volumetric, or combine shader.

All producing geometry families must agree with the R4 encode/decode
semantics. Alpha testing, stencil or mask meaning, MSAA coverage, and depth
convention are defined once for all producers and consumers.

### 2. Shadow Production

R5 produces the shadow views and resources needed by:

- sun cascades;
- spot lights;
- point and omnipart lights;
- foliage and detail casters;
- translucent caster behavior;
- HUD-mode lights where reachable.

R5 may use Vulkan-native images and allocation internally, but shadow
selection, filtering, bias, cascade behavior, caster coverage, and overflow
policy must reproduce R4's observable results.

### 3. FP16 Light Accumulation

Lighting accumulates into an FP16 RGBA target equivalent in purpose to R4's
`D3DFMT_A16B16G16R16F` accumulator.

The accumulation system covers all reachable R4 contributions:

- direct sun;
- point and spot lights;
- reflected or GI lights;
- emissive contribution;
- ambient and hemisphere lighting;
- volumetric light contribution.

R5 may choose Vulkan render passes, dynamic rendering, graphics stages, or
compute stages internally only when the existing R4 shader behavior and
observable ordering remain intact.

### 4. Environment Inputs

One immutable per-frame environment description supplies:

- sun direction and color;
- ambient and hemisphere color;
- sky and environment maps;
- fog color, range, and density;
- other environment constants consumed by reachable R4 lighting or combine
  shaders.

Lighting, fog, exposure, and composition must consume the same mixed
environment state.

### 5. Combine, Exposure, and SDR Output

R5 restores the existing R4 `combine_1` behavior and its required resources.
It also restores:

- luminance reduction;
- exposure history and adaptation;
- tonemapping;
- environment and fog composition;
- conversion into the ordinary SDR image presented by the swapchain.

HDR10 and display-HDR presentation are not part of this milestone. Internal
FP16 lighting is required even when the output display supports only SDR.

### 6. Forward and Overlay Ordering

Forward geometry, HUD, camera-attached HUD, UI, fonts, console, and related
overlays retain their R4-relative ordering around lighting and composition.
This milestone implements only the ordering and inputs required to preserve
the lit scene; unrelated post-processing features remain owned by later
renderer-parity work.

### 7. Render Object Specific Lighting

R5 replaces constant or inert render-object-specific lighting results with
meaningful R4-equivalent values for:

- luminance;
- hemisphere contribution;
- sun contribution;
- hotness;
- glowing state.

These results remain available to game and renderer consumers that rely on
R4's ROS behavior.

## Vulkan Execution Model

R5 expresses the frame as explicit stages over named semantic resources.
Vulkan image formats, layouts, barriers, descriptor sets, and lifetime state
remain backend-private.

The implementation may use:

- Vulkan 1.3 dynamic rendering;
- synchronization2-style stage, access, and layout declarations;
- Vulkan 1.3 dynamic state;
- backend-private shadow atlases or layered images.

Dynamic-rendering local reads must not be assumed on the Vulkan 1.3 floor.
Any stage reading a previous output uses an explicit sampled or storage image
transition unless a classic subpass is deliberately retained.

Required device features are queried and enabled explicitly. Missing required
capability produces a typed startup or pipeline failure rather than silently
disabling a lighting path.

## Failure Handling

- Missing shader source, include, entry point, or required variant is fatal to
  the affected parity milestone and names the R4 shader identity.
- DXC diagnostics and shader provenance are retained.
- Descriptor and constant mismatches identify the semantic resource name.
- Frame-graph validation rejects undeclared reads, writes, or incompatible
  layouts before command submission when practical.
- Shadow-capacity overflow follows an explicit R4-compatible quality policy
  and is observable in diagnostics.
- Device or swapchain recreation rebuilds only extent- or format-dependent
  lighting resources.
- No failure path falls back to the removed unlit or invented compose path.

## Validation

Implementation proceeds through the following internal evidence gates:

1. Compile every reachable lighting, shadow, volumetric, luminance, and
   required combine variant from the R4 shader corpus to SPIR-V.
2. Validate isolated G-buffer channel probes against R4.
3. Validate unshadowed sun, point, spot, ambient, hemisphere, reflected, and
   emissive contributions.
4. Validate sun cascades and local-light shadows, including foliage,
   translucent casters, and relevant MSAA behavior.
5. Validate environment, fog, luminance adaptation, tonemapping, and SDR
   output.
6. Validate volumetric lighting and ROS outputs.
7. Compare fixed R4 and R5 captures for canonical indoor, outdoor, day,
   night, moving-light, mixed-shadow, and overflow scenarios.
8. Run the real detached Anomaly save with Vulkan validation enabled and
   verify gameplay, UI, clean shutdown, and resource accounting.

Each gate leaves source-backed or runtime evidence. A screenshot cannot by
itself prove shader coverage, resource ordering, temporal exposure, ROS,
shadow overflow, or lifecycle correctness.

## Explicit Exclusions

This milestone does not implement unrelated post-processing merely because
R4 schedules it near combine. Later renderer-parity work owns features such
as:

- SSAO, HDAO, and SSFX AO or indirect lighting;
- SSR and SSS;
- bloom and lens effects beyond inputs strictly required by lighting combine;
- TAA, SMAA, motion blur, depth of field, and LUT grading;
- rain, wetness, water effects, gas mask, night vision, and heat vision;
- distortion and scope effects;
- HDR10 and display-HDR output.

If an excluded effect supplies a value that a required R4 lighting shader
cannot execute without, the lighting milestone supplies the neutral
R4-compatible input and records that limitation. It does not claim parity for
the excluded effect.

## Completion Condition

The milestone is complete when:

- every reachable R4 lighting-ledger row is `parity-proven` or
  `excluded-with-evidence`;
- existing R4 lighting shaders, rather than replacement shaders, generate the
  lit scene;
- shadows, volumetrics, environment lighting, fog, exposure, SDR composition,
  and ROS behave equivalently in the declared scenarios;
- Vulkan validation reports no errors attributable to the lighting graph;
- the canonical Anomaly save remains playable; and
- no unlit or invented composition fallback remains.
