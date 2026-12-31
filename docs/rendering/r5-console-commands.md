# Console commands of stock Anomaly 1.5.3 in R5

Stock scripts, the options menu, the five presets `rspec_*.ltx`, and
`default_controls.ltx` use 188 commands. Stock Anomaly has no `user.ltx`; the
first start loads `rspec_default.ltx`.

"Works" means that code of the R5 build reads the value. Only the automated tests
have run these; nobody has compared each option in the game.

| State in R5 | Commands |
|---|---:|
| Registered, and the value is used | 142 |
| Registered without effect | 2 |
| Missing, R4 has it | 34 |
| Missing in R4 as well, or only in debug builds | 10 |

The menu shows an option on R5 if and only if the command exists
(`gamedata/scripts/ui_options_r5.script`). `xray.options_menu` checks this for all
commands of the stock menu, and that each option of all pages has a value.

## Sun quality

In R4, `r2_sun_quality` only changes the number of samples. All three shadow maps
always have the size that the launcher sets with `-smap`, 2048 by default. Most of
the cost of the sun is in drawing these maps, so R5 changes their size as well.

The near map is 20 m wide, as in R4, and the middle one 64 m (R4: 40 m). Both begin at
the camera, and surfaces up to 40 m away use them. The far map holds the whole view up to
160 m, so its texels depend on the field of view; the table has them for 75 degrees.

| `r2_sun_quality` | Map sizes at `-smap2048` | Width of a texel, cm | Memory for two frames | Edge of a shadow |
|---|---|---|---:|---|
| Low | 512 for all | 3.9, 12.5, 103 | 6 MiB | Four texels, as one sample of R4. Lamps too |
| Medium, the default | 1024 for all | 2.0, 6.3, 51 | 24 MiB | Softer with the distance to the caster, 8 samples, as in R4 |
| High | 1024, 1024, 2048 | 2.0, 6.3, 26 | 48 MiB | The same, 12 samples |
| Ultra | 1536, 1536, 2048 | 1.3, 4.2, 26 | 68 MiB | The same, 20 samples |
| Extreme | 2048 for all | 1.0, 3.1, 26 | 96 MiB | The same, 32 samples |

R4 has texels of 1.0, 2.0 and 7.8 cm at every quality.

Medium and above are the soft shadows of R4 (`shadow_pcss`), with the same number of
samples. In R4, Low has them too, with 1 sample. Lamps have 3x3 texels from Medium on,
weighted by the place inside the texel. With `-smap4096`, the maps need four times the memory:
384 MiB at Extreme.

## Hidden frames after a level load

The loading screen hides the first frames of a level. R4 always draws 60. R5 ends them
when no object is left to create, all textures are loaded, and the grass and the rain
maps are complete. It draws at least 14: in the first 8, the camera turns around once,
and then it looks where the player will look. `all_loading_frames 1` draws all 60 again.

## Times of the render passes

`r5_pass_times` exists only in R5, and `user.ltx` keeps it. It says when the game
measures how long each pass of the frame takes on the processor and the GPU. Intel's Vulkan driver makes the GPU run empty
for the time of a compute pass, so two of them never run at once then.

| `r5_pass_times` | Times of the passes |
|---|---|
| 0 | Never. The time of the whole frame is still known |
| 1, the default | While `rs_stats`, Tracy, the benchmark or a [capture](../frame-capture.md) needs them |
| 2 | Always |

## When the game reads the mouse

`r5_late_input` exists only in R5, and `user.ltx` keeps it. While the GPU is the slower
part, each frame that the game has finished waits for the GPU, and what the player did with
the mouse gets old. With 1, the default, the game waits first and then reads the mouse and
the keys, so that its frame arrives just before the GPU needs it.

How long it waits follows from the last 32 frames of the game and the last 8 of the GPU. If
the game needs much longer than expected, the GPU idles for a moment. In the simulation of
`xray.r5_input_pacer`, frames take up to 0.8% longer. The input of a frame that keeps the
GPU busy for 36 ms is 9 ms younger with `rs_v_sync on` on Wayland, and 45 ms with
`rs_v_sync off`. Nothing changes while the processor is the slower part. 0 switches it off.

`r__framelimit` waits before the input as well, at either value.

## Shadows of swaying trees from lamps and fires

`r5_swaying_lamp_shadows` exists only in R5. It is on the page Modded Exes,
Optimizations, and `user.ltx` keeps it. It affects only maps of lamps and fires in which
nothing but trees moves.

| Value | Drawn again | What a player sees |
|---|---|---|
| 0, the default | In every frame | Smooth, as in R4 |
| 1 | In every second frame | These shadows have half the frame rate |
| 2 | When a leaf 4 m up may have moved 5 cm: about 6 times a second in a storm, less in weak wind | They move in steps |

## Order of the grass

`r5_grass_near_first` exists only in R5, for comparing times. At 1, the default, the grass is
drawn from near to far, so that pixels behind nearer blades are not shaded. At 0 its slots come
in the order of their grid. The picture is the same.

## Copies of the leaves

`r5_one_leaf_copy` exists only in R5, for comparing times. The files of the game have each leaf
twice, once for each side. At 1, the default, trees in the wind draw one copy from both sides. At
0 they draw both copies. The picture is the same. For a fair comparison, a
[benchmark variant](../benchmark.md) with 0 must also set `"cull": "back"` in the three passes
with leaves. Otherwise the pixel shader has to drop the backs of the copies.

## Filter of the maps

`r5_map_filters` exists only in R5, for comparing. It has a digit for each kind of map, from right
to left: details (their color, and that of the terrain layers), bump maps, fine bump maps (the
errors `bump#`, and the bump maps of details and terrain layers), terrain masks, and cutouts
(leaves, grass, fences). The base color of solid things always keeps the filter of the settings.

| Digit | Probes, at most | `r__tf_mipbias` | Mip levels |
|---|---|---|---|
| 0 | as `r__tf_aniso` | yes | mixes two |
| 1, 2, 3 | 4, 2, 1 | yes | mixes two |
| 4, 5 | 4, 1 | no | mixes two |
| 6, 7 | 4, 1 | no | takes the nearest one |

The default is 0. With `r__tf_aniso 8`, `1111` shows no difference that one sees at 1920x1080. With 1 or
2 probes for the fine bump maps, roads and bare soil get softer.

## Resolution of the scene

`r5_render_scale` exists only in R5. It is on the page Modded Exes, Optimizations, and
`user.ltx` keeps it. It is the width and height of the 3D scene in percent of the screen,
from 50 to 100. The default is 100. A change takes effect at the next frame, after a short
stop while the images are created again.

Below 100, everything up to the noise and tint of the screen effects has fewer pixels. One
more pass writes that picture, and the last pass enlarges it with the 4x4 texels around each
pixel: it follows edges, so that they get no steps, and sharpens slightly. The interface and
the menus keep the resolution of the screen; the 3D PDA in the hand belongs to the scene. Textures use the mip levels they
would have at 100 (`r__tf_mipbias` adds to that). At 100, the additional pass does not run.

The table is an estimate for Iris Xe at 1920x1080. It is computed from the GPU times of six
captures at 100 (30 to 39 ms); no game run has confirmed it.

| Value | Pixels of the scene | GPU time saved |
|---|---|---|
| 85 | 72 % | 10 to 15 % |
| 77 | 59 % | 17 to 25 % |
| 67 | 45 % | 24 to 34 % |

The rest is work that does not depend on the resolution: shadow maps, culling, animated
models, and the interface. The blur of `r2_dof` and of the drunk effect is measured in pixels
of the scene, so it looks wider at a lower value, as it does in R4 on a smaller screen. The
images of the scene in a frame capture have the smaller size, and `final.png` that of the screen.

## Registered without effect

| Command | In stock | What a player notices | What should happen |
|---|---|---|---|
| `r__supersample` | Presets, menu of R1 and R2 | Nothing. R4 ignores it too | Leave it |

`r__detail_radius`, `r__detail_density`, and `r__detail_height` take effect with
`vid_restart` or the next level, as in R4.

## Missing, and a player can notice it

| Command | In stock | What a player notices | What should happen |
|---|---|---|---|
| `r3_msaa` | Menu, presets: 2x by default | Edges a little less smooth than in R4 | Left out on purpose; SMAA stays |
| `r2_volumetric_lights` | Menu, presets: on by default | No faint haze around 21 green lamps in one lab, at most 2 to 6 of 255 | Left out on purpose; see the roadmap |
| `r4_enable_tessellation` | Menu, presets: on for high and extreme | Surfaces that R4 tessellates look flatter from near | Decide whether to port it |
| `r2_mblur_enabled`, `r2_mblur` | Menu | No motion blur | Port it with the other image effects |
| `r2_ssao`, `r2_ssao_mode`, `r2_ssao_hbao`, `r2_ssao_hdao` | Menu, presets: off | Ambient occlusion cannot be switched on | Owner's decision; see the roadmap |

## Missing, and nobody notices it

| Command | In stock | Why |
|---|---|---|
| `r3_dynamic_wet_surfaces_near` | Controls | R4 hands it to the shaders, but `rain_patch_normal.ps` fades the wetness between fixed distances, 5 and 25 m |
| `r2_sun_near`, `r2_sun_depth_near_*`, `r2_sun_depth_far_*`, `r2_sun_tsm`, `r2_sun_tsm_bias`, `r2_sun_tsm_proj`, `r2_sun_focus`, `r3_minmax_sm` | Presets | They tune the shadow maps of R4. R5 has cascades of its own |
| `r2_sun_near_border`, `r1_detail_textures`, `r1_dlights_clip`, `r1_glows_per_frame` | Presets | R4 does not use them either |
| `r2_sun_details` | Presets | Shadows of grass. R5 decides this with `r__enable_grass_shadow` alone |
| `r2_exp_donttest_shad`, `r3_use_dx10_1`, `rs_skeleton_update` | Presets | Only for the speed of R4 |
| `r3_volumetric_smoke` | Menu, presets | It simulates fluid volumes. `level.fog_vol` of all stock levels lists none |
| `r2_parallax_h` | Presets: 0 | With 0, the simple parallax of R4 does nothing. R5 has only the steep one |
| `r2_ls_bloom_kernel_b`, `r2_ls_bloom_speed` | Controls | The bloom of the stock settings rounds to nothing |
| `r4_wireframe` | Controls | For developers |
| `r__clear_models_on_unload` | `_g.script` sets 0 | R5 always removes the models of a level |

## Missing in R4 as well

`r2_sun_shafts_min` and `r2_sun_shafts_value` are misspelled in a debug menu.
`alife_release`, `get_nearest_object`, `invisible`, `money`, `psi_storm`,
`reload_system_ini`, and `surge` belong to the debug menu, which handles them
itself. `g_god` exists only in debug builds.

## Registered, and the value is used

Renderer: `r2_detail_bump`, `r2_dof`, `r2_dof_enable`,
`r2_dof_far`, `r2_dof_focus`, `r2_dof_near`, `r2_dof_sky`, `r2_gloss_factor`, `r2_gloss_min`, `r2_ls_bloom_fast`,
`r2_ls_bloom_kernel_g`, `r2_ls_bloom_kernel_scale`, `r2_ls_bloom_threshold`,
`r2_ls_squality`, `r2_mask_control`, `r2_drops_control`, `r2_slight_fade`, `r2_smaa`, `r2_soft_particles`, `r2_soft_water`,
`r2_ssa_lod_a`, `r2_ssa_lod_b`, `r2_steep_parallax`, `r2_sun`, `r2_sun_lumscale`,
`r2_sun_lumscale_amb`, `r2_sun_lumscale_hemi`, `r2_sun_quality`, `r2_sunshafts_min`,
`r2_sunshafts_mode`, `r2_sunshafts_quality`, `r2_sunshafts_value`, `r2_tnmp_*` (10),
`r2_tonemap`, `r2_tonemap_adaptation`, `r2_tonemap_amount`, `r2_tonemap_lowlum`,
`r2_tonemap_middlegray`, `r3_dynamic_wet_surfaces`, `r3_dynamic_wet_surfaces_far`,
`r3_dynamic_wet_surfaces_sm_res` (changes the blur, but the map keeps 256 texels),
`r__actor_shadow`, `r__detail_density`, `r__detail_height`, `r__detail_radius`,
`r__enable_grass_shadow`,
`r__exposure`, `r__framelimit`, `r__gamma`, `r__geometry_lod`, `r__lens_flares`,
`r__no_scale_on_fade`,
`r__optimize_dynamic_geom`, `r__optimize_shadow_geom`, `r__optimize_static_geom`,
`r__saturation`, `r__tf_aniso`, `r__tf_mipbias`, `r__wallmark_ttl`, `renderer`,
`rs_c_brightness`, `rs_c_contrast`, `rs_c_gamma`, `rs_screenmode`, `rs_v_sync`,
`rs_vis_distance`, `texture_lod`, `vid_mode`, `vid_restart`.

Game, sound, and input, the same code as with R4: `ai_*` (6), `bind`, `cfg_load`,
`cfg_save`, `cl_cod_pickup_mode`, `clear_log`, `default_controls`, `demo_record`, `disconnect`, `discord_*` (2),
`fov`, `g_*` (17), `head_bob_factor`, `hud_*` (6), `load`, `load_last_save`,
`main_menu`, `mouse_*` (3), `ph_iterations`, `power_loss_bias`, `quit`, `rs_cam_pos`,
`rs_stats`, `save`, `slot_0` to `slot_3`, `snd_*` (6), `start`, `wpn_aim_toggle`,
`wpn_degradation`.
