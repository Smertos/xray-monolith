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
