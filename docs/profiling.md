# Profile a running game with Tracy

The Linux build of R5 contains the client of [Tracy](https://github.com/wolfpld/tracy)
0.15.1. It waits on `127.0.0.1`, port 8086, and collects nothing until a program
connects. Two command-line programs record a game and export the result as text.
Nothing here needs a graphical interface or special permissions.

## Get the programs

Open the newest successful run of the workflow
[Tracy tools](https://github.com/Smertos/xray-monolith/actions/workflows/tracy-tools.yml)
and download the artifact `tracy-tools-linux`, or use the GitHub CLI:

```sh
gh run download --repo Smertos/xray-monolith --name tracy-tools-linux \
    "$(gh run list --repo Smertos/xray-monolith --workflow tracy-tools.yml \
        --status success --limit 1 --json databaseId --jq '.[0].databaseId')"
tar -xzf tracy-tools-linux.tar.gz && cd tracy-tools
```

`tools/ci/build-tracy-tools DIR` builds the same programs. They must have the
version of the game's client. Otherwise `tracy-capture` reports a protocol mismatch.

## Record

Start the game, go to the place with the problem, and record 10 seconds:

```sh
./tracy-capture -f -o game.tracy -s 10
```

You can record as often as you want while the game runs. If another program uses
port 8086, the game takes the next free port up to 8105. Give that port with `-p`.
The game does not say which one it took; `ss -tlnp | grep AnomalyR5` shows it.

## Read the result

All times are in nanoseconds. Zones measure the CPU unless noted.

```sh
# The 30 zones that cost the most in total, with the count, mean, min and max of each.
./tracy-csvexport game.tracy | (read -r header; echo "$header"; sort -t, -k4 -nr) | head -30

# The same without the time of the zones inside them. Shows where the time really goes.
./tracy-csvexport -e game.tracy | (read -r header; echo "$header"; sort -t, -k4 -nr) | head -30

# Frame times: count, mean, median, 99th percentile and worst.
./tracy-csvexport -u -f Frame -c game.tracy | awk -F, '$1 == "Frame" { print $5 }' | sort -n |
    awk '{ time[NR] = $1; sum += $1 }
        function part(p,  i) { i = int(NR * p); return time[i < NR * p ? i + 1 : i] }
        END { if (NR) printf "frames %d  mean %.0f  median %.0f  p99 %.0f  worst %.0f\n",
            NR, sum / NR, part(.5), part(.99), time[NR] }'

# The 10 worst frames: start time and duration.
./tracy-csvexport -u -f Frame -c game.tracy | awk -F, '$1 == "Frame" { print $4, $5 }' |
    sort -k2 -nr | head -10

# What happened in one of them. Set start and duration to a line from above.
./tracy-csvexport -u game.tracy | awk -F, -v start=5046049354 -v duration=48000000 \
    '$4 >= start && $4 < start + duration { print $5, $1, "thread " $6 }' | sort -nr | head -30

# The GPU, by render-graph node: total, mean and maximum time, and the count.
./tracy-csvexport -g game.tracy | awk -F, 'NR > 1 { sum[$1] += $4; count[$1]++
    if ($4 > max[$1]) max[$1] = $4 }
    END { for (n in sum) print sum[n], sum[n] / count[n], max[n], count[n], n }' | sort -nr | head -30

# Draws, triangles, skinned models and memory. Each line is name, time and value.
./tracy-csvexport -u -p game.tracy | awk -F, '$1 ~ /^(Draws|Triangles|Skinned models|.* memory)$/'

# Errors and warnings that the game wrote to its log during the recording.
./tracy-csvexport -m game.tracy
```

Do not use `tracy-csvexport -F` for the frame times. Tracy counts the time from the start
of the game to the start of the recording as a frame, so its mean and its worst frame
are wrong. The command above uses the zone `Frame`, which exists only for complete
frames.

## What the zones mean

- `Frame` is one turn of the main loop. While a level loads, it is one loading step.
- `Process seqFrame` is the update of the game. It contains `Objects update`,
  `Scheduler` (mostly AI), `Physics`, `Lua: scripts` and `Lua: object update`.
  Names with a slash, such as `stalker/schedule_update/vision`, are parts of the AI.
- `R5 calculate` collects what must be drawn. Its parts are visibility, static and
  dynamic submission, details and shadow casters. `R5 skinning` is one animated model:
  its bones and its draws. The GPU node `gameplay_skinning` moves the vertices.
- `R5 render` prepares the data of the frame. `R5 record graph` contains one zone for
  each render-graph node, which is only the work of the CPU for that node.
- `UI` draws the interface.
- `frame_fence_wait` is long if the CPU waits for the GPU. `queue_present` or
  `acquire_image` is long if both wait for the display.
- `seqLuaGC` runs on the second thread, and so do tasks in `Process seqParallel`.
- `R5 load texture` and `R5 upload textures` run on threads of their own.
- `R5 grass` finds the visible grass on its own thread, beside the static and dynamic
  submission. `R5 details` is only the end of it. If the thread has not begun by then,
  `R5 grass` runs inside `R5 details` on the main thread.

Limits:

- A GPU node begins as soon as the GPU reaches it, while the one before it can still
  run. So the sum of all nodes can be more than the frame took.
- `Draws` and `Triangles` are what the CPU submits. The GPU discards those that a view
  does not show.
- `Process memory` is the resident memory. With an integrated GPU, it can contain a
  part of the video memory.
- GPU zones need `VK_EXT_calibrated_timestamps`, which Mesa has.
- Small functions that run very often have no zone, for example path search.
- Linux keeps 15 characters of a thread name. The main thread is called `AnomalyR5`.

## Pixels per thread on Intel

A thread of Intel Iris Xe has 128 registers for 16 pixels. If a pixel shader needs more,
Mesa makes one for 8 pixels without a message, and every pixel costs more. `ps_solid`,
which draws the opaque world, fits only with 16-bit floats. A few more values that it keeps
across the terrain layers can bring the 8 pixels back. `ps_deferred`,
which lights it, also just fits. Check them after a change to `rigid_surface.hlsl` or
`deferred_light.hlsl`:

```sh
# The compiler of Mesa with a stub instead of the GPU. Needed once, takes 10 minutes.
curl -L https://archive.mesa3d.org/mesa-26.3.3.tar.xz | tar xJ && cd mesa-26.3.3
meson setup build -Dprefix="$HOME/mesa-stub" -Dbuildtype=release -Dtools=drm-shim,intel \
    -Dvulkan-drivers=intel -Dgallium-drivers= -Dplatforms= -Dopengl=false -Dglx=disabled \
    -Degl=disabled -Dgbm=disabled -Dgles1=disabled -Dgles2=disabled -Dintel-rt=disabled
ninja -C build install

# Compiles all pixel shaders of the game for Iris Xe, on any computer and without a GPU.
# Fails if one of these gets 8 pixels. Needs the Vulkan validation layer.
tools/r5_shader_width.py ~/mesa-stub \
    _build/cmake/linux-r5-vulkan/tests/r5_vulkan_core/xray_r5_core_tests
```

The tests in CI do not run this, because it needs that build of Mesa.

A device without `shaderFloat16` gets the same shaders with 32-bit floats. The log then
says `No shaderFloat16`.

## Cost

Without a connection, a zone is one read of a flag. The client has one thread, which
looks for a connection 100 times per second, and uses 2 MB. During a recording, each
zone costs about 20 ns.

These parts of Tracy are switched off, because they need special permissions, cost time
or replace the crash handler of the engine: sampling, system tracing, call stacks, crash
handling and discovery over the network. `-DXRAY_ENABLE_TRACY=OFF` removes the client
from a build. Windows builds do not contain it, because the Windows toolchain of this
repository has only the parts of the Windows SDK that the game needs.

## Add a zone

Include `xrCore/profiler.h`:

```cpp
PROF_EVENT();              // This function.
PROF_EVENT("Some name");   // From here to the end of the scope. Needs a literal.
```

Use `PROF_EVENT_HOT` in functions that run thousands of times per frame. It measures
only in the old Optick builds of R4.
