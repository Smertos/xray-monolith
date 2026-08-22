# R5 Lighting, Effects, and Input Repair Design

## Objective

Repair the player-visible regressions exposed after graph-owned sun shadows:

- shadowed scenes must retain R4-equivalent ambient, hemisphere, and lightmap response;
- campfires must retain a useful local light and show their flame/glow effect;
- translucent or additive helper textures must not render as opaque geometry;
- gameplay must not show the operating-system cursor while camera input remains active.

The active render graph remains the only gameplay renderer. The dormant immediate
Vulkan path is a behavior reference, not a second execution path.

## Lighting

The gameplay frame upload applies the same ambient, hemisphere, and sun intensity
scales as R4. The rigid G-buffer path samples the archived secondary lightmap for
lightmapped geometry and keeps direct-sun shadowing isolated to the sun term.

Local-light admission ranks lights by their potential contribution to the camera,
not center distance alone. A light whose range already reaches the camera has the
highest priority. The fixed 64-record shader ABI remains for this tranche; clustered
lighting is separate work.

## Materials and Effects

The R4 blender recipe import distinguishes opaque, alpha-tested, emissive,
transparent, and additive materials. Transparent/additive materials are excluded
from the opaque G-buffer and rendered by a forward graph node with depth testing,
alpha blending, and no depth writes.

Emissive material data reaches the G-buffer instead of remaining permanently zero.
R5 glow adapters publish camera-facing glow sprites through the same forward-effects
node. Particle-effect visuals publish their active effect identity and transform.
The initial reusable particle path supports billboarded, animated fire/smoke effects
needed by campfires; unsupported particle actions fail closed instead of displaying
helper textures as opaque objects.

## Cursor Ownership

The top input receiver and active dialog own the effective cursor mode. A visible UI
cursor cannot independently override a gameplay receiver after its dialog closes.
Cursor visibility changes reapply the complete SDL cursor policy atomically. Tests
cover nested UI ownership and the invariant that gameplay-relative mode hides the
operating-system cursor.

## Validation

Focused tests cover R4 material classification, light ranking, lightmap/emissive ABI,
and cursor ownership. Validation then runs the configured R5 tests, one serialized
native R5 build, and a direct-save gameplay smoke. Screenshots must show readable
shadowed geometry, a visible campfire effect, no opaque `glow_trans` container, and
no operating-system cursor during gameplay camera control.

## Stop Condition

Stop when the focused tests and native build pass and the runtime evidence confirms
the four reported symptoms. If archived particle data requires a larger interpreter,
retain the reusable forward-effects path, report the unsupported operations exactly,
and do not claim generic particle parity.
