# Capture a frame

Press **F10** in the game when something looks wrong or after a stutter. The next
frame is written to `appdata/captures/<time>_<level>/`, and a message at the top left
names the folder. The game stops for a moment while the images are copied. It
continues while they are compressed, which takes some seconds.

The console command `r5_capture` does the same. Another key:

```
unbind_console kF10
bind_console r5_capture kF9
```

R5 binds F10 at the start only if the key has no other use. The key also works in the
main menu, in dialogs and while the game is paused, but not while you type into a text
field or assign keys. If you quit while the files are being
written, the game ends when they are complete.

| File | Content |
|---|---|
| `final.png` | What the player saw, with the interface |
| `gameplay_rigid_albedo.png` | G-buffer: color. `_alpha` is the gloss |
| `gameplay_rigid_normal.png` | G-buffer: the octahedral coordinates of the normal in red and green |
| `gameplay_rigid_material.png` | G-buffer: the normal without the bump map in red and green, and the sky light in blue. `_alpha`: material and own light, see `r5/common/surface.hlsl` |
| `gameplay_near_solid_depth_depth.png` | G-buffer: depth of the whole scene. Before shader ABI 68 it was called `gameplay_rigid_depth.png` |
| `gameplay_sun_shadow*.png`, `gameplay_local_shadow_*.png` | Shadow maps of the sun and of lamps |
| `gameplay_lighting_sceneColor.png` | The finished scene before the interface: with sky, clouds, water, rain, glass, particles and post effects |
| `gameplay_pda_color.png` | The interface alone |
| `capture.json` | Everything else, see below |
| `log.txt` | The last 400 lines of the log |

An image is missing if the active render graph does not have it, or if there was not
enough memory for its copy. The main menu has only `final.png`.

## capture.json

- `commit`, `gpu`, `driver`, `command_line`, `width`, `height`
- `game`: level, camera, weather, time of day, rain, fog
- `memory_mb`: the process, the system, video memory and textures. `heap_used` is what
  the game has allocated, and `heap_unused` what the allocator holds without using it
  (only on Linux). `capture` is the size of the images of this capture, which `process`
  and `heap_used` contain. To look for a leak, compare `heap_used`.
- `cpu_ms` and `graph_nodes`: the CPU stages, and the CPU and GPU time of each
  render-graph node. They belong to the frame one or two before the picture, because
  copying the images would falsify those of the captured frame. The game measures its
  nodes only while somebody needs that, for example with `rs_stats on`. Otherwise the times
  are those of the frame after the picture. If the game ends before that, there are none.
  The GPU time of a node starts when the node before it has ended, so the nodes add up to
  the GPU time of the frame. Captures of builds before December 30, 2026 count the end of
  each node twice.
- `history`: the times of the last 4096 frames, which is about a minute at 60 frames
  per second, and the parts of the 20 slowest ones. It pauses while another window is
  active. `slowest_loading_frames` has the ones that the loading screen hid, also the
  first 60 of a level. They are long on purpose, and the player does not see them.
  - `input_delay_ms_oldest_first`: how old the input of each frame was when the GPU had
    finished the picture. The time until the picture is on the screen comes on top. A slowest
    frame has its own `input_delay_ms`. null means that it was not measured, as for the last
    two frames, or that the GPU driver cannot compare its clock with that of the processor.
  - `wait_before_input` of a slowest frame is the time that the game waited on purpose, see
    [`r5_late_input`](rendering/r5-console-commands.md#when-the-game-reads-the-mouse).
  - `slowest_script` of a slowest frame names the object whose script update took longest, and
    `slowest_script_ms` says how long, if that was more than 1 ms. It is a part of `lua`.

  With an Intel GPU and the i915 driver of Linux, `history` also tells how fast the GPU
  ran. Other systems and drivers do not have these fields.
  - `gpu_clock_maximum_mhz`: the highest clock of the chip.
  - `gpu_clock_mhz_oldest_first`: the clock in each frame of `frame_ms_oldest_first`. 0
    means that the GPU slept, and null that it was not known yet.
  - `gpu_limits_in_frames`: how many frames each limit was active in. The names are those
    of the driver: `pl1` and `pl2` are the long and the short power limit, `pl4` the peak
    power, `thermal` and `prochot` heat, `ratl` a long time of heat, `vr_tdc` and
    `vr_thermalert` the voltage supply. `maximum_lowered` means that a program or the user
    has set a lower maximum than the chip has.
  - A slowest frame has `gpu_clock_mhz`, `gpu_requested_mhz` and `gpu_limits`. If the driver
    requested much more than the GPU ran at, something held it back.

  The clock is read five times a second, so a frame has a value up to 0.2 seconds old, and
  a change that lasts less can be missing. `rs_stats` shows the newest value.
- `settings_changed`: console variables that differ from the start of the program
- `shadow_maps`: each view of a lamp that has a place in the shadow atlas, with its
  light, range and size. `drawn` says why the frame drew it again, and is null for a map
  that stayed from an earlier frame. `waits` instead of `drawn` says why a map is out of
  date that the frame did not draw, because its lamp lights nothing in the picture.
  `moving` names the first thing in the view that moves, and `moved_mm` says how far at
  least. An object that moves by less than a tenth of a texel does not count. `level` is
  `kept` if the shadows of what never moves in the level stayed from an earlier frame.
  `draws` and `triangles` are what the view draws, or would draw.
- `sun_shadow_maps_read`: the share of each of the three shadow maps of the sun that the
  frame reads. All are 0 without a sun, and in a view that shows no sky and nothing that
  sees the sky, such as a cellar. The maps are not drawn then.
- `draws`: what the frame submitted, grouped by object, model, shader and textures.
  `seen_by` tells whether the camera or only a shadow map needs it. Grass and the
  interface are not listed.
- `images`: for each picture its size, the node after which it was copied, the
  smallest and largest value of each channel, and what the colors mean. `white` is the
  value that is white in the picture.

The parts of a slow frame overlap: `update` contains `objects`, `scheduler`, `physics`
and most of `lua`, `dynamic_submission` contains `skinning` (bones and draws, not the
vertices, which the graph node `gameplay_skinning` moves), and `render_scene`
contains `scene_upload`. `details` is what the main thread still
waits for the grass, which another thread finds. `new_materials` and `model_upload` are what something costs
that is drawn for the first time. Most of it is inside `skinning`.

## Read it from the command line

```sh
cd appdata/captures && cd "$(ls -t | head -1)"

# The worst frames, and the part of each that took longest.
jq -r '.history.slowest_frames[] | . as $f | [.seconds_ago, .total_ms, .gpu_ms,
    (.gpu_clock_mhz // "-"), ((.gpu_limits // []) | join(",")),
    ($f | del(.seconds_ago, .total_ms, .gpu_ms, .gpu_clock_mhz, .gpu_requested_mhz, .gpu_limits,
            .slowest_script, .slowest_script_ms)
        | to_entries | sort_by(-.value)[:4]
        | map("\(.key)=\(.value)") | join(" "))] | @tsv' capture.json

# The most expensive render-graph nodes.
jq -r '.graph_nodes | sort_by(-.gpu_ms)[:15][] | [.gpu_ms, .cpu_ms, .name] | @tsv' capture.json

# How old the input is: the median and the slowest twentieth, in ms.
jq -r '[.history.input_delay_ms_oldest_first[-600:][] | numbers] | sort
    | "\(.[length / 2 | floor]) \(.[length * 0.95 | floor])"' capture.json

# The draws with the most triangles.
jq -r '.draws[:20][] | [.triangles, .count, .object, .model, .shader, .texture] | @tsv' capture.json

# Why shadow maps are drawn again, and what they cost.
jq -r '.shadow_maps | group_by([.drawn, .moving])[] | [length, (map(.draws) | add),
    (map(.triangles) | add), .[0].drawn, .[0].moving] | @tsv' capture.json

# Images with impossible values, for example a scene that is black.
jq -r '.images[] | [.file, (.minimum | tostring), (.maximum | tostring)] | @tsv' capture.json
```

For a problem that lasts longer than one frame, record it with
[Tracy](profiling.md).

## Privacy

The name of the player's account, the name of the computer, the home folder and the
folder of the game are replaced in `capture.json` and `log.txt`. The pictures show
the game. They contain its artwork, so do not add them to this repository or attach
them to a public issue without thinking about that.
