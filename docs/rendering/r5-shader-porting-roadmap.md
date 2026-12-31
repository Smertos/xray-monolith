# R4 to R5 Shader Porting Roadmap

This document is the authoritative progress ledger for the renderer's current
major goal: port, rewrite, or deliberately prune the complete R4 DirectX 11
shader corpus while preserving visible behavior in the R5 Vulkan renderer.

The roadmap is functionality-first. A different implementation is expected when
Vulkan benefits from it. Vertex pulling, bindless resources, indirect drawing,
and render-graph layout are supporting choices. They do not prove that an R4
feature is present.

## Snapshot and accounting contract

Snapshot date: 2026-12-28.

- The exhaustive denominator is the 449 files under
  `_build/runtime/unpacked-anomaly-shaders/shaders/r3/`: 247 pixel shaders,
  101 vertex shaders, 62 recipe scripts, 30 headers, 4 geometry shaders,
  2 domain shaders, 2 compute shaders, and 1 hull shader.
- The 325 identities in
  `_build/xra137/reachable/r4-cache-manifest.json` are a runtime-cache
  cross-check. They strengthen evidence that a family mattered in observed R4
  runs, but they are not a complete denominator. Of these identities, 237
  resolve to a file in this corpus and 88 are cache-only identities.
- The existing
  [corpus census](r5-r4-gameplay-shader-corpus.md) and
  [row-level ledger](r5-r4-gameplay-shader-ledger.csv) remain the detailed
  source, include, recipe, setting, and target-family evidence. Their layered
  source denominator is 459, so this roadmap does not copy that number.
- R5 currently has 45 HLSL files under `gamedata/shaders/r5/`. The active
  gameplay graph has 53 nodes, which use 26 of these files; most others are
  shared headers. Source count is not completion count.
- This is a conservative source audit. The game was not run and no paired R4/R5
  capture was made for it. Therefore no family is marked `Functionally ported`
  or `Parity proven` in this snapshot.

Every R4 file appears exactly once in the exhaustive inventory. A family status
applies to all listed files unless a narrower row explicitly overrides it.

## Color contract

R5 follows R4's DX11 color path. All color is display-encoded from texture load
to the screen; no pass converts to or from linear light.

| Step | R4 | R5 |
|---|---|---|
| Textures | UNORM, never sRGB | Same. `parse_dds` honors only a format that a DDS file declares itself. `texture_lod` and `reduce_lod_texture_list` skip the largest mips as in R4. |
| Light | Accumulated and multiplied by encoded albedo in `combine_1.ps` | Same maths in `deferred_light.hlsl` |
| Fog | Mixed into lit geometry before the tone curve | Same, in `deferred_light.hlsl`. `clouds.hlsl` blends the sky over it afterwards |
| Exposure | One adaptive scale for combine, sky, and clouds | Same, from `gameplay_exposure` |
| Tone curve | Applied in `combine_1.ps` and `sky2.ps`, not to clouds | `common/tonemap.hlsl`, in the same places |
| Sky blend | After the curve, by the squared fog factor | Same |
| Rain, particles, UI | Drawn over the tone-mapped 8-bit image, which clamps every blend | Same. Rain and particles use an `image2d<display_color>` target, which is 8-bit UNORM. |
| Output | 8-bit UNORM backbuffer | UNORM swapchain. On an sRGB swapchain, `common/present.hlsl` cancels the encoding. |
| Brightness, contrast, and gamma | Gamma curve of the monitor, in exclusive fullscreen only | The same curve in `common/present.hlsl`, in every screen mode. Screenshots and save pictures do not contain it, as in R4. |

New shaders must keep this contract. `xray.r5_vulkan_device` renders the
production graph on software Vulkan and compares pixels with values computed
from the R4 shaders. That is not runtime evidence from the game.

## Terms and status rules

These terms are also consistent with the local
`.scratch/UBIQUITOUS_LANGUAGE.md` glossary.

- **R4 behavior**: the visible result and game-facing controls produced by the
  DirectX 11 renderer. R4 is the behavioral oracle.
- **R5 replacement**: the Vulkan shader, pipeline, or deliberate removal that
  owns the same behavior. It does not need a one-to-one file shape.
- **Active**: the replacement is selected by the runtime graph or another live
  render path. Merely compiling or appearing in a shader census is not active.
- **Parity evidence**: a repeatable comparison that shows the same feature in R4
  and R5 under named scene, weather, time, and renderer settings.

Status meanings:

| Status | Meaning |
|---|---|
| `Parity proven` | Active R5 behavior matches R4 in repeatable, documented comparisons for the family's important variants. |
| `Functionally ported` | The complete visible feature is active and validated, but exhaustive R4 comparison is still incomplete. |
| `Partial` | A visible subset is active; important R4 behavior is missing or unproven. |
| `Infrastructure only` | Types, uploads, shader source, compilation, or a graph node exist, but the feature is not active end to end. |
| `Pending` | No live R5 replacement was found. |
| `Prune candidate` | The source may be a wrapper, fallback, editor/test path, or obsolete DX11 split. Consumer proof is required before deletion. |
| `Not applicable` | Evidence proves that the R4 behavior must not exist in R5. Use sparingly and record the reason. |

Evidence progresses in this order:

1. R4 source or recipe is inventoried.
2. An R4 cache identity or C++ pass selection shows observed use.
3. R5 source and resource contracts exist.
4. The R5 runtime activates the replacement and submits work.
5. A runtime capture proves the visible feature.
6. A controlled R4/R5 comparison proves parity.

Steps 1-3 are not functional completion.

## Current map

| Functional family | R4 files | Cache identities | Roadmap status |
|---|---:|---:|---|
| World geometry: opaque and alpha-tested materials | 77 | 36 | Partial |
| World geometry: terrain and detail blending | 4 | 4 | Partial |
| Models: rigid, skinned, and forward model materials | 32 | 44 | Partial |
| Vegetation: trees and grass/detail objects | 15 | 19 | Partial |
| Distance rendering: LOD and impostors | 2 | 2 | Partial |
| Lighting: base, emissive, and indirect | 9 | 3 | Partial |
| Lighting: local point and spot lights | 20 | 8 | Partial |
| Lighting: direct sun | 18 | 6 | Partial |
| Lighting: volumetric light and sun shafts | 37 | 17 | Partial |
| Lighting: ambient occlusion | 11 | 2 | Pending |
| Weather interaction: wet surfaces | 10 | 3 | Partial |
| Shadows: sun/local casters and filtering support | 13 | 18 | Partial |
| Environment: sky and clouds | 6 | 6 | Partial |
| Environment: rain streaks | 2 | 5 | Partial |
| Environment: water | 18 | 14 | Partial |
| Effects: particles and tracers | 15 | 11 | Partial |
| Effects: wallmarks and decals | 7 | 4 | Partial |
| Effects: distortion, emissive, flares, and portals | 15 | 16 | Partial |
| Effects: volumetric fluid simulation | 38 | 0 | Prune candidate |
| HUD/UI: base UI, fonts, indicators, and video | 9 | 5 | Partial |
| HUD/UI: scopes, PDA, masks, and night vision | 13 | 37 | Partial |
| Post: combine, exposure, tone mapping, and color | 16 | 10 | Partial |
| Post: bloom | 7 | 12 | Partial |
| Post: anti-aliasing and edge marking | 8 | 9 | Partial |
| Post: depth of field, blur, motion, and other filters | 5 | 13 | Partial |
| Support: shared shader library | 11 | 0 | Partial |
| Support: generic copies, wrappers, and stubs | 29 | 20 | Prune candidate |
| Prune review: editor and test-only sources | 2 | 1 | Prune candidate |
| **Total** | **449** | **325** | |

## Functional roadmap

### 1. World geometry and materials

| R4 functional family | R5 replacement and activation | Status | Functional difference and missing parity | Next visible milestone |
|---|---|---|---|---|
| Opaque, alpha-tested, bump, steep/parallax, lightmapped, detail, and A2C deferred materials (`deffer_base*`, tessellation support) | Active `gameplay_rigid` uses `r5/geometry/rigid_surface.hlsl:vs_rigid/ps_solid`, and alpha-tested surfaces `ps_cutout` or, near the camera, `ps_near_leaf`; all three share `r5_surface`. It samples base color, cuts at the alpha reference of R4 (200/255, and 96/255 for LODs), writes the G-buffer targets albedo (with gloss), normal, and material (12 bytes for each pixel), and carries hemi/emissive values. Models are cut when their `CBlender_deffer_model` record says so, as `models\\model_aref`, `model_fur`, and `lfo_black_lens_weapons` do; before, 335 stock model parts were drawn uncut. Lightmapped level geometry reads its hemisphere from the alpha of the third listed texture (`lmap#N_2`, R4 `s_hemi`) with a clamping sampler. R5 did not find that texture before and used the vertex value; captures of buildings and interiors from that time are not evidence. Bump maps, their `#` error textures, detail textures, and detail bump maps come from the `.thm` files and follow `sload.h`, with the gloss they carry. Vertices keep R4's tangent and binormal. Details stop at R4's `r_dtex_range`. `r2_steep_parallax` works as in `sload.h` up to 12 m, for the 355 stock textures whose `.thm` asks for it, on level surfaces with the `CBlender_deffer_flat` and `_aref` shaders. The High and Extreme presets of stock Anomaly switch it on; `rspec_default.ltx` does not. A change reaches only materials that load afterwards. | `Partial` | A2C/MSAA behavior, material response variants, and tessellation are not reproduced. Plain parallax is left out: every stock preset that sets `r2_parallax_h` sets it to 0. The green channel of the lightmaps is left out too: R4 reads it only with `USE_R2_STATIC_SUN`, and `r2_sun_static` is true only for the renderers R1 and R2a (`xr_ioc_cmd.cpp`). `xray.r5_vulkan_device` compares each texture combination with the R4 formulas; there is no runtime capture. The diffuse material curve is active: R5 reads the `.thm` material of the base texture and carries it in the material G-buffer target. | Match a representative opaque wall, alpha-tested fence, bump surface, detail surface, and lightmapped surface before expanding the material matrix. |
| Terrain and detail-layer blending (`deffer_impl*`) | The active rigid shader blends four terrain color/normal layers from a mask and reads the baked hemisphere from the base alpha, as `deffer_impl_flat.ps` does. The bump follows the vertex tangents, and the sun-shadow bias follows the geometry instead of the bump. Device tests compare the color, bump, and sunlit result with R4 formulas. Beyond `r_dtex_range` only the base texture remains, as in R4. | `Partial` | The visible four-layer path exists. Captures of `26c274f4` in Cordon at 11:00 show no dark patches on two ground views when sun shadows are off. The bump and bias fixes, the `ssfx_terrain` variants, and paired scene parity are unproven at runtime. | Validate one terrain tile from near to far in matched daylight and rain conditions. |

### 2. Models, vegetation, and distance rendering

| R4 functional family | R5 replacement and activation | Status | Functional difference and missing parity | Next visible milestone |
|---|---|---|---|---|
| Rigid and skinned models, model light planes, environment/self-light, and model distortion | `gameplay_rigid` draws both. It draws what the last frame showed; then `gameplay_cull_rest` tests the box of every other solid draw against the depth so far (`gameplay_farthest_depths`), and `gameplay_rigid_rest` draws those that are not hidden. `HiddenThingsAreNotMissed` compares the G-buffer with that of all draws while the camera moves and jumps. `gameplay_skinning` (`r5/compute/skinning.hlsl`) moves the vertices of characters, weapons, and other animated models once in each frame, with the weights and the formula of `skin.h`. All passes then draw them like rigid models. The CPU uploads only the bones, about 15 KB for an armed character. | `Partial` | `xray.r5_vulkan_device` compares models with one to four bones for each vertex, and hidden bones, with a CPU copy of the R4 formula: in the world, in the hands, as glass, in the distortion mask, and in the shadows of the sun and a lamp. No paired capture proves the animation, materials, or lighting in the game. For self-light models, forward model materials, light planes, and distortion, see section 5. | Compare one character and one weapon with R4: animation, texture, alpha, depth, and lighting. |
| Trees, static trees, and grass/detail objects | Active `vs_rigid` has tree/detail family branches with wind displacement and family-specific normals/hemi. Alpha-tested surfaces whose bounding sphere begins within 40 m are drawn twice: `gameplay_near_leaf_depth` writes their depth with `ps_cutout_depth`, which reads only the alpha, and `gameplay_near_leaves` shades the pixels of equal depth. `gameplay_far_leaves` draws the others, the LODs, the hands, and surfaces with steep parallax in one pass, the nearest first (`gameplay_leaf_order`). An alpha-tested surface whose texture has too little alpha everywhere stays out of all passes, such as the `trees_atp_*_frond` branches, whose stock textures are empty. `gameplay_grass` draws the grass itself (`vs_grass/ps_grass`, one instanced draw for each model and wind variant, 32 bytes for each piece), with the wind and the normal of `deffer_detail_*_flat.vs`. `r__detail_radius` sets its distance, as the stock presets expect (100 m by default); before, R5 stopped at 47.5 m. Grass casts sun shadows only with `r__enable_grass_shadow`, in the cascades that `ssfx_grass_shadows.x` selects; every stock preset turns it off. These shadows shrink from the distance that `ssfx_grass_shadows.y` gives, as in R4. | `Partial` | The broad motion exists. Grass shrinks with distance, because R5 uses the scale of the shared `CDetailManager`. The fade of single clumps (`SlotItem::alpha`) and the bending under characters and explosions (`ssfx_grass_interactive`) need the shaders of the SSS mod: R4 passes both, but no stock shader reads them. Branch/trunk splits, alpha-tested foliage coverage, lighting, local-light grass shadows, and R4 wind response are not proven. `SurfacesLookTheSameInEveryOrder` proves that the two passes and the order give the G-buffer of one pass without order bit for bit, on a software driver; there is no runtime capture of it. | Compare a tree line and grass patch at calm/high wind, near/far distance, and sun shadow. Compare the edge of the grass and the frame time at the presets default and extreme. |
| LOD and impostor blending | Active `vs_rigid/ps_cutout` has an LOD family path with dual UV sampling, blend, alpha fade, packed normal, and hemi scaling. The `_nm` atlas is bound to the normal slot. LODs use material coordinate 0, as `lod.ps` writes. | `Partial` | The core blend is present, but the corrected normals have no runtime capture. Selection thresholds, cross-fade stability, normal orientation, lighting, and impostor parity remain unproven. | Capture a repeatable camera walk through one object LOD transition without popping or lighting discontinuity. |

### 3. Lighting and shadows

| R4 functional family | R5 replacement and activation | Status | Functional difference and missing parity | Next visible milestone |
|---|---|---|---|---|
| Base, emissive, hemisphere, ambient, and indirect lighting | Active `r5/lighting/deferred_light.hlsl` applies ambient, hemisphere, sun, and local diffuse light with R4's formulas. The hemisphere follows `hmodel.h`: hemisphere color times the `#small` sky cube along the normal, squared, times the material curve of the baked hemisphere. All terms read R4's 8-bit `s_material` table: diffuse from N.L, specular from N.H. Each light carries the strength of `u_diffuse2s` (`r2_gloss_*`, `ssfx_gloss_*`), and combine multiplies the accumulated color and strength by the gloss, as `combine_1.ps` does. In rain, the wet reflection of `hmodel.h` is added. `models\\selflight*` replace the sun light with their constant, as the `accum_emissive*` passes do. World positions come from depth through a true 4x4 inverse, with separate inverses for the HUD and camera-attached HUD projections; the depth tells the hands from the world. The shader must stay small enough for 16 pixels in a thread on Intel GPUs, where one more copy of a shadow filter halves its speed; the comments at `r5_local_light` say how. | `Partial` | Diffuse and specular terms match values computed from the R4 shaders in `xray.r5_vulkan_device`; there is no runtime capture. Surfaces with a bump map take their gloss from it, as `sload.h` does; the others keep R4's flat gloss of 2/255. `r2_gi`, off by default as in R4, adds bounce lights: `rebuild_r4_indirect_lights` traces rays from each light against the level, with `r2_gi_photons`, `_clip`, and `_refl`. `r2_gi_depth` has no effect, also in R4. AO is absent. `r2_sun_lumscale`, `_hemi`, `_amb`, and `_color` now scale the light; R5 used to reject them as unknown commands. Moving objects receive the sky through the hemisphere cube of `CROS_impl`; R5 compiles the unchanged `LightTrack.cpp` of R4 for it. Rays find the open sky and the lamps of `build.lights` around each object, and the result eases in over time (`r2_dhemi_*`). HUD models use the light of the player. R5 traces at most 34 objects in one frame, about 170 rays; R4 has no limit. The trace also feeds the game again: rain sound and drops indoors, ambient sounds, and how well enemies see the player. Captures taken before the world-position and color fixes are not evidence. | Match a lit indoor/outdoor material set before adding more light types. |
| Point and spot lights, shadowed/unshadowed/translucent variants | The same active fullscreen deferred shader applies up to 256 point/spot records. With more than two of them, `gameplay_light_tiles` first finds the lights that can reach each tile of the screen, from the depths of `gameplay_cell_depths`, and a pixel visits only those; the picture stays the same. The shader uses R4's range attenuation, linear in the squared distance over 95% of the range. CPU selection now prioritizes distance to each light's influence volume, so a large nearby campfire/fixture light is not displaced by a smaller light whose center is closer. Spots project `lights\\lights_spot01` or their own texture, which also scales the highlight. Shadowed lights fade like `light::get_LOD`. Spots in HUD mode move into the world projection as in `hud_light_apply`, which this fork added in 2025. Point lights in HUD mode are not drawn: in stock R4 their stencil volume uses another near plane than the hands and marks nothing (`r4_marks_no_pixel`). The lighting finds the hands there too (`r5_lit_position`), because the G-buffer of R4 keeps only their view depth. As the stencil of R4 does, a light reaches the hands only if its volume holds the point 0.2 m from the camera on the view ray. Lights of the level file are not drawn without `r2_allow_r1_lights`, as in `CLight_DB::add_light`; the lightmaps already hold them. | `Partial` | `xray.r5_vulkan_device` compares lit, textured, and shadowed spots with R4 formulas; no game capture yet. Shadowed point lights use six maps, as `light::export_` does, but R5 skips the faces that light nothing in view. `xray.r5_vulkan_device` compares the light of a lamp beside the hand, a head torch, a muzzle flash, a fire, and a lamp on the hands with a CPU copy of both rules. A pixel of the hands takes the shadow map of the side on which it lies, where R4 takes that of the side with the near point; the two differ only right beside a lamp. It has no translucent accumulation or MSAA variants. | Match one lamp, one campfire, and one flashlight cone with R4. |
| Direct sun near/far/mask variants | The active deferred shader samples three graph-owned sun maps: 20 m wide as in R4, 64 m, and one for the whole view up to 160 m. The first map that holds a surface serves it, as in R4, and the maps blend at their borders (`sun_maps.hlsl`). The first two keep their texels at the same places of the world when the camera walks, turns or zooms. Edges are those of `shadow_pcss`, with the samples of R4 from Medium on, without its gap of 0.0001 of the depth at the foot of things. `r2_sun_quality` sets the size of the maps and the filter: Low has a quarter of the pixels and one sample ([sizes](r5-console-commands.md#sun-quality)). Receivers use a normal offset of 1.5 * sqrt(2) shadow texels scaled by the sine of the sun angle, plus a constant half-texel depth bias. Casters come from the camera frustum, up to 160 m, swept 1,200 m toward the sun, so geometry and objects behind the camera and distant hills cast too. R4 does this for each cascade; R5 does it once, and the GPU sorts the draws into the cascades. | `Partial` | Before the sweep, only casters in the camera view cast a shadow; captures from that time miss tree shadows, for example. A unit test compares the caster volume with its definition, and `xray.r5_vulkan_device` checks a caster behind the camera. A unit test covers planar self-shadowing up to 85 degrees in all three cascades; the new bias has no runtime capture. `SunShadowsFollowTheQuality` compares the edge of a shadow at all five qualities with a CPU version of the R4 filters; no quality has been seen in the game. Stable cascade math, GPU culling, indirect caster draws, and receiver sampling pass the graph ABI tests and a native SyncVal gameplay smoke. The overcast smoke does not prove daylight image parity; min/max optimization, R4 material/specular response, translucent sun lighting, and sun-mask variants remain absent or unproven. | Validate a fixed clear-day save for stable receiver and alpha-tested foliage shadows. |
| Volumetric sun shafts | `sun_shafts.hlsl` follows `accum_volumetric_sun.ps`: it walks from each surface to the camera through the far sun shadow map (15, 25, or 30 samples by `r2_sunshafts_quality`) `gameplay_sun_shafts` adds the light to the scene after water, rain, and the transparent pass, and to the picture that the exposure follows, as `combine_volumetric.ps` does. The pass does not begin when the weather or the settings give no shafts. A picture that shows no sky and nothing that sees it has no shafts. `r2_sunshafts_mode volumetric`, which the default, high, and extreme presets set, turns it on; `r2_sunshafts_value`, `_min`, and the weather set the strength. | `Partial` | Captures of stock R4 showed the gap: a clear sky is 6 to 10 of 255 brighter in the color of the sun. `xray.r5_vulkan_device` compares lit and partly shaded rays with a CPU copy of the R4 formula; there is no R5 capture yet. The screen-space mode, which no preset sets, is absent. Each pixel offsets its samples by a computed pattern, where R4 reads a random texture. | Repeat the noon and sunset pairs, and look at light through trees and into a ruin. |
| Volumetric local lights | None, on purpose. | `Prune candidate` | `r2_volumetric_lights` is on in the default, high, and extreme presets, but stock Anomaly marks only 21 of the 1,132 lamps decoded from `all.spawn` (29 more did not decode). All 21 are equal and stand in one underground lab (`labc_lights_hanging_lamp_*`): green point lights with a shadow, a range of 7 m, brightness 0.25, and quality, intensity, and distance 0.25. By calculation, the haze of one lamp is a ball of 1.7 m radius that adds at most 2 to 3 of 255 in its center, before the exposure, and about 6 where three lamps stand together. No spot light has a cone, and device and zone configs turn it off. R4 of this fork instead gives a volume to every shadowed light, because `ssfx_volumetric` is on by default. R5 follows the original game. | None at stock settings. If a mod needs it, no ray march is necessary for point lights: the slices of `accum_volumetric.ps` add up to the integral of 1 - r²/a² along the view ray, with a = 0.95 * distance * range. Its strength per meter is 99 / (80 * 0.7071 * range) * intensity, times 0.27 for the averages of the noise and of `lights_spot01`. |
| SSAO/HBAO/HDAO/SSDO | No active AO node, and the R5 G-buffer has no AO value. Stock Anomaly switches AO off: `rspec_minimum.ltx` to `rspec_extreme.ltx` all set `r2_ssao st_opt_off` and `r2_ssao_mode disabled`, and `axr_main.script` loads `rspec_default.ltx` on the first start. R5 therefore matches R4 at stock settings. | `Pending` | AO as a player option is absent. | Owner decision: leave AO out, or port SSDO, which the options menu lists first. |
| Rain wetness: normal/gloss patch and apply passes | `r5/lighting/wet_surface.hlsl` holds the maths of `rain_patch_normal`, `rain_apply_normal`, and `rain_apply_gloss`. R4 changes its G-buffer in three passes; the deferred light does the same on the way, for all surfaces, objects, and the weapon. It splashes on ground, lets drops slide down walls, darkens the color, and adds gloss, up to 25 m away. `gameplay_wet_cull` and `gameplay_wet_occlusion` draw the level from straight above, as R4's 256x256 map, but on cells that are fixed to the world (`R5WetMap`, 4x4 cells of 24 m with 128 texels): a frame draws at most one cell, when it comes near the camera or when it is its turn again after 256 frames. The map of the streaks leans with the wind, so it cannot replace this one. `r3_dynamic_wet_surfaces` and its three settings work as in R4. The presets from `rspec_default` up switch it on. | `Partial` | `xray.r5_vulkan_device` compares ground, slopes, walls, ceilings, three distances, a weapon, and shelters with a CPU copy of the R4 formulas at two rain densities. There is no capture from the game. Four things differ: trees do not sway in the map, because it stays for many frames; R4 takes the blur of the shelter edges from random textures, R5 from a hash with the same reach; R4 repeats the edge of its map outside of it on two sides, and R5 has a map for 30 m to each side of the camera and takes the places behind it as open; and R5 reads the slices of `water_sbumpvolume.dds` as an array and blends two of them. In R4 the wetness follows the rain at once. Nothing dries slowly, because the stock shaders do not read `wetness_factor`. Without rain both rain maps stay empty; before, the map of the streaks was drawn in all weathers. | Compare R4 and R5 in heavy rain on terrain, a road, a wall, a car, and below a roof. |
| Sun/local shadow casters, alpha-tested/tree/model/terrain variants | Three graph-owned D32 sun maps have 1024 texels each at medium `r2_sun_quality`. Per-cascade GPU culling produces separate alpha-tested and opaque indirect streams, classified by material alpha mode, and includes characters; opaque casters run first with vertex-only depth pipelines, and then the alpha-tested ones, the nearest to the sun first (`gameplay_sun_order0` to `2`), so that few pixels have to read a texture. `gameplay_cell_depths` finds the nearest and the farthest surface in each cell of 8x8 pixels at 1080 rows, for the sun, the lamps, and the search for their outdated maps. From that, `gameplay_sun_views` first finds the rectangle and the depth of each map that the frame reads, also for the sun shafts; a map that no pixel reads is not drawn. The leaves of the game exist twice, wound both ways. The level loader puts one copy of each triangle first (`R5TriangleCopies.h`), and the maps of the sun and of lamps draw only these. The copies of leaves in the wind differ only in their sky light, so the vertices get the light of the back in a free byte, and the camera also draws one copy, from both sides (`OneCopyOfALeafLooksTheSame`). A mesh in which a triangle has no such partner is drawn as before. Casters whose shadow cannot fall into that rectangle, or that lie behind that depth, are left out, and cull distances drop the triangles beside it; `xray.r5_vulkan_device` compares the picture with whole maps. The levels store how much of the sky a surface sees, and what sees none of it cannot see the sun. So if a picture shows no sky and nothing that sees the sky, as in a cellar, no map is drawn and the sun lights nothing. An opening far away can be too small for that stored light and still let a low sun in, so the engine also tests a few lines of sight in each frame (`r5_sun_reaches_view`), and then the maps are drawn. R4 draws all maps there. | `Partial` | The double-buffered maps use 24 MiB, VMA graph allocation, Sync2 graph hazards, stable texel snapping, and alpha clipping. A native `quicksave_4` SyncVal sample measured about 2.04 ms total across culling and both caster streams (1.31/0.55/0.18 ms near/mid/far), with no synchronization hazard or graph fallback; that sample predates skinned casters and material-based classification. Local lights with a shadow share one 4096x2048 D32 atlas (32 MiB, kept between frames), up to 64 maps of 128 to 1536 texels in the sizes of `compute_xf_spot`; all maps shrink together when the atlas is full. One culling pass emits a caster for each map that it can reach, and two passes draw all maps. Casters are also collected in the view of each map, so that walls behind the camera block light: objects and swaying trees in each frame, and the rest of the level only when its kept depth is outdated. The actor renders once for the camera and once for shadow maps, as in R4, so that first-person legs cast nothing and `r__actor_shadow` works. When the maps need more than 32,768 draws, the farthest lights lose theirs, and the log says so once. A map is out of date when its light or tile changes, when something moves in its view, and at least every 64 frames; `rs_stats` shows how many. A second atlas of the same size (32 MiB) keeps the depth of what never moves in the level. If only objects or trees move, a map starts as a copy of that depth, and only they are drawn on top (`gameplay_level_shadow*`, `gameplay_local_shadow_clear`); `LevelShadowsStayWhileOthersMove` compares such maps with new ones, texel by texel. The saved time is not measured yet. Things that lie still do not count as moving, also when the physics keep them awake. A map with a swaying tree is drawn in every frame. `r5_swaying_lamp_shadows`, off by default because the owner saw the steps, draws a map in which only trees move in every second frame, or when a leaf 4 m above the ground can have moved 5 cm; the maps then take turns. `gameplay_shadow_views` and the two passes after it then draw only the maps whose lamp lights a pixel of the frame, in place of the HOM and occlusion tests of R4's `light_vis.cpp`; another one waits until the first frame that needs it. `xray.r5_vulkan_device` counts the maps of a hidden lamp; another test compares the choice with all pixels of random scenes. The first version of the search took 10 to 15 ms on the owner's laptop, because it did work for each lamp at each pixel; the new one is not measured there yet. Lamps behind the occluders of `level.hom` take no place in the atlas. Nor do lamps, or sides of point lamps, whose light touches no visible sector in its view through the portals, no visible object, and nothing within 3 m of the camera (`light_reaches_picture`); other hidden lamps still do. Grass in local shadows and translucent casters remain absent. Skinned-caster, alpha-tested static, and clear-day visual parity are unproven at runtime. | Prove stable receiver, fence, character, and foliage shadows with a fixed clear-day save, then add translucent casters. |

#### The R4 to compare with

The reference is the stock `AnomalyDX11.exe` of Anomaly 1.5.3 (September 2024). The R4
source in this repository is newer: it holds SSS and changes of this fork, which the stock
program does not have (it contains no `ssfx_` name). Take a rule for light from the first
import of the engine, `git show d404b95d9:src/Layers/xrRenderPC_R4/<file>`, and not from
the current files. PR #182 copied `hud_light_apply` from them and lit the hand that holds
a flashlight. These places in the light code differ:

| Place | Stock R4 | R4 source of this repository | R5 |
|---|---|---|---|
| Point light with `hud_mode` (flashlight, detectors), `accum_point` | Its volume uses the projection of the hands with a near plane of 0.2 m, but the hands use 5 mm. The stencil marks nothing, so the light has no effect | `hud_light_apply` moves the light into the projection of the world, and it lights the hands | As stock: not drawn |
| Spot with `hud_mode` (beam of the flashlight) | The flag has no effect: the beam starts at the real place of the lamp | The beam starts where the hands show the lamp | As this repository |
| Contact shadows (`sss_id`), light volumes by `ssfx_volumetric`, grass in lamp shadows (`ssfx_grass_shadows`) | Absent | Present | Absent, except grass in sun shadows |
| Size of the sun cascades | 20, 40, and 160 m | `ssfx_shadow_cascades`, with the same default | Setting of this repository |
| Grass in sun shadows | `r2_sun_details` | `ssfx_grass_shadows` and `r__enable_grass_shadow` | Setting of this repository |
| Color of the sun | `r2_sun_lumscale` | Also `r2_sun_lumscale_color`, 1 by default | Setting of this repository |
| Place of the head torch, `CTorch::UpdateCL` | Set in each frame | Small moves are skipped (`r__optimize_torch`) | Game code, the same for both |

### 4. Sky, clouds, rain, and water

| R4 functional family | R5 replacement and activation | Status | Functional difference and missing parity | Next visible milestone |
|---|---|---|---|---|
| Sky blend and rotation | Active `r5/environment/clouds.hlsl` reconstructs view direction, blends two sky cubes, rotates them, and applies environment color, for sky pixels and behind fogged geometry. Sky, clouds, and fog share one pass, and a surface whose fog lets less than half a step of 255 of the sky through does not read the sky. It uses the texture mapping of R4's sky box, which stretches the cubemap down to the horizon. `sky2.vs` and `clouds.vs` do not swizzle their D3DCOLOR input, so R5 exchanges red and blue of both weather colors as DX11 does. | `Partial` | It replaces the R4 sky mesh with a fullscreen result. The color exchange is derived from source and needs a paired capture with a tinted sky color. Time/weather parity is unproven. | Compare clear noon, sunset, and overcast transitions with fixed camera/exposure. |
| Moving cloud layers | Active `r5/environment/clouds.hlsl` blends two animated layers over the sky, then composites the lit scene over it with R4 distance fog: linear from `fog_near` to `fog_far`, blended into the sky by the squared factor. | `Partial` | The fog distance, range, and squared sky blend are confirmed against `combine_1.ps`. Fog has no runtime capture, and SSS height fog and scattering are absent. The clouds approximate the R4 flattened hemisphere analytically. Exact UV motion, color/alpha, horizon shape, and weather transitions remain unproven. | Match one clear-to-overcast transition and horizon silhouette. |
| Rain streaks, shelter occlusion, and splashes | The active gameplay graph keeps 2,500 drops and 1,000 splashes in persistent GPU buffers. A 512x512 rain-view depth map of 80 m holds the level: rigid, alpha-tested, tree, and terrain geometry, also outside the camera view. It is drawn again only when the camera has moved 4 m, the wind has turned the rain by 5 degrees, or after 64 frames (`R5DropMap`). Separate GPU dispatches reset and compact camera-visible streak indices. Streaks and splashes blend straight into the scene after tone mapping, as in R4, with read-only gameplay depth. No rain pass begins in dry weather, and splashes vertex-pull the uploaded R4 `dm\\rain.dm` mesh. | `Partial` | Focused shader, graph ABI, read-only depth, and Synchronization2 tests pass. A native `quicksave_4` run with Khronos validation and synchronization validation reached more than 200 gameplay frames; it loaded `dm\\rain.dm` as 15 vertices and 36 indices and reported no synchronization hazard, graph-recording failure, crash, or fatal signal. A matched `quicksave_4` tree capture confirmed that rain remains visible beside foliage while covered screen regions reject streaks, and that open-rain density is comparable to the captured base-R4 range. A focused upload probe also confirmed that the asynchronous `fx\\fx_rain.dds` request publishes the real 512x512 atlas; the earlier 1x1 diagnostic was the neutral reservation image. Matched roof, doorway, basement-impact, wind, and splash-appearance evidence is still required. Surface wetness has its own map; see section 3. | Compare R4 and R5 beneath a roof, at a doorway, and in the basement with the same weather and camera; retain matched impact and splash captures. |
| Water, ryaska, studen, underground, and water distortion | `gameplay_water` uses `r5/environment/water.hlsl` for level geometry with `effects\\water`, `waterryaska`, `waterstuden`, and `waterunderground`, which was drawn as an opaque sheet before. It follows `water.vs` and `water.ps`: moving surface, two scrolling normal maps, both weather sky cubes, sun highlight, baked vertex light, fog in the water by depth, soft shore (`r2_soft_water`), `studen` foam, and distance fog. `gameplay_water_scene` copies the scene for refraction by the `waterd.ps` offset, only when water is visible. Water draws after the tone curve and before rain, in its own ordered stream. | `Partial` | No game capture yet. `xray.r5_vulkan_device` compares all four variants, shallow and deep, and the refraction offset with a CPU copy of the R4 formulas. R4 without SSS draws water after rain; R5 uses the order of R4 with SSS, so that rain falls in front of water. R4 distorts the final image, including the water surface; R5 moves only the scene below it. Tangents come from screen derivatives. `effects\\watercolba`, `watertest`, and `watertest-1` have no R4 script and are not drawn. `models\\water` and `models\\water_ryaska` remain opaque without their reflection. The SSS water module, with screen-space reflections, is absent. Water needs baked vertex light; other water is skipped and logged. The pond on Cordon at (-67, -10, -39) is almost black by design: its baked light is 0 and its hemisphere 0.1. The blue and magenta pond in the R4 captures of December 2026 is a defect of R4: with `r2_soft_water` or `r2_advancedpp` off, `water.vs` does not write the `TEXCOORD7` that `water.ps` declares, and the light then reads the clip-space position. | Compare a lake, a swamp with `ryaska`, and a flooded basement with R4, at the shore and from above, by day and at night. |

### 5. Particles, decals, distortion, and fluid effects

| R4 functional family | R5 replacement and activation | Status | Functional difference and missing parity | Next visible milestone |
|---|---|---|---|---|
| Particles, hard/soft/additive/blended variants, and bullet tracers | R5 loads the shipped `particles.xr` effect/group definitions, runs their PAPI action bytecode, aggregates live group bounds for spatial visibility, builds R4-compatible camera/path/world/face-aligned sprite quads, and submits the `particles\\blend`, `add`, `xadd`, `alpha_add`, and `dark` effects with their `shaders.xr` blend state. `gameplay_transparent` uses `r5/effects/transparent.hlsl` to blend them in place into the tone-mapped scene, after rain and before the UI, as R4 `phase_combine` does. The CPU orders whole effects like R4: world before HUD, `strict sorting` shaders last, far to near. The shader follows R4 `particle.ps`: soft fade against the scene depth (`r2_soft_particles`), and planar distance fog on alpha only. `xray.r5_vulkan_device` draws the production graph on a software driver with synchronization validation, and compares all four blend modes, soft and hard edges, occlusion, HUD depth, fog, and draw order with a CPU copy of the R4 formulas. This pass has no game capture yet. Before this pass replaced the additive one, native `test-rookie-village-center` and `white_n_campfire` smokes loaded 1,602 effects and 623 groups; the latter shows the campfire flame, glow, smoke, and sparks without opaque texture sheets. The native `campfire` contact fixture also resolves legacy `.bmp` particle names to shipped DDS assets and survives five repeated camera crossings without the former world-admission abort or near-camera white quad. Sprites now wait for their texture, because the white streaming fallback was the likely source of that quad. Bullet tracers arrive through `IUIRender`; `R5UIRender` hands them to the transparent pass, where the scene hides them. | `Partial` | Blended sprite effects and groups are active. `R5Particles.cpp` ports the simulation of `CParticleEffect` and `CParticleGroup`: start and stop times, the time limit of a group, effects that start when a particle is born, while it lives, and when it dies, collision with the level and with objects, and random start frames and directions. Of the 623 stock groups, 457 use at least one of these. `xray.r5_particles` checks them without the game. R4 leaves shaders without `strict sorting` in state order; R5 draws them far to near. The former fade of sprites near the camera is gone, because R4 has none; the `campfire` contact fixture must be repeated. `particles\\set` (alpha-tested G-buffer sprites), `particles\\xblend` (an R4 blender that does not transform its vertices), per-effect culling, and translucent shadows are missing. No enabled effect of a stock group uses `xblend`, and only `vehiclefx\\skid_dirt_start` uses `set`. The image corrections and the full-screen effects of the game also change tracers, which R4 draws after them. | Capture campfire smoke, a grenade explosion, blood, and an anomaly against R4 at the same camera and weather. |
| Wallmarks, blended/multiplied decals, and blood | `gameplay_wallmarks` uses `r5/geometry/wallmark.hlsl` to blend marks in place into the G-buffer albedo, before lighting, as R4 `phase_wallmarks` does. Lighting and fog then apply to them like to any surface. Bullet holes and blood on level geometry (`R5WallmarkProjector`) and on characters (`R5SkeletalVisual::add_wallmark`) follow the R4 clipping, texture projection, range limits, and lifetime (`r__wallmark_ttl`), and fade by R4 `stub_default_ma`. Level geometry with `effects\\wallmarkblend`, `wallmarkmult`, and `wallmarkset` uses the same pass; it was drawn as opaque before. At most 4,096 static marks and 98,304 static vertices exist, and 64 marks for each character; the oldest give way. | `Partial` | No game capture yet. `xray.r5_vulkan_device` checks the multiply-2x result, a neutral texture, fading, the depth bias, and a level decal against reference patches. `xray.r5_wallmarks` checks lifetime, replacement, limits, and back-face removal. The projection onto level and character geometry has no automated test. A mark appears only when its texture has loaded. Marks on HUD models are not drawn, as in R4. The optional SSS blood shader is absent. | Compare bullet holes on concrete, metal, and wood, a blood splash, and a wounded character with R4 in the same light. |
| Glass, lenses, cobwebs, light planes, and blended level surfaces | `gameplay_transparent` uses `r5/effects/transparent.hlsl` for `models\\window`, `xwindow`, `models\\xwindows`, `models\\xmonolith` (`model_env_lq`), `models\\transparent` and both weapon lenses (`model_def_lq`), `models\\lfo_light_dot_weapons`, `models\\pautina`, `xanomaly`, and `xdistortcolor*` (`particle_hard`), `models\\xdistort` and `xdistortinv` (`particle_alphaonly`), both `lightplanes` shaders, `models\\lfo_light_dot_weapons_old` (the dot of ACOG and SUSAT scopes, the same shaders), `def_trans_v`, `def_trans_v_tuchi` (`vert`), `def_trans`, and `def_refl_trans` (`lmape`). They share one pass and one order with the particles. HUD models keep the HUD projection and depth range. Reflections use the cube that the R4 blender names; it loads when a surface first needs it. Lightmapped surfaces read all three listed textures. | `Partial` | No game capture yet. `xray.r5_vulkan_device` compares eleven of these shaders, back faces, HUD depth, and the sight dot with a CPU copy of the R4 formulas. R4 does not swizzle the normal in `vert.vs` and `lmape.vs`, so x and z of these normals are exchanged; R5 does the same. Models are lit by `L_material` of `CROS_impl`. Differences from R4: glass that belongs to the level uses the light at the viewer, where R4 leaves the light of the object it drew last; fog on `pautina` uses the world position, where `model_distort4ghost.vs` uses the model position by mistake; `xanomaly` does not write depth. `glass` and `def_shaders\\def_add` stay hidden: their R4 blender takes the vertex position for screen pixels, so R4 does not show them in the world either. | Compare a window, a scope lens, a red dot sight, a cobweb, and a barbed-wire fence with R4 at the same camera and weather. |
| Distortion of the image by anomalies, glass, cobwebs, and particles | `gameplay_distortion_mask` draws `models\\xanomaly`, `xmonolith`, `xwindows`, `pautina`, all `xdistort*`, and `particles\\xdistort` and `xadd` into a mask, as `particle_distort.ps` does with the `l_special` element of each script. `r5/post/distortion.hlsl` moves the finished scene by it after the transparent pass, as `combine_2_naa.ps` does, and does not pull in what is in front of a pixel. Without such a draw, and without a gas mask, all three passes are skipped. `-nodistort` turns it off, as in R4. All of it runs only in the part of the screen that the draws can cover (`r5_distortion_area`). | `Partial` | No game capture yet. `xray.r5_vulkan_device` compares moved edges for five shaders, and the depth test against a post and the sky, with a CPU copy of the R4 formulas. The blue channel mixes in the bloom after the image corrections, which darkens teleports because the bloom is black at stock settings. Water still refracts in its own pass instead of the mask. HUD draws go from far to near, where R4 goes from near to far. | Compare a gravity anomaly, a campfire, a grenade explosion, and a teleport with R4. |
| Sun disc, lens flares, and lightning | The engine keeps computing these; `R5SkyEffects.h` collects them for the frame. `clouds.hlsl` adds the sun between the sky and the clouds, only where nothing hides the sky, and keeps it out of the image that drives the exposure. `gameplay_transparent` draws the bolt with a depth test before all other blended draws, and its two glows only over the sky. `gameplay_flares` draws the flares over the distorted image without a depth test. The engine fades them with five rays toward the sun. `r__lens_flares` turns them off, and heat vision too, as in R4. | `Partial` | No game capture yet. `xray.r5_vulkan_device` compares the sun, a bolt, a glow, and a flare with a CPU copy of the R4 formulas. The HDR10 sun is absent. R4 draws flares after bloom and image corrections; R5 draws them before, which shows only when these settings are changed. Lamp glows (`IRender_Glow`) need no port: `CGlow` of R4 stores nothing and draws nothing. | Compare a clear noon, a sunset behind a roof, and a thunderstorm with R4. |
| Self-light models | `models\\selflight`, `selflightl`, and `selflight_det` are drawn in `gameplay_rigid`, which writes their light into the material G-buffer target. `deferred_light.hlsl` puts it in place of the sun light, as the `accum_emissive*` passes of R4 do. The level shader `selflight` is not one of them: `selflight.s` draws nothing in the camera and has no shadow element, so R5 leaves these bulbs out (`r4_shows_nothing`). The lamp object in the same place shows the light. | `Partial` | `xray.r5_vulkan_device` compares all three shaders with the R4 formulas; there is no game capture. These three stay out of all shadow and rain maps, because their scripts have no shadow element (`r4_emissive_recipe`); the other parts of a model keep their shadows. | Compare a lamp, a lit window, and a device display with R4 at night. Look at the bulbs in the staircase of Sidorovich's bunker. |
| Portals and left-out shaders | R5 leaves out the shaders that R4 draws after the G-buffer (priority 2 or 3 in `shaders.xr`) and that it does not know, and logs each name once: the unscripted water shaders. `glass`, `def_shaders\\def_add`, and the level shader `selflight` stay out without a message. | `Partial` | A count over all 33 stock levels and all stock models in December 2026: nothing uses `def_add`, `effects\\watercolba`, `effects\\watertest`, `models\\water`, `models\\water_ryaska`, or `hud\\p3d`. Nine characters use `glass` for a visor. Its R4 blender, like that of `def_add`, takes model positions for screen pixels, so R4 does not show it either. The 47 window panes of `k02_trucks_cemetery` are static trees with the shader `models\\window`. `model_env_lq.vs` does not read `m_xform`, the transform of a tree, so R4 draws all of them within 3 m of the origin of the level, and the trucks have open frames. R5 leaves the panes out. One cigarette uses `models\\light_red`, which `shaders.xr` does not name; R5 draws it as opaque. No effect of a stock particle group has a shader that R5 does not know, except `particles\\set` in `vehiclefx\\skid_dirt_start`. R5 does not port the `portal` shader: R4 covers a small, distant doorway with a flat color to save drawing what is behind it, and R5 draws the room. `R5Portals.h` finds the visible sectors through the portals, and always draws the sectors that no portal leads to (19 in ten stock levels, such as a carpet on Cordon), which R4 leaves out. `R5Occlusion.h` hides what `level.hom` covers, as `CPortalTraverser` and `HOM` do in R4: level geometry, objects, and lamps. Shadow casters still come from all sectors. Rays to 796,000 visible points of ten stock levels: at 0.4% of them, the occluders of the level hide a box of 25 cm in R5, and at 0.6% with the code of R4. Not run in the game yet. Grass is not tested against the occluders. | Compare the camera draws of a new capture on Cordon. |
| Volumetric fluid simulation and raymarch rendering | None, on purpose. | `Prune candidate` | R4 creates fluid volumes only from `level.fog_vol`. In stock Anomaly 1.5.3 this file lists no volume in any level (34 files with a count of 0). | None at stock settings. A mod with its own levels could add volumes. |

### 6. HUD, UI, scopes, and video

| R4 functional family | R5 replacement and activation | Status | Functional difference and missing parity | Next visible milestone |
|---|---|---|---|---|
| Base UI, fonts, crosshair/indicators, loading imagery, and texture sequences | The active graph owns a UI draw stream. `R5UIRender`, `R5FontRender`, and `R5UIShader` render colored textured primitives, text, and texture sequences with the game's own `stub_notransform_t.vs` and `stub_default.ps`. The first one swaps red and blue, so the vertices keep the packed color of the engine. | `Partial` | UI colors reach the swapchain unchanged on UNORM and sRGB surfaces (`xray.r5_vulkan_device`). `xray.r5_capture_loop` draws text and a tinted picture through the renderers of the engine and compares the whole screen; the game has not been run with it. Many R4 shader identities collapse to one generic UI pipeline. Specialized blend/alpha rules require validation; films are not shown: `R5UISequenceVideoItem` only reports whether one plays, and `HWSupportsShaderYUV2RGB` returns false. | Validate menu, loading screen, HUD, font, crosshair, scissor, alpha, and animated sequence in one checklist. |
| Screen of the 3D PDA | `CLevel::OnRender` draws the UI of the PDA first and then calls `RenderToTarget`. `gameplay_pda` draws that UI into an image of the frame size, and `gameplay_transparent` shows it on the surface with the shader `pda_overlay`, as `pda_overlay.ps` does: opacity while the screen switches on and off, brightness, and the disturbance of a psi storm. `gameplay_ui` reuses the same image, so the PDA needs no memory of its own. After the UI has closed, R5 repeats its last draws while the screen fades, because R4 keeps the image. | `Partial` | The first game run (67e5d525) showed dark patches on the screen. By calculation, the depth of the hands was rounded so much far from the origin of the level that the device covered parts of its screen. The matrices of the hands now measure from the camera. No game capture confirms this correction yet. `xray.r5_vulkan_device` compares whole pictures with a CPU copy of `pda_overlay.ps`. | Open the 3D PDA, zoom in, type into its map search, and put it away, next to R4. |
| Displays of the detectors, the dosimeter, and other devices in the hand | R5 asks the game for them with `RenderActiveItemUI` and `RenderCamAttachedUI`, as R4 does, and draws the triangles of `IUIRender` as surfaces of the HUD in `gameplay_transparent`: alpha blending, a depth test, no fog, and no vertex color for `hud\\p3d` (`hud3d.ps`). Scripted UI on objects in the hand or fixed to the camera takes the same way. The textures of the stock displays load with the level. | `Partial` | In the first game run (67e5d525) the screens of the Geiger counter, the radio detector, and the anomaly detector were empty. The correction of the PDA screen above applies to them too, and no game capture confirms it yet. `xray.r5_vulkan_device` compares a display, and one hidden inside the device, with the R4 formula. It also requires a screen 0.3 mm over its device to be visible 250 m from the origin. | Hold each detector and the dosimeter next to R4, far from the origin of the level. |
| Glass of gas masks and helmets | `common/visor.hlsl` ports `gasmask_dudv.ps` (cracks and the reflection in the glass) and `gasmask_drops.ps` (rain drops). The scripts of the game control both with `r2_mask_control` and `r2_drops_control`. `gameplay_distortion` draws them together with the distortion, because R4 reads whole pixels in all three steps; the result is the same and needs no further image. The order is that of R4: transparent surfaces, cracks, drops, distortion, UI. R5 loads a crack texture, 4 MB, when the mask first has that damage, and keeps it until the level changes; R4 loads all ten, 40 MB, at the start. | `Partial` | No game capture yet. `xray.r5_vulkan_device` compares whole pictures of the cracks, the reflection, three amounts of rain, and a distorted visor with a CPU copy of both R4 shaders. SMAA works on the distorted picture in R5 and on the undistorted one in R4. The dark rim (`mask_v_1` to `_3`) is absent, because no stock shader reads it. | Wear a damaged mask and the scientific helmet in the rain, then clean the glass, next to R4. |
| Breath on the glass, frame of the night-vision device, and blood on the screen | Scripts of the game draw these as UI pictures. Blood is off in the stock options. | `Partial` | No game capture yet. They have no shader of their own. | Check the breath after a sprint, and the frame of each night-vision device. |
| Night vision of headlamps, scopes, and binoculars | Stock scripts use a `.ppe` effect, which `phase_pp` in `r5/post/fullscreen_copy.hlsl` applies, and brighter ambient light (`set_nv_lumfactor`), which `R5RenderInterface.cpp` adds as R4 does. | `Partial` | No game capture yet. The shaders `nightvision_gen_1.ps` to `_3.ps` are not ported: stock scripts never set `r__nightvision`, and the stock shaders copy the image unchanged. Mods replace them. | Switch each of the three headlamps on at night, next to R4. |
| Heat vision | None. Stock Anomaly never sets `r__heatvision` and has no `heatvision.ps`. | `Pending` | Only for mods. | None at stock settings. |
| Weapons and hands, scopes, and reticles | Weapons, hands, and devices use the HUD domain of the shared passes, with a projection and a depth range of their own. Lenses and red dots are in the row for glass above. The overlay of a scope is a UI picture. | `Partial` | Far from the origin of a level the depth of the hands is exact, which `xray.r5_vulkan_device` checks. The second viewport and `model_scope_lense` are absent, because stock scopes do not use them. | Aim through a red dot sight, a PSO scope, and binoculars, next to R4. Compare the hands with a flashlight, a head torch, a muzzle flash, and near a fire. |

### 7. Combine, exposure, AA, bloom, and post-processing

| R4 functional family | R5 replacement and activation | Status | Functional difference and missing parity | Next visible milestone |
|---|---|---|---|---|
| Scene combine, exposure, tone map, and UI composite | `r5/lighting/deferred_light.hlsl` ends with the fog and the tone curve of `combine_1` and writes the bright image of `rt_Generic_1`. `r5/environment/clouds.hlsl` blends the sky over both, only where the depth test finds sky or enough fog. `gameplay_luminance` averages that image as `bloom_build` and `bloom_luminance_1-3` do, and `gameplay_exposure` turns the average into the scale at the start of the next frame. Sky, clouds, and combine apply it. Water neither reads it nor counts toward it, as in R4. `r2_tonemap`, `_middlegray`, `_lowlum`, `_amount`, and `_adaptation` work as in R4, including its delay of two frames. `r5/post/fullscreen_copy.hlsl` applies the image corrections of `combine_2` (`r__exposure`, `r__gamma`, `r__saturation`, `r__color_grading`, the Uncharted2 curve of `r2_tnmp_*`, and `vignette_control`). It also owns `phase_pp`: the blur, gray, noise, double vision, tint, and color maps that the game sets through `IRender_Target`. Then it composites premultiplied UI and presents. | `Partial` | Device tests compare whole pictures of the `phase_pp` effects with a CPU copy of `postprocess.ps` and `postprocess_cm.ps`. `xray.r5_vulkan_device` compares every frame of a dark-to-bright change with a CPU copy of R4's feedback; there is no runtime capture. The scale survives graph switches and window changes, where R4 starts again from 0.5. Missing from `combine_2`: motion blur. | Compare the walk from a dark interior into daylight with R4 at the same settings. |
| Bloom and luminance chain | `gameplay_luminance` builds the 256x256 bloom of `bloom_build.ps` while it averages the luminance. `gameplay_bloom_x` and `gameplay_bloom_y` port `bloom_filter.ps`, whose taps lie on one side only. `r2_ls_bloom_threshold`, `_kernel_g`, and `_kernel_scale` work. The settings of stock Anomaly round the bloom to nothing, so R5 skips it there. | `Partial` | `xray.r5_vulkan_device` compares whole pictures with a CPU copy of the filter. HDR variants and lens flare bloom are absent. `r2_ls_bloom_fast` turns bloom off, because its shader reads an unbound texture in R4. | None at stock settings. |
| SMAA/MSAA edge handling and other AA variants | `gameplay_smaa_edges` and `gameplay_smaa_weights` port `pp_smaa_ed` and `pp_smaa_bc` with their four presets, and `r5/post/fullscreen_copy.hlsl` blends the neighbors. `r2_smaa` selects the preset, `high` by default as in R4. The passes load the game's own lookup textures. SMAA works on the finished scene before the UI, as in R4. | `Partial` | `xray.r5_vulkan_device` compares every pixel of an image with a separate SMAA implementation at all presets; there is no runtime capture. MSAA is left out on purpose. Stock Anomaly adds 2x MSAA at its default preset and 4x above, so edges there are slightly smoother in R4. Edge marking is absent. | Compare fences, foliage, and distant roofs with R4 in motion. |
| Lower resolution of the scene (R5 only) | `r5_render_scale` draws everything but the UI with fewer pixels. `ps_scaled` in `r5/post/fullscreen_copy.hlsl` then finishes the scene in `gameplay_scaled_scene`, and `ps_copy` enlarges it with an edge-following filter below the UI. Off by default (100); then the additional pass does not run, and `ps_copy` is compiled without the filter. | `Partial` | R4 has only `r__supersample`, which does nothing. `TheSceneCanBeSmallerThanTheScreen` in `xray.r5_vulkan_device` compares every pixel at 77, 67, and 50 % with a CPU copy of the filter, and requires the same UI at each value and the same picture after a return to 100. The saved GPU time in `r5-console-commands.md` is an estimate; there is no runtime capture. | Capture the same place at 100, 77, and 67 on Iris Xe. |
| Depth of field | `gameplay_dof_blur_x` and `gameplay_dof_blur_y` blur the scene at half size with the weights of `pp_blur.ps`, and `gameplay_dof` mixes the result into the scene by the distance formula of `depth_of_field.ps`. It comes after transparent surfaces and sun shafts and before distortion and SMAA, as in R4. Off by default as in every stock preset; then R5 does not begin the three passes. R5 filters between pixels where R4 takes one of four. | `Partial` | Stock Anomaly has one switch, the menu option `r2_dof_enable`. With it on, the engine blurs by distance: slightly far away as usual, all beyond 5 m for about 2 seconds while the player reloads, and all behind the target while they aim. No stock script, dialog, or inventory window uses it. `DepthOfFieldMatchesR4` compares every pixel of three rows with a CPU version in four settings; there is no runtime capture. | Switch it on in the game, then aim and reload. |
| Motion blur, LUT, and remaining post effects | No active graph replacements beyond the final copy. `bokeh_blur.ps` has no user in R4. | `Pending` | Motion blur is a menu option, off in every preset. | Port effects by visible gameplay priority. |

### Optional features that R5 leaves out for now

These are player options of R4. Their values come from the five stock presets
`rspec_*.ltx`; the first start of the game loads `rspec_default.ltx`.

| Feature | Stock presets | What a player misses in R5 |
|---|---|---|
| Ambient occlusion (`r2_ssao`, `r2_ssao_mode`) | Off in all five | Nothing, unless they switch it on |
| Tessellation (`r4_enable_tessellation`) | Off in minimum, low, and default. On in high and extreme | Rounder surfaces from near, at high and extreme |
| MSAA (`r3_msaa`) | Off in minimum and low. **2x in default**, 4x in high and extreme | Slightly smoother edges, also at the default preset. R5 has SMAA |

### 8. Shared support and pruning

| R4 functional family | R5 replacement and activation | Status | Functional difference and missing parity | Next visible milestone |
|---|---|---|---|---|
| Common constants, I/O types, sampling helpers, BRDF, skinning, water/cloud/wallmark configuration | The active shaders share the headers in `r5/common/`: frame and draw data, transforms, vertex access, surfaces, blending, fog, tone curve, and presentation. | `Partial` | Shared code is intentionally reorganized. Keep only behavior still consumed by a retained feature; never score header count as parity. | Retire each R4 helper only when all consuming functional families have a terminal status. |
| Generic copy/fullscreen vertices, stubs, simple/dumb/vert wrappers | R5 has graph-local fullscreen vertices/copy and bootstrap fallbacks. | `Prune candidate` | Some are DX11 permutation wrappers; others may encode fixed state or fallback behavior. They are not approved for deletion as a group. | Resolve runtime consumers and fixed state, then mark each subgroup replaced, retained, not applicable, or prunable. |
| Editor and test-only sources | No gameplay replacement is expected. | `Prune candidate` | Their scope must be proven before removal because tools may still consume them. | Search editor/tool targets and record the consumer or `Not applicable` rationale. |

## Functionality-first milestone order

1. **Playable lit world:** representative opaque/alpha/terrain materials, sun,
   one local light, and matching shadows.
2. **Living world:** skinned actor/weapon, trees, grass/detail objects, and stable
   LOD transitions.
3. **Weather scene:** sky/cloud transition, rain occlusion and splashes,
   wet surfaces, then ordinary water.
4. **Combat effects:** particles, tracers, wallmarks, emissive, and distortion.
5. **Complete player view:** HUD geometry, scope/reticle, PDA, masks, and vision
   effects.
6. **Image pipeline:** adaptive exposure, tone/color, bloom, AA, DOF, and
   remaining post effects.
7. **Prune pass:** remove only wrappers, variants, and support code whose
   consumers and replacement behavior are proven.

Each milestone should end with named R4 and R5 captures using the same scene,
camera, time, weather, and renderer settings. A build or shader compilation
alone cannot close a milestone.

## Maintenance rules

When shader-porting work changes the repository:

1. Update the affected family row in this document in the same change.
2. Record the exact R5 shader/node/runtime owner and whether it is active.
3. Describe visible behavior first. Put Vulkan implementation differences after
   the functional difference.
4. Add validation handles: test name, log/capture path, scene, settings, and
   result.
5. Promote to `Functionally ported` only after the complete feature is active
   and runtime-validated.
6. Promote to `Parity proven` only after controlled R4/R5 comparisons cover
   the important variants.
7. Do not mark a source prunable because it is a wrapper or absent from one
   cache. Prove its consumers are replaced, obsolete, or out of R5 scope.
8. If one family contains mixed progress, split it into narrower rows while
   keeping every R4 file accounted for exactly once in the exhaustive inventory.

## Source evidence

- `gamedata/shaders/r5/rendergraphs/gameplay.json` is the active gameplay
  graph declaration. It includes `gameplay_rigid`, which also draws the models
  that `gameplay_skinning` has moved. `gameplay_near_solid_depth` draws the depth of the
  solid surfaces within 40 m first, so that `gameplay_rigid` shades few hidden pixels.
- `switch_render_graph` in `src/Layers/xrRenderPC_R5/R5RenderDeviceRender.cpp`
  selects the bootstrap or gameplay graph and records whether gameplay became
  active.
- `gamedata/shaders/r5/geometry/rigid_surface.hlsl` contains `vs_rigid` for
  rigid, animated, vegetation/detail, and LOD geometry, and `ps_solid`, which
  also blends terrain.
- `ps_deferred` in `gamedata/shaders/r5/lighting/deferred_light.hlsl` is the
  active lighting pass.
- `ps_clouds`, `ps_shafts`, and `ps_rain` in `clouds.hlsl`, `sun_shafts.hlsl`,
  and `rain_streaks.hlsl` under `gamedata/shaders/r5/environment/` contain the active
  environment paths.
- `gamedata/shaders/r5/common/forward_blend.hlsl` contains the blend modes,
  forward light, fog, and soft fade that ordered draws share. The scene keeps those
  draws last, in one range for each stream (`R5OrderedStream`), and
  `src/Layers/xrRenderPC_R5/R5OrderedDraws.h` orders them.
- `ps_copy` in `gamedata/shaders/r5/post/fullscreen_copy.hlsl` contains the
  current presentation and UI composite path.
- `R5UIRender::FlushPrimitive` submits the generic UI draws;
  `R5UIShader::create` loads their textures and sequences.
- [Console commands of stock Anomaly](r5-console-commands.md) lists which
  settings work in R5, which do nothing, and which are missing.
- `docs/rendering/r5-r4-gameplay-shader-ledger.csv` provides source-level
  includes, recipes, settings, resources, outputs, and intended R5 families.
- `_build/xra137/reachable/r4-cache-manifest.json` provides the 325-identity
  runtime-cache cross-check.

## Exhaustive 449-file R4 corpus inventory

The status in each heading is the current default for every file in that group.
The summary table above also shows how many of the 325 cache identities map to
each functional family.


<details>
<summary>World geometry: opaque and alpha-tested materials — 77 files — Partial</summary>

```text
deffer_base_aref_bump-hq.ps
deffer_base_aref_bump.ps
deffer_base_aref_bump_d-hq.ps
deffer_base_aref_bump_d.ps
deffer_base_aref_bump_db-hq.ps
deffer_base_aref_flat.ps
deffer_base_aref_flat_d.ps
deffer_base_aref_steep-hq.ps
deffer_base_aref_steep_d-hq.ps
deffer_base_aref_steep_db-hq.ps
deffer_base_atoc_aref_bump-hq.ps
deffer_base_atoc_aref_bump.ps
deffer_base_atoc_aref_bump_d-hq.ps
deffer_base_atoc_aref_bump_d.ps
deffer_base_atoc_aref_bump_db-hq.ps
deffer_base_atoc_aref_flat.ps
deffer_base_atoc_aref_flat_d.ps
deffer_base_atoc_aref_steep-hq.ps
deffer_base_atoc_aref_steep_d-hq.ps
deffer_base_atoc_aref_steep_db-hq.ps
deffer_base_atoc_lmh_aref_bump-hq.ps
deffer_base_atoc_lmh_aref_bump.ps
deffer_base_atoc_lmh_aref_bump_d-hq.ps
deffer_base_atoc_lmh_aref_bump_d.ps
deffer_base_atoc_lmh_aref_bump_db-hq.ps
deffer_base_atoc_lmh_aref_flat.ps
deffer_base_atoc_lmh_aref_flat_d.ps
deffer_base_atoc_lmh_aref_steep-hq.ps
deffer_base_atoc_lmh_aref_steep_d-hq.ps
deffer_base_atoc_lmh_aref_steep_db-hq.ps
deffer_base_bump-hq.ps
deffer_base_bump-hq.vs
deffer_base_bump.ps
deffer_base_bump.vs
deffer_base_bump_d-hq.ps
deffer_base_bump_d-hq.vs
deffer_base_bump_d.ps
deffer_base_bump_d.vs
deffer_base_bump_db-hq.ps
deffer_base_flat.ps
deffer_base_flat.vs
deffer_base_flat_d.ps
deffer_base_flat_d.vs
deffer_base_lmh_aref_bump-hq.ps
deffer_base_lmh_aref_bump.ps
deffer_base_lmh_aref_bump_d-hq.ps
deffer_base_lmh_aref_bump_d.ps
deffer_base_lmh_aref_bump_db-hq.ps
deffer_base_lmh_aref_flat.ps
deffer_base_lmh_aref_flat_d.ps
deffer_base_lmh_aref_steep-hq.ps
deffer_base_lmh_aref_steep_d-hq.ps
deffer_base_lmh_aref_steep_db-hq.ps
deffer_base_lmh_bump-hq.ps
deffer_base_lmh_bump-hq.vs
deffer_base_lmh_bump.ps
deffer_base_lmh_bump.vs
deffer_base_lmh_bump_d-hq.ps
deffer_base_lmh_bump_d-hq.vs
deffer_base_lmh_bump_d.ps
deffer_base_lmh_bump_d.vs
deffer_base_lmh_bump_db-hq.ps
deffer_base_lmh_flat.ps
deffer_base_lmh_flat.vs
deffer_base_lmh_flat_d.ps
deffer_base_lmh_flat_d.vs
deffer_base_lmh_steep-hq.ps
deffer_base_lmh_steep_d-hq.ps
deffer_base_lmh_steep_db-hq.ps
deffer_base_steep-hq.ps
deffer_base_steep_d-hq.ps
deffer_base_steep_db-hq.ps
dx11/tess.ds
dx11/tess.h
dx11/tess.hs
gbuffer_stage.h
sload.h
```
</details>

<details>
<summary>World geometry: terrain and detail blending — 4 files — Partial</summary>

```text
deffer_impl_flat.ps
deffer_impl_flat.vs
deffer_impl_flat_d.ps
deffer_impl_flat_d.vs
```
</details>

<details>
<summary>Models: rigid, skinned, and forward model materials — 32 files — Partial</summary>

```text
deffer_model_bump-hq.vs
deffer_model_bump.vs
deffer_model_bump_d-hq.vs
deffer_model_bump_d.vs
deffer_model_flat.vs
deffer_model_flat_d.vs
model_def_lplanes.vs
model_def_lq.ps
model_def_lq.vs
model_distort.vs
model_distort4ghost.vs
model_distort4glass.vs
model_distort_inv.vs
model_env_lq.ps
model_env_lq.vs
models_lfo_light_dot_weapons.ps
models_lfo_light_dot_weapons.s
models_lfo_light_dot_weapons_old.s
models_lightplanes.s
models_pautina.s
models_selflight.s
models_selflight_det.s
models_selflightl.s
models_xanomaly.s
models_xdistort.s
models_xdistortcolor.s
models_xdistortcolorl.s
models_xdistortcolorlinv.s
models_xdistortinv.s
models_xmonolith.s
models_xwindows.s
skin.h
```
</details>

<details>
<summary>Vegetation: trees and grass/detail objects — 15 files — Partial</summary>

```text
deffer_detail_s_flat.vs
deffer_detail_w_flat.vs
deffer_tree_bump-hq.vs
deffer_tree_bump.vs
deffer_tree_bump_d-hq.vs
deffer_tree_bump_d.vs
deffer_tree_flat.vs
deffer_tree_flat_d.vs
deffer_tree_s_bump-hq.vs
deffer_tree_s_bump.vs
deffer_tree_s_bump_d-hq.vs
deffer_tree_s_bump_d.vs
deffer_tree_s_flat.vs
deffer_tree_s_flat_d.vs
details_lod.s
```
</details>

<details>
<summary>Distance rendering: LOD and impostors — 2 files — Partial</summary>

```text
lod.ps
lod.vs
```
</details>

<details>
<summary>Lighting: base, emissive, and indirect — 9 files — Partial</summary>

```text
accum_base.ps
accum_emissive.ps
accum_emissive_det.ps
accum_emissivel.ps
accum_indirect.ps
accum_indirect_msaa.ps
accum_indirect_nomsaa.ps
hmodel.h
lmodel.h
```
</details>

<details>
<summary>Lighting: local point and spot lights — 20 files — Partial</summary>

```text
accum_mask.vs
accum_omni_normal.ps
accum_omni_normal_msaa.ps
accum_omni_normal_nomsaa.ps
accum_omni_transluent.ps
accum_omni_transluent_msaa.ps
accum_omni_transluent_nomsaa.ps
accum_omni_unshadowed.ps
accum_omni_unshadowed_msaa.ps
accum_omni_unshadowed_nomsaa.ps
accum_spot_fullsize.ps
accum_spot_fullsize_msaa.ps
accum_spot_fullsize_nomsaa.ps
accum_spot_normal.ps
accum_spot_normal_msaa.ps
accum_spot_normal_nomsaa.ps
accum_spot_unshadowed.ps
accum_spot_unshadowed_msaa.ps
accum_spot_unshadowed_nomsaa.ps
accum_volume.vs
```
</details>

<details>
<summary>Lighting: direct sun — 18 files — Partial</summary>

```text
accum_sun.ps
accum_sun.vs
accum_sun_far.ps
accum_sun_far_msaa.ps
accum_sun_far_nomsaa.ps
accum_sun_mask.ps
accum_sun_mask_msaa.ps
accum_sun_mask_nomsaa.ps
accum_sun_msaa.ps
accum_sun_near.ps
accum_sun_near_msaa.ps
accum_sun_near_msaa_minmax.ps
accum_sun_near_msaa_nominmax.ps
accum_sun_near_nomsaa.ps
accum_sun_near_nomsaa_minmax.ps
accum_sun_near_nomsaa_nominmax.ps
accum_sun_near_old.ps
accum_sun_nomsaa.ps
```
</details>

<details>
<summary>Lighting: volumetric light and sun shafts — 37 files — Partial</summary>

```text
accum_volumetric.ps
accum_volumetric.s
accum_volumetric.vs
accum_volumetric_msaa.ps
accum_volumetric_nomsaa.ps
accum_volumetric_nomsaa.s
accum_volumetric_nomsaa.vs
accum_volumetric_sun.ps
accum_volumetric_sun.s
accum_volumetric_sun_minmax.ps
accum_volumetric_sun_minmax.s
accum_volumetric_sun_msaa.ps
accum_volumetric_sun_msaa0.ps
accum_volumetric_sun_msaa0.s
accum_volumetric_sun_msaa1.ps
accum_volumetric_sun_msaa1.s
accum_volumetric_sun_msaa2.ps
accum_volumetric_sun_msaa2.s
accum_volumetric_sun_msaa3.ps
accum_volumetric_sun_msaa3.s
accum_volumetric_sun_msaa4.ps
accum_volumetric_sun_msaa4.s
accum_volumetric_sun_msaa5.ps
accum_volumetric_sun_msaa5.s
accum_volumetric_sun_msaa6.ps
accum_volumetric_sun_msaa6.s
accum_volumetric_sun_msaa7.ps
accum_volumetric_sun_msaa7.s
accum_volumetric_sun_nomsaa.ps
accum_volumetric_sun_nomsaa.s
accum_volumetric_sun_nomsaa_minmax.s
accum_volumetric_sun_normal .ps
combine_volumetric.ps
combine_volumetric.s
ogse_sunshafts_blur.ps
ogse_sunshafts_final.ps
ogse_sunshafts_mask.ps
```
</details>

<details>
<summary>Lighting: ambient occlusion — 11 files — Pending</summary>

```text
ssao.ps
ssao_blur.ps
ssao_calc.ps
ssao_calc_msaa.ps
ssao_calc_nomsaa.ps
ssao_hbao.ps
ssao_hdao.cs
ssao_hdao.ps
ssao_hdao_msaa.cs
ssao_hdao_new.ps
ssdo.ps
```
</details>

<details>
<summary>Weather interaction: wet surfaces — 10 files — Partial</summary>

```text
rain_apply_gloss.ps
rain_apply_gloss_msaa.ps
rain_apply_gloss_nomsaa.ps
rain_apply_normal.ps
rain_apply_normal_msaa.ps
rain_apply_normal_nomsaa.ps
rain_patch_normal.ps
rain_patch_normal_msaa.ps
rain_patch_normal_new.ps
rain_patch_normal_nomsaa.ps
```
</details>

<details>
<summary>Shadows: sun/local casters and filtering support — 13 files — Partial</summary>

```text
create_minmax_sm.ps
dx11/tess_shadow.ds
shadow.h
shadow_direct_base.ps
shadow_direct_base.vs
shadow_direct_base_aref.ps
shadow_direct_base_aref.vs
shadow_direct_model.vs
shadow_direct_model_aref.vs
shadow_direct_tree.vs
shadow_direct_tree_aref.vs
shadow_direct_tree_s.vs
shadow_direct_tree_s_aref.vs
```
</details>

<details>
<summary>Environment: sky and clouds — 6 files — Partial</summary>

```text
clouds.ps
clouds.s
clouds.vs
shared/cloudconfig.h
sky2.ps
sky2.vs
```
</details>

<details>
<summary>Environment: rain streaks — 2 files — Partial</summary>

```text
effects_rain.s
rain_layer.ps
```
</details>

<details>
<summary>Environment: water — 18 files — Partial</summary>

```text
effects_water.s
effects_waterryaska.s
effects_waterstuden.s
effects_waterunderground.s
shared/waterconfig.h
shared/watermove.h
water.ps
water.vs
water_regular.ps
water_regular.vs
water_ryaska.ps
water_ryaska.vs
water_studen.ps
water_studen.vs
water_underground.ps
water_underground.vs
waterd.ps
waterd.vs
```
</details>

<details>
<summary>Effects: particles and tracers — 15 files — Partial</summary>

```text
deffer_particle.ps
deffer_particle.vs
effects_bullet_tracer.s
particle-clip.vs
particle.ps
particle.vs
particle_alphaonly.ps
particle_distort.ps
particle_distort_hard.ps
particle_hard.ps
particle_s-aadd.ps
particle_s-add.ps
particle_s-blend.ps
particles_xadd.s
particles_xdistort.s
```
</details>

<details>
<summary>Effects: wallmarks and decals — 7 files — Partial</summary>

```text
effects_wallmark.s
effects_wallmark.vs
effects_wallmarkblend.s
effects_wallmarkmult.s
effects_wallmarkset.s
shared/wmark.h
wmark.vs
```
</details>

<details>
<summary>Effects: distortion, emissive, flares, and portals — 15 files — Partial</summary>

```text
base_lplanes.ps
base_lplanes.vs
distort.ps
distort.s
effects_flare.s
effects_lightning.s
effects_lightplanes.s
effects_sun.s
effects_sun.vs
lmape.ps
lmape.vs
portal.ps
portal.s
portal.vs
selflight.s
```
</details>

<details>
<summary>Effects: volumetric fluid simulation — 38 files — Prune candidate</summary>

```text
fluid3d_stub.s
fluid_advect.ps
fluid_advect_bfecc.ps
fluid_advect_bfecc_temp.ps
fluid_advect_temp.ps
fluid_advect_vel.ps
fluid_advect_vel_g.ps
fluid_array.gs
fluid_array_dyn_oobb.gs
fluid_array_oobb.gs
fluid_common.h
fluid_common_render.h
fluid_common_tricubic.h
fluid_confinement.ps
fluid_divergence.ps
fluid_draw_texture.ps
fluid_edge_detect.ps
fluid_edge_detect.vs
fluid_gaussian.ps
fluid_grid.vs
fluid_grid_dyn_oobb.vs
fluid_grid_oobb.vs
fluid_jacobi.ps
fluid_obst_dynamic_oobb.ps
fluid_obst_static_oobb.ps
fluid_obststaticbox.ps
fluid_project.ps
fluid_raycast_quad.ps
fluid_raycast_quad.vs
fluid_raycast_quad_fire.ps
fluid_raycastcopy_quad.ps
fluid_raycastcopy_quad_fire.ps
fluid_raydata_back.ps
fluid_raydata_back.vs
fluid_raydata_front.ps
fluid_raydata_front.vs
fluid_raydatacopy_quad.ps
fluid_vorticity.ps
```
</details>

<details>
<summary>HUD/UI: base UI, fonts, indicators, and video — 9 files — Partial</summary>

```text
font2.ps
friendly_indicator.s
hud_crosshair.s
hud_crosshair.vs
hud_font.ps
hud_font.s
hud_font2.s
hud_movie.s
yuv2rgb.ps
```
</details>

<details>
<summary>HUD/UI: scopes, PDA, masks, and night vision — 13 files — Partial</summary>

```text
gasmask_common.h
gasmask_drops.ps
gasmask_dudv.ps
hud3d.ps
hud3d.vs
hud_p3d.s
model_scope_lense.ps
model_scope_lense.s
nightvision_gen_1.ps
nightvision_gen_2.ps
nightvision_gen_3.ps
pda_overlay.ps
pda_overlay.s
```
</details>

<details>
<summary>Post: combine, exposure, tone mapping, and color — 16 files — Partial</summary>

```text
combine_1.ps
combine_1.vs
combine_1_msaa.ps
combine_1_nomsaa.ps
combine_2_aa.ps
combine_2_aa_d.ps
combine_2_naa.ps
combine_2_naa_d.ps
img_corrections.h
lut.ps
post_processing.ps
postprocess.ps
postprocess.s
postprocess_cm.ps
pp_lut.ps
tonemapping.h
```
</details>

<details>
<summary>Post: bloom — 7 files — Partial</summary>

```text
bloom_build.ps
bloom_filter.ps
bloom_filter_f.ps
bloom_luminance_1.ps
bloom_luminance_2.ps
bloom_luminance_3.ps
pp_bloom.ps
```
</details>

<details>
<summary>Post: anti-aliasing and edge marking — 8 files — Partial</summary>

```text
mark_msaa_edges.ps
pp_smaa_bc.ps
pp_smaa_bc.vs
pp_smaa_ed.ps
pp_smaa_ed.vs
pp_smaa_nb.ps
pp_smaa_nb.vs
smaa.h
```
</details>

<details>
<summary>Post: depth of field, blur, motion, and other filters — 5 files — Partial</summary>

```text
bokeh_blur.ps
depth_downs.ps
depth_of_field.ps
mblur.h
pp_blur.ps
```
</details>

<details>
<summary>Support: shared shader library — 11 files — Partial</summary>

```text
anomaly_shaders.h
common.h
common_brdf.h
common_cbuffers.h
common_defines.h
common_functions.h
common_iostructs.h
common_policies.h
common_samplers.h
reflections.h
shared/common.h
```
</details>

<details>
<summary>Support: generic copies, wrappers, and stubs — 29 files — Prune candidate</summary>

```text
copy.ps
copy_msaa.ps
copy_nomsaa.ps
copy_p.ps
copy_p_msaa.ps
copy_p_nomsaa.ps
dumb.ps
dumb.vs
gather.ps
simple.ps
simple_color.ps
ssss_notransform.vs
stub_default.ps
stub_default.s
stub_default.vs
stub_default_ma.ps
stub_notransform.vs
stub_notransform_2uv.vs
stub_notransform_aa_aa.vs
stub_notransform_build.vs
stub_notransform_filter.vs
stub_notransform_postpr.vs
stub_notransform_t.vs
stub_notransform_t_m2.vs
stub_notransform_t_m4.vs
stub_notransform_t_ma.vs
stub_screen_space.vs
vert.ps
vert.vs
```
</details>

<details>
<summary>Prune review: editor and test-only sources — 2 files — Prune candidate</summary>

```text
editor.vs
test.gs
```
</details>
