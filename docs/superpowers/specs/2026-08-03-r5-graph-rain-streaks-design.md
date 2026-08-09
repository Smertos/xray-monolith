# R5 Graph-Owned Rain Streaks Design

## Objective

Render the first gameplay weather effect entirely through the R5 render graph.
Active weather rain must produce camera-local, wind-driven streaks whose density
and color come from the current environment descriptor. The effect must remain
hot reloadable with the rest of the gameplay graph.

## Selected Design

Add a reusable `draw_procedural` graphics work operation. Its JSON contract owns
a positive `vertexCount`; execution records one non-indexed Vulkan draw without
requiring a vertex buffer. Rain uses `SV_VertexID` to generate 2,500 billboard
quads (15,000 vertices) around the camera with deterministic hashes. Vertices
above the active weather density are clipped in the vertex shader.

The rain pass writes a transparent FP16 overlay. It samples gameplay depth and
rejects streak fragments behind opaque geometry. A following fullscreen pass
composites the overlay over the cloud-composited scene. This avoids mutating or
aliasing a producer's color attachment and keeps dependencies explicit.

The shared frame ABI gains rain color and density. The fixed R4 `fx/fx_rain`
texture is exposed as an external sampled image, while placement, wind tilt,
length, width, animation, and opacity are shader-owned.

## Distribution Correction

The first implementation assigned every drop one permanent horizontal position
and wrapped only its height. In motion this exposed the camera-local volume as a
cylinder with a scrolling texture. The corrected stateless simulation hashes a
new horizontal spawn, direction perturbation, speed, and UV orientation for
each drop lifetime. It uses R4's 30 metre fall distance, 40--80 m/s speed range,
five metre camera-forward bias, and density curve. Its 30 metre square spawn
field approximates R4's wider steady-state wrapping envelope rather than
trapping every stateless drop inside R4's narrower initial birth square.
The generated quad preserves R4's geometry and texture contract exactly: its
head is the simulated drop position, its trail extends five metres times the
visual-density factor opposite the fall direction, and its half-width is 0.30
metres. The atlas X axis runs from trail to head and its Y axis runs across the
billboard. This mapping matters because `fx_rain` stores horizontal streaks;
transposing the axes turns them into bright, oversized fragments. Apparent
size must therefore be corrected through the source geometry and UV contract,
not a camera-distance scale clamp.

R4's `effects\\rain` particle recipe uses source-alpha blending. The R5 overlay
therefore accumulates streak RGB and coverage with source-alpha blending into
a transparent target. Its composite treats the accumulated RGB as
premultiplied and applies it over the scene once. Overlapping streaks must not
overwrite one another or apply their accumulated alpha a second time.
The fragment path preserves R4's squared environment-fog fade and hard
scene-depth occlusion. It also fades procedural streaks across the first ten
metres from the camera so a newly spawned five-metre quad cannot cross the near
plane at full opacity or form a close repeated curtain. R4's optional
soft-particle branch remains deferred until R5
publishes the corresponding setting and reproduces that depth contract. It
must not be forced on because doing so suppresses rain over terrain while
leaving rain over the depthless sky unaffected.

Rain consumes actual environment wind direction and velocity through a separate
frame field. The vegetation oscillator is not a weather input. A persistent GPU
particle buffer remains deferred until collision splashes require per-drop hit
state; this correction must not add that state only to hide a distribution bug.

## Alternatives Rejected

- Porting R4's CPU simulation would preserve collision-selected endpoints but
  would first require a general dynamic particle stream and legacy rain-state
  access. That is too large for the first weather slice.
- A fullscreen-only rain shader would be smaller but would make rain visibly
  screen-space and provide a poor foundation for parity.

## Boundaries

This slice does not implement collision splashes, wet-surface response,
thunderbolts, SSFX rain refraction, or the general particle system. Those remain
separate corpus slices.

## Validation and Stop Condition

Parser/rendering tests must prove the procedural count is validated and reaches
frame execution. Gameplay ABI tests must compile both rain programs and retain
the new graph dependencies and external image. Native and MinGW R5 builds must
pass. A direct-save storm smoke must show rain streaks with clean graph and
validation logs. The slice stops after that evidence and a focused commit.
