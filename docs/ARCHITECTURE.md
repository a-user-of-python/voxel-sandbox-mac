# Architecture and Milestone Plan

This document is the plan required by §20 of the master prompt: architecture,
milestone order, the smallest playable vertical slice, and how the x86-64
build is produced and verified. Implementation status lives in
[PROGRESS.md](../PROGRESS.md); user-facing docs in [README.md](../README.md).

## 1. Platform and toolchain decisions

| Decision | Choice | Why |
|---|---|---|
| Language | C11 core, no Objective-C | §2 allows ObjC only if a macOS API needs it; SDL2 + OpenGL need none, so the bridge is zero lines. |
| Build | CMake + Clang (GCC-compatible) | §2. One CMake project builds the sim core, the game, and the tests. |
| Window/input | SDL2 2.30.x, pinned tarball, built in CI with caching | Reproducible; same library on macOS and Linux dev machines. |
| Rendering | OpenGL 3.3 core profile via SDL2 | Works on every Intel Mac including macOS 26 (deprecated by Apple but fully functional). Avoids a Metal/ObjC bridge entirely. Documented limitation: no dynamic shadow maps; depth comes from per-face directional shading + per-vertex ambient occlusion. |
| Target arch | x86-64 (`-arch x86_64`, `CMAKE_OSX_ARCHITECTURES=x86_64`) | The user's Mac is a 2019 Intel MacBook Pro. CI runners are Apple Silicon, so the app is cross-compiled and the binary's architecture is verified with `lipo`/`file` in the build log. |
| Deployment target | macOS 11.0 | Covers any Intel Mac that can run a modern macOS. |

## 2. Module map (§16 layout, implemented on demand)

```
src/core/       vecmath (vec3/mat4/quat), diagnostics counters, RNG
src/materials/  material database + parser, reaction table + parser
src/world/      chunked voxel world (16^3 chunks, hash map), DDA raycast,
                flood fill / connectivity queries
src/physics/    rigid-body assemblies, voxel-grid collision, contact
                damage, fracture + body splitting, projectiles, debris pool
src/simulation/ thermal conduction + phase change, fluid/gas cellular
                pass, reaction tick, component heat — one shared "sim tick"
src/vehicles/   component definitions and per-component behavior
                (wheel, thruster, wing, control surface, seat, battery,
                motor, launcher, sensor)
src/construction/ builder edit ops, undo/redo, copy/paste, blueprints
src/save/       versioned binary save format (world + bodies + blueprints)
src/render/     OpenGL renderer: chunk mesher with AO, body meshes,
                instanced debris, bitmap-font text, UI primitives
src/ui/         material browser, inspector, debug overlay, help
src/platform/   SDL2 main loop, player controller, input, key bindings
data/           materials.txt (118 elements + compounds), reactions.txt,
                components are code-defined types with data-like params
tests/          C test harness; every §18 acceptance item maps to a test
```

The **sim core** (everything except `render/`, `ui/`, `platform/`) has no
SDL/OpenGL dependency. It compiles and runs identically on Linux, on the
arm64 CI runner, and — via Rosetta 2 when the runner provides it — as an
x86-64 binary. The shipped `.app` runs the same core.

## 3. Core data model

- **Voxel size 0.5 m.** World voxel = `{ uint16 material; uint8 damage;
  uint8 flags }`. Damage is persistent (§3, §10) and stored in saves.
- **Static world**: sparse hash map of 16×16×16 chunks. Original terrain is
  flat: bedrock at y=0, stone, then soil, top surface at y=15.
- **Bodies (assemblies)**: a dynamic voxel set with position/quaternion,
  linear/angular velocity, per-voxel material/damage/temperature, and a
  component list. Mass, centre of mass and inertia are computed from the
  voxels' real material densities (§8: a machine's mass *is* its voxels).
- **Two build modes** (Space-Engineers-style, keeps cars possible and
  collapses emergent):
  - *Build mode*: placed voxels merge into the static world.
  - *Assemble mode*: placed voxels form/join a rigid body.
  - When static-world voxels lose every connection to anchored ground
    (flood fill no longer reaches bedrock), the component converts into a
    body and falls — destruction-driven collapse, not a scripted event.
  - When a body's voxels are destroyed, connectivity is re-checked and the
    body splits into one body per remaining component.
- **Components** attach to body voxels (type + facing + params + state).
  Same-body components share one power net (documented simplification:
  no per-wire routing in v1).
- **Temperature**: sparse map for world voxels, per-voxel field for body
  voxels; only an *active set* (recently touched / non-ambient voxels)
  is ticked, at 10 Hz, with a per-tick budget (§14).

## 4. Simulation design (one shared sim, §8/§9)

Fixed-step physics at 60 Hz with an accumulator; slow-motion and step
controls scale/pause the accumulator. Per step:

1. Component update: thrusters/wheels/wings apply forces *at their voxel
   position* on their body, so torque, wing damage and engine failure all
   emerge from the same force path. Engines heat up; overheating degrades
   condition, which degrades thrust — failure is a state, not a script.
2. Rigid-body integration + collision against the voxel grid (per-voxel
   contact sampling, impulse + friction, torque from contact points).
3. Contact damage: impact energy density vs. material strength/hardness
   produces localized damage on both sides; material traits modulate it
   (brittle → neighbour shatter, ductile → damage accumulates as
   deformation before fracture, soil → compression into a denser variant,
   rubber → energy returned as bounce, little damage).
4. Fracture/split checks for damaged bodies and severed terrain.
5. Sim tick (10 Hz): thermal conduction, phase changes (melt/boil via
   material data), data-driven reactions, fluid/gas cellular movement,
   burning, corrosion. All read/write the same voxel state as physics.
6. Projectiles (abstract game devices, §7): energy projectiles whose
   impacts feed the *same* contact-damage path as collisions.

Debris is a pooled particle system (position/velocity/spin, gravity,
ground rest, budget-capped, §14).

## 5. Milestone plan (§17, in order, playable at each step)

1. **Foundation** — CMake/CI, window, camera, flat world, place/remove,
   player gravity/collision, debug overlay.
2. **Materials** — data-driven DB (elements + engineering materials),
   inspector, material-dependent collision response.
3. **Construction** — assemble mode + bodies, copy/paste, undo/redo,
   blueprint save/load.
4. **Destruction** — localized damage, fracture, debris, terrain
   deformation, persistent damage + collapse conversion.
5. **Machines** — components (motor, wheel, thruster, battery, seat),
   control channels, prebuilt assemblies.
6. **Vehicles/aircraft** — driving, lift/drag, control surfaces, engine
   condition/failure, crash outcomes from the shared sim.
7. **Material simulation** — thermal, phase change, reactions, fluids
   and gases, adaptive scheduling.
8. **Game devices** — abstract launcher/blaster components and tools on
   the shared damage model.
9. **Content** — full 118-element data pass, more compounds, components,
   premade blueprints.
10. **Polish** — profiling pass, stability/memory soak test, save
    compatibility test, docs, reproducible-build verification.

Smallest playable vertical slice = end of Milestone 1 + the material
subset of Milestone 2: walk a flat world, place/remove real materials,
watch things fall and collide.

## 6. Acceptance strategy (§18)

Every §18 item maps to an automated test in `tests/` running the real sim
core headlessly (build a car through the builder API, drive it through
the control API, measure displacement; build a plane, throttle up,
measure altitude; overheat the engine, watch it descend; crash a body,
check localized persistent damage after a save/load round-trip; etc.).
Item 1 (the x86-64 build launches) is gated in CI: the x86-64 `.app` is
compiled and linked, its architecture verified with `lipo`, and the
x86-64 *test binary* is executed under Rosetta 2 when the runner image
provides it (the run log states which happened). The GUI launch itself
can only be finally confirmed on the user's Mac; the app also supports
`--selftest`, which runs the whole acceptance suite in-process without
opening a window.

## 7. Known approximations (honest list, §19)

- No dynamic shadow maps; per-face shading + voxel AO instead.
- Inertia tensor is diagonal in the body frame (computed from the voxel
  distribution); off-diagonal terms ignored.
- Body-vs-body collision samples the smaller body's voxels against the
  larger body's occupancy hash — no full mesh contact.
- Fluids/gases use a cellular pass on world voxels only; fluids inside
  bodies count as cargo mass (no sloshing).
- Pressure is modelled as radial impulses from energy releases and gas
  generation in the cellular pass, not a Navier–Stokes field.
- One power net per body; no wire routing, no per-circuit breakers.
- Chemistry is a data-driven subset (~25 reactions), not all pairs.
- Elements are present as full data (§4) with real physical properties;
  elements whose real behaviour is exotic get the reaction coverage the
  data table gives them — coverage is reported in PROGRESS.md.
