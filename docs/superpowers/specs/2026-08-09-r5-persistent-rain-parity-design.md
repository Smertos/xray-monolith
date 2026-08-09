# R5 Persistent GPU Rain Parity Design

## Objective

Replace R5's stateless procedural rain and camera-wide shelter switch with a
persistent GPU rain system that reproduces R4's drop lifecycle, spatial
occlusion, collision impacts, and splash behavior. Rain beneath one tree branch
must disappear only beneath that branch. Nearby unblocked rain must remain
visible.

The implementation remains graph-owned and GPU-driven. It must not restore
R4's per-drop CPU ray casts or per-frame CPU vertex generation.

## Existing Behavior

R4 owns up to 2,500 persistent rain items. Each item has a position, direction,
speed, lifetime, collision time, and collision point. New and wrapped drops ray
cast along their individual fall directions against static and dynamic
geometry. A hit clips that drop's lifetime and has a 50 percent chance to spawn
a shrinking 0.3-second splash. The renderer expands each live drop into a
camera-facing textured quad with a five-metre trail and 0.30-metre half-width.

R5 currently reconstructs 2,500 stateless drops from time and hashes in the
vertex shader. The fragment shader rejects pixels behind camera depth, but it
does not know whether a world-space drop is below a roof. A separate upward ray
from the camera scales the density of the entire rain pass. Any roof or branch
above the player therefore removes all surrounding rain.

## Selected Architecture

### Directional rain-occlusion map

R5 renders a 512 by 512 depth map over a 64 by 64 metre camera-local area. The
orthographic view points along the current wind-adjusted rain direction, so an
awning can block vertical rain while allowing sufficiently wind-blown rain to
pass beneath its edge. The projection origin snaps to rain-map texels to prevent
occlusion boundaries from crawling as the camera moves.

The pass includes rigid, skinned, terrain, tree, and other alpha-tested scene
geometry. Alpha-tested blockers sample their base texture and apply the same
material alpha reference as the gameplay geometry pass. This makes opaque
branches and leaves block rain without turning the complete foliage quad into a
solid roof.

The map stores the first surface reached from the rain source. A small depth
bias and at most a 2 by 2 conservative sample prevent edge leaks. No broad PCF
filter is used because rain exposure is a binary geometric result.

### Persistent drop simulation

A graph compute node owns persistent state for 2,500 drops. Each state record
contains position, previous position, direction, speed, remaining lifetime,
collision position, collision state, UV orientation, and random seed.

The compute node reproduces R4's behavioral constants:

- density-dependent active count up to 2,500;
- 15-metre camera-local horizontal radius;
- source plane 20 metres above the camera and 30-metre fall range;
- five-metre camera-forward spawn bias;
- 40 to 80 metres per second base speed;
- wind tilt up to 35 degrees and per-drop deviation up to 15 degrees;
- five-metre visual trail and 0.30-metre half-width;
- renewal after impact, expiry, or horizontal wrapping.

Environment wind and a continuous gust value are frame inputs. Random values
remain stable for each drop lifetime and change only when that drop renews.
Level load, graph replacement, and renderer recreation initialize all drops;
level unload and renderer teardown release the persistent resources.

For every live drop, the simulation transforms its current and next positions
into rain-map space. Crossing the stored blocker depth records the world-space
impact point, ends the visible streak at that point, and requests a splash with
R4's 50 percent probability. Drops below an existing blocker never become
visible, while drops beside that blocker continue normally.

### Persistent splash simulation

A second persistent pool contains at most 1,000 splashes. A collision request
allocates an available entry, assigns the impact position and random rotation,
and gives it R4's 0.3-second lifetime. The compute pass advances and retires
entries. Exhausting the pool drops new requests rather than stalling or
overwriting a live splash.

The splash graphics node draws only active entries. Its first implementation
uses R5's published legacy rain image and a camera-facing shrinking impact
quad. If the existing R5 model publication can consume `dm\\rain.dm` without a
new general model path, the node uses that legacy mesh instead. Failure to load
the optional legacy mesh must retain the quad fallback and report one focused
diagnostic.

### Streak rendering

The current stateless position reconstruction is removed. The vertex shader
pulls persistent drop state and expands each active drop into a camera-facing
quad. It projects the current and previous drop positions, allowing trail
length to reflect velocity and frame exposure while retaining R4's five-metre
maximum. Length, width, and brightness receive bounded per-lifetime variation
so repeated streaks are not visually identical.

The fragment shader retains the `fx\\fx_rain` texture, environment rain color,
source-alpha blending, and squared fog fade. It uses the camera depth buffer for
a soft intersection fade near visible surfaces and a hard rejection behind
opaque geometry. The rain-occlusion decision comes from persistent simulation,
not from the camera position or a fragment-only indoor heuristic.

Streak and splash draws use graph-produced indirect commands. Inactive entries
do not generate visible geometry. The current FP16 rain overlay and explicit
composite remain because they preserve graph ownership and avoid aliasing the
scene-color producer.

## Render-Graph Order and Synchronization

The gameplay graph orders the new work as follows:

1. Cull scene draws for the rain view.
2. Render opaque and alpha-tested blockers into the rain-occlusion depth map.
3. Advance persistent drops and splashes and write indirect commands.
4. Render the ordinary gameplay scene.
5. Render rain streaks using rain state and camera depth.
6. Render splash particles into the rain overlay.
7. Composite the rain overlay over scene color.

All image and buffer dependencies are declared in graph JSON. Existing sync2
planning provides depth-attachment-to-compute-sampled, compute-write-to-vertex-
read, compute-write-to-indirect-read, and color-attachment-to-fragment-sampled
transitions. The implementation must not add queue-idle or device-idle waits.

## Failure and Reload Behavior

Graph compilation fails transactionally if a rain shader, binding, resource,
or synchronization contract is invalid. The previously published graph remains
active. Shader reload that changes persistent rain resource shape requires a
backend-generation replacement; a compatible shader-only reload retains
simulation state.

When rain density reaches zero, compute retires visible drops and splashes but
keeps allocated buffers for later weather changes. An unavailable level scene
publishes zero active commands rather than accessing stale geometry.

## Validation

Static and automated validation must cover:

- CPU and HLSL ABI sizes and offsets for drop, splash, and rain-view records;
- graph parsing and shader compilation for all new compute and graphics nodes;
- persistent buffer lifetime and graph-reload compatibility;
- sync2 barriers for the depth map, state buffers, counters, and indirect draws;
- alpha-tested rain blocker bindings;
- deterministic initialization, renewal, collision crossing, splash
  probability, and pool-exhaustion policy at a testable simulation seam;
- absence of the camera-wide rain-density multiplier;
- one serialized native R5 build with at most four compiler jobs.

Runtime acceptance uses the Anomaly smoke copy and checks these scenes:

- beneath a tree branch, only rain geometrically beneath the branch disappears;
- beneath a roof or inside the basement, rain remains absent;
- rain remains visible through doors and other openings;
- wind changes the shelter boundary in the same direction as streak motion;
- drops terminate at visible surfaces and produce short-lived impact splashes;
- validation and synchronization-validation logs remain clean.

The test game must be stopped after evidence is collected.

## Boundaries

This tranche implements R4 parity for falling streak state, collision-based
spatial shelter, and collision splashes. It does not add wet-material response,
puddles, rain audio changes, temporal upsampling, multi-cascade rain maps, ray
queries, or a general-purpose particle framework. The rain map is declared so a
later wetness pass can consume it without changing its ownership contract.

## Stop Condition

Stop when the focused tests and native R5 build pass and runtime evidence meets
the branch, basement, opening, wind, and splash checks above. Report any runtime
check that still requires user reproduction rather than expanding this tranche.
