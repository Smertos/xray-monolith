# Benchmark shaders on a real GPU

The benchmark compares variants of the R5 shaders, of the render graph, or of settings
on the computer of the player. It loads a saved game, freezes it in fixed views, and
measures the GPU time of each render-graph node for each variant. It also checks that
the picture stays the same. A run takes about 4 minutes.

## Run it

Start it in the folder of the game:

```sh
bench/bench.py                          # The default variants, all views
bench/bench.py fast_sky cheap_shadows   # Only these
bench/bench.py --views village,cellar --seconds 60
bench/bench.py --set 'r2_sun_quality st_opt_high' fast_sky   # Also for the baseline
```

Do not use the computer meanwhile, and connect the power supply. Escape ends the run at
any time; what is measured until then still counts. The summary appears in the terminal
at the end.

The game gets a data folder of its own, `bench/work`, with a copy of the saved game and
of the settings. It does not write to `appdata`.

It needs Python 3.9, a Linux build of R5, and the saved game `test_cordon` or another one
in the same level (`--save NAME`).

Without names, it measures the variants that `bench/variants/default.txt` lists, or all if
there is no such file. Seven variants in five views take about 6 minutes. The
first minute only warms up the chip, so that its clock is as low as it stays
(`--heat SECONDS`).

For an effect of a few tenths of a millisecond, measure only that variant, in one or two
views. Then the time is enough for many rounds, and `±` gets smaller:

```sh
bench/bench.py --views ground,hill --seconds 200 terrain-layers
```

## Add a variant

A variant is a folder in `bench/variants`. It needs no new build of the game. Use lower
case and no spaces in the name.

| File in the folder | Effect |
|---|---|
| `r5/...` | Replaces the file with the same path in `gamedata/shaders`, or adds one: shaders, includes, and the graph and its nodes |
| `variant.json` | Optional: `{"settings": ["r2_sun_quality st_opt_low", "r__tf_aniso 1"]}`. Console commands that apply only to this variant |

For example, `bench/variants/fast_sky/r5/environment/clouds.hlsl`. Copy only the files that
you change, from the commit of the build that the player has. The first line of the
summary names it. With files of another commit, you measure the difference between the
commits as well.

If a shader does not compile, or its interface does not fit the game, the summary shows
the error and the run continues without the variant. A shader that stops the GPU ends the
game. The log in `bench/work/logs` then names the variant that ran last, and the finished
views are kept.

A shader must really use each input that its node declares for that stage. If a variant
removes the last use of one, the game rejects it: "is missing descriptor". Then change the
node as well: take the stage out of `visibility`, or remove the input. Some functions exist
only if an input is bound (`#ifdef XRAY_R5_BINDING_...`). To check a variant without the
game, copy it over `gamedata/shaders` and run `xray_r5_core_tests R5GameplayAbiTests`.

A variant cannot change the C++ side: the records in the buffers, the builtins, and what
the CPU submits. That needs a build of its own.

### A prototype that is not part of the frame

Add a node to the graph. It then runs in the real frame and can read the real G-buffer,
depth, draws, materials and textures.

1. Write `r5/rendergraphs/nodes/my_test.json` and its shader. Take a similar node as the
   model: `gameplay_bloom_x.json` for compute, `gameplay_lighting.json` for the full screen,
   `gameplay_rigid.json` for geometry.
2. Copy `r5/rendergraphs/gameplay.json`, add the node to `nodeFiles`, and add one of its
   outputs to `outputs`: `"my_test": {"source": "my_test.result", "type": "..."}`. Without
   that, the graph leaves the node out, because nothing reads it.

Each node has its own time, so a prototype can have many passes. For a very short pass, add
the same node several times with different ids. A frame can have 128 nodes.

The summary lists the time of every node that the baseline does not have. The total of such a
variant contains them, so it says "SLOWER"; compare its nodes with each other instead.

## Read the result

```
village: 34.81 ms GPU in 5 rounds, 1150 of 1300 MHz, held back by pl1
  control                     34.83 ms    +0.02 ±0.06  only noise, it equals the baseline; same picture
  fast_sky                    33.90 ms    -0.91 ±0.07  faster; same picture (up to 1)
      gameplay_clouds                      0.412 ms   -0.905 ±0.010
```

- The baseline is the game without changes. `control` is the same once more, so its
  difference shows how good the measurement is.
- The time of a frame goes from the begin of the first node to the end of the last one. The
  difference is the median over the rounds, each compared with the baseline of the same round.
- The speed of the chip is taken out of the differences. A warm laptop changes its clock all
  the time, by up to 15 %, which slows down all nodes. A variant changes only some. So the
  script finds the nodes that did not change, and what they gain or lose together is the
  speed of the chip in that turn. The time of the baseline in the first line is not corrected.
- `it contains the changing speed of the chip` means that this was not possible, because the
  variant changes more than 40 % of the frame, or because `r5_pass_times 0` hides the nodes.
  Then `±` is often 2 ms.
- A variant that makes all nodes faster by the same few percent looks like a faster chip, so
  the script does not see it.
- A variant is faster or slower only if the difference is larger than `±`, which is the range
  of 95 % certainty, and at least the difference of `control`. With about 60 nodes, one or two
  can still seem to change by chance.
- The lines below are the nodes that changed. The times of the nodes add up to that of the
  frame, because the time of a node starts when the one before it has ended. So a node can
  gain what its neighbor loses.
- `PICTURE DIFFERS` counts the pixels in which red, green or blue differ by more than 2 of
  255. `control` can differ a little as well: the drops of rain overlap in another order each
  time, and icons of the interface blink. Then the summary only says whether the variant
  differs more.
- `FAILED VIEW` means that the camera or the weather was not that of `bench/views.json`. The
  summary leaves out the times of that view.

`bench/results/<time>/` contains:

| File | Content |
|---|---|
| `summary.txt` | What the terminal showed |
| `result.json` | The same with all nodes: `gpu_ms`, `difference_ms`, `noise_ms`, clocks and limits. [Capture a frame](frame-capture.md) explains the limits |
| `raw.json.gz` | The times of each measured frame |
| `<view>_baseline.png` | The view |
| `<view>_<variant>.png`, `<view>_<variant>_difference.png` | Only if the picture differs. The difference is eight times brighter |

The script deletes the pictures of all but the last three runs. They show the game, so do
not publish them.

## How it measures

For each view, the script writes a Lua file that sets the time, holds the weather, puts the
player at the place, and logs where the camera is. The camera first looks from far away for a
moment. Otherwise the game would unpack the grass around the new place for up to 40 seconds.
Then the script holds the camera at the exact place, because the player falls and slides.
The game runs for four seconds, then it stops: no time passes, nothing moves, and the CPU
submits the same draws in every frame. Then the variants take turns, in every other
round backwards, until the time of the view is over, but for at least three rounds. So a run
with many variants takes longer; the script says how long at the start.

Each turn creates the graph again and empties what it keeps between frames, also for the
baseline, so all of them start equal. In the first 20 frames, a thirtieth of a second
passes for the renderer, so that the rain and the exposure settle. The next 12 frames are
measured. They do not wait for the display.

Each node has two time stamps, also with `r5_pass_times 1`. On an Intel GPU, the driver
lets the GPU run empty for each stamp after a compute pass. So a compute pass never
overlaps with its neighbors, and its time contains one such wait. That is about the same
for each variant, so a difference inside one compute shader is right. The times mislead if
a variant has another number of compute passes, or if it gains because passes overlap. For
that, add `--set 'r5_pass_times 0'`: then the GPU notes only the time of the whole frame.
As a variant of its own, `r5_pass_times 0` tells how much the stamps cost, but only to
about 2 ms.

Some costs of a moving game are missing: new shadow maps of moving things, new textures,
and all of the CPU. Compare variants with it, and use [Tracy](profiling.md) for the rest.

## Views

`bench/views.json` lists them. To add one, copy `position`, `direction`, `weather` and
`time_of_day` from the `capture.json` of a [captured frame](frame-capture.md). All views need
the same level. Keep those with the same time next to each other, because the game must
live through the hours between them. A view with `"only_by_name": true` runs only with
`--views`, such as `ground`, which shows much terrain, `road`, which looks far, and
`hill_back`, which is `hill` with the back turned to it.

## Test the benchmark itself

Software Vulkan shows whether a variant compiles and draws the same, but its times mean
nothing. Use a small window and few frames:

```sh
bench/bench.py --views cellar --heat 0 --warm 3 --frames 2 --seconds 10
```
