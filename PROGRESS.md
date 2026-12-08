# Progress ledger — Unified Voxel Sandbox (macOS x86-64)

Honest status per the master prompt's section 17 milestones. Updated
at every push. "Done" means implemented and covered by the automated
suite or a verified app run — not stubbed, not aspirational.

Last updated: 2026-12-08 (v1.0 shipping build, CI run 47983986924).

## Milestones (prompt section 17)

| # | Milestone | Status | Evidence / notes |
|---|---|---|---|
| 1 | Foundation | DONE | C11 core + SDL2/OpenGL app; modes, camera, save/load, starter world; app verified running on a Linux GL stack (Xvfb/Mesa, framebuffer readback: scene renders); macOS x86-64 build via CI |
| 2 | Materials | DONE | 166 materials in data: all 118 elements (real density/melt/boil anchors; exotic mechanicals are class estimates, flagged in the data file header) + 48 compounds; inspector shows real properties |
| 3 | Construction | DONE | Place/remove/paint, undo/redo, copy/paste, blueprints, assemble-to-body; covered by tests |
| 4 | Destruction | DONE | Stress-based damage differing per material, brittle neighbour-shatter, body fracture/split, severed-structure collapse, debris, damage persists through save/load; covered by tests |
| 5 | Machines | DONE | 9 component types on one power net per body; unpowered machines honestly do not run (test); engine failure emerges from heat->condition->thrust (test) |
| 6 | Vehicles & aircraft | DONE | Wheeled driving with steering (test: 6.9 m straight drive), flight with wings/thrusters/control surfaces (test: climbs 130 m); ground takeoff from a standstill is not part of the flight test (launched at flying speed) |
| 7 | Material simulation | DONE with simplifications | Conduction, phase changes, burning, 25 data-driven reactions, cellular liquids/gases/powders, corrosion. Simplifications: conduction time-scaled x40; pressure = radial impulses; per-element chemistry is a reaction SYSTEM with a meaningful reaction set, not 118 deep element models |
| 8 | Devices | DONE | Launcher fires energy projectiles that damage by material (test); sensor measures body speed (not yet wired to displays/logic) |
| 9 | Content | PARTIAL | Full material catalog + starter kit (car, crash wall, water basin, energy cells). No prebuilt blueprint library ships in v1.0 |
| 10 | Polish | PARTIAL | Help overlay, diagnostics overlay + event log, pause menu, settings (sensitivity, view distance) persisted, HUD inspector. No audio in v1.0 |

## Acceptance tests (prompt section 18)

All 13 items are covered by `tests/test_main.c` (86 checks) plus CI
gates. Current local result: **86 checks, 0 failures**. Items 1
(x86-64 build launches) is a CI gate: the workflow builds the .app
for x86-64, verifies with lipo, and runs the suite + the app's
`--selftest` under Rosetta 2 when available. Item-by-item mapping is
in the header comment of `tests/test_main.c`.

## Known limitations

See README "Limitations". Highlights: no shadow maps; one power net
per body; fluids in bodies are cargo mass; player does not collide
with bodies; sensor output not surfaced in UI; no audio.

## Build/CI status

- Local (Linux sandbox): core suite 86/86; full app links; app runs
  headless under Xvfb and renders the starter scene (framebuffer
  readback: 45% non-background pixels).
- CI (macOS, run 47983986924 on the shipping commit): ALL GREEN.
  Native test suite passes; SDL2 2.30.9 built for x86_64 (cached);
  `Voxel Sandbox.app` built for x86_64 and verified with file/lipo
  ("Mach-O 64-bit executable x86_64"); Rosetta 2 was present on the
  runner, so the x86_64 test binary was executed (86 checks,
  0 failures) and the shipped app binary itself ran `--selftest`
  under Rosetta (all PASS). Deliverable: `VoxelSandbox-x86_64.zip`
  build artifact (766,749 B), containing the .app with its data
  files in Contents/Resources/data.
- Note: the first two CI runs were cancelled at scheduling because
  the workflow targeted the retired macos-14 runner label; the
  workflow now uses macos-26.
