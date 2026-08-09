# R5 Persistent GPU Rain Plan

## Objective

R5 must reproduce the drop behavior of the R4 renderer. The new system must remain GPU-driven and owned by the render graph.

One tree branch must hide only the rain below that branch. Rain beside the branch must remain visible.

This work replaces the stateless R5 rain shader. It also removes the shelter test at the camera position.

## Current behavior

The R4 renderer keeps state for a maximum of 2,500 drops. Each drop has a position, direction, speed, lifetime, and impact point.

The R4 engine casts one ray for each new or moved drop. The ray includes static objects and dynamic objects.

An impact stops that drop at the object. Half of the impacts create a splash with a lifetime of 0.3 seconds.

The R4 renderer draws each drop as a camera-facing quad. The quad has a 5-meter trail and a 0.30-meter half-width.

The current R5 shader creates all drop positions from time and hash values. Thus, a drop has no persistent state or impact point.

The R5 fragment shader uses the scene depth. This depth hides a drop behind a visible object, but it cannot find a roof above the drop.

R5 also casts one upward ray from the camera. An object above the camera sets the density of all rain to zero.

## Selected design

### Rain map

R5 will render a rain-occlusion depth map. This document uses the short name "rain map" for this texture.

The rain map will use a 512 by 512 depth image. It will cover a 64-meter by 64-meter area around the camera.

An orthographic view will point in the rain direction. The wind direction will change this view and the drop direction together.

The map origin will align with world-space texels. Thus, camera movement will not move the shelter edges.

The rain map will store the first surface in the rain direction. A small depth bias will prevent leaks at object edges.

The shader can read four adjacent texels for a conservative result. The shader will not use a large PCF filter.

### Objects in the rain map

The rain map will include these object types:

- rigid objects
- skinned objects
- terrain
- trees and other vegetation
- alpha-tested objects

The alpha-tested pass will use the base texture and the material alpha reference. Thus, the complete foliage quad will not become solid.

The rain view will use its own culling result. The camera culling result is not correct for objects above or behind the camera.

### Drop state

The render graph will own a persistent buffer for 2,500 drops. Each record will contain these values:

- current position
- previous position
- direction and speed
- remaining lifetime
- impact position and impact state
- texture orientation
- random seed

The compute shader will use these R4 values:

- a maximum of 2,500 active drops
- a 15-meter horizontal radius
- a source plane 20 meters above the camera
- a 30-meter travel distance
- a 5-meter forward offset from the camera
- a speed from 40 meters per second to 80 meters per second
- a maximum wind angle of 35 degrees
- a maximum random direction change of 15 degrees
- a maximum trail length of 5 meters
- a half-width of 0.30 meters

The environment will supply rain density, rain color, wind, time, and a continuous gust value. A random value will remain stable during one lifetime.

The compute shader will renew a drop after an impact, an expired lifetime, or a volume wrap. A renewed drop will get new random values.

### Drop collision

The compute shader will transform each drop position into rain-map space. It will compare the drop depth with the first surface depth.

A crossing of that depth will create an impact. The shader will record the impact position and stop the visible streak there.

A drop below an existing blocker will remain invisible. A drop beside that blocker will continue to move and remain visible.

### Splash state

The render graph will own a persistent buffer for 1,000 splashes. Each record will contain a position, rotation, age, and lifetime.

Half of the drop impacts will request a splash. A request will use a free record from the splash buffer.

If no free record exists, the shader will discard the request. It will not stop the GPU or replace a live splash.

Each splash will shrink during its 0.3-second lifetime. Then the compute shader will return its record to the free pool.

The first splash pass will use a camera-facing quad and the rain texture. If R5 supports `dm\\rain.dm`, the implementation can use it.

If R5 cannot load that mesh, the quad will remain active. The renderer will write one diagnostic message for the mesh failure.

### Streak shader

The vertex shader will read the persistent drop buffer. It will not create a drop position from the frame time.

The vertex shader will project the current and previous positions. This projection will produce a motion-blurred streak.

The streak length will follow the speed and frame exposure. The 5-meter R4 length will remain the maximum length.

Each lifetime will get small changes to width, length, and brightness. These changes will prevent identical streaks.

The fragment shader will use `fx\\fx_rain`, the environment color, source-alpha blending, and the squared fog value.

The fragment shader will use scene depth for a soft intersection. It will also reject fragments behind opaque scene geometry.

The rain map will control shelter. The camera position will not control shelter.

### Draw commands

The compute shader will write indirect commands for streaks and splashes. Inactive records will not create visible geometry.

The rain pass will keep the FP16 overlay and the separate composite pass. This structure keeps the graph resource owners clear.

## Graph order

Implement the graph nodes in this order:

1. Cull scene draws for the rain view.
2. Render opaque blockers into the rain map.
3. Render alpha-tested blockers into the rain map.
4. Advance the drops and splashes in a compute node.
5. Write the indirect commands in the compute node.
6. Render the normal gameplay scene.
7. Render the rain streaks into the rain overlay.
8. Render the splashes into the rain overlay.
9. Composite the rain overlay over the scene color.

The graph will declare all image and buffer dependencies. The existing sync2 code will create the required barriers.

The implementation must not add `vkDeviceWaitIdle`, `vkQueueWaitIdle`, or a wait for each frame.

## Resource lifetime

A level load or a new graph generation will initialize the drop state. A compatible shader reload will keep the drop state.

A level unload or renderer shutdown will release the rain resources. A frame without level geometry will publish zero rain commands.

Zero rain density will retire all visible drops and splashes. The allocated buffers will remain ready for the next weather change.

If graph compilation fails, the current graph will remain active. A change to a persistent resource shape will require a new backend generation.

## Tests

Add tests for these contracts:

- the CPU and HLSL record sizes and offsets
- the new compute shaders and graphics shaders
- the persistent buffer lifetime
- the graph reload rules
- the sync2 barriers
- the alpha-tested blocker inputs
- the initial drop state
- drop renewal and rain-map collision
- the 50-percent splash rule
- splash pool exhaustion
- removal of the camera-wide density multiplier

Run the focused R5 tests. Then run one serialized native R5 build with a maximum of four compiler jobs.

Use the Anomaly smoke copy for the runtime test. Make sure that these results occur:

- A branch hides only the rain below the branch.
- A roof and the basement hide the rain below them.
- Rain remains visible through a door or another opening.
- Wind moves the shelter boundary in the same direction as the streaks.
- Drops stop at visible surfaces.
- Impacts create short splash effects.
- The validation log and the synchronization-validation log contain no new errors.

Stop the test game after the runtime test.

## Limits

This work includes persistent drops, the rain map, collision, shelter, and splashes. It does not include wet materials, puddles, or rain audio changes.

This work does not add temporal upsampling, rain-map cascades, ray queries, or a general particle system.

The rain map will have a resource contract that a later wet-surface pass can use.

## Stop condition

When the tests, build, and runtime requirements pass, stop the work.

If a runtime result requires the user, report that result as not complete. Do not add unrelated renderer work.
