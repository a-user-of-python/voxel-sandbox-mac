# Progress ledger — Unified Voxel Sandbox (macOS x86-64)

Honest status per the master prompt's section 17 milestones. Updated
at every push. "Done" means implemented and covered by the automated
suite or a verified app run — not stubbed, not aspirational.

Last updated: 2026-12-08 (v1.1, see Corrections below).

## Corrections — v1.1 (2026-12-08): v1.0 shipped with an invisible UI

**Device verdict that prompted this:** v1.0 launched on the user's
real Intel Mac and rendered the starter world correctly, but appeared
completely dead — no HUD, no first-launch help overlay, and no key or
mouse input did anything. That verdict was correct, and every v1.0
check had missed the defect class entirely.

**Root cause — the 2D UI pass was not self-contained (two linked GL
state defects in `src/render/text.c` / `src/render/render.c`):**

1. *Invisible UI.* `render_init()` enables `GL_CULL_FACE` (back-face)
   for the voxel pass and nothing ever disabled it. The UI vertex
   shader flips Y to convert window coordinates to NDC, which
   reverses triangle winding — so with culling on, **every UI
   triangle was culled as a back face**. The HUD, help overlay and
   menus drew nothing, on every platform, while the 3D scene (whose
   winding is correct in view space) drew fine.
2. *Latent crash in the same draw.* The UI's vertex attrib pointers
   were set once at init in a VAO that the 3D pass also wrote attrib
   pointers into, so the UI draw read foreign buffers — including the
   selection-box VBO that `render_box_lines` created and deleted
   every frame — using the UI's vertex count. Under Mesa this
   segfaulted inside the GL driver ~2 s into unpaused play (ASan:
   `ui2d_flush` → `glDrawArrays` → gallium, READ at 0xC). The Mac's
   driver tolerated the bad reads, which is why the Mac showed a
   live scene with no UI instead of crashing.

**Why it looked like dead input:** the game starts *paused* behind
the first-launch help overlay (`help_open = 1`). With the overlay
invisible, WASD did nothing (simulation paused), clicks did nothing
(pointer capture and editing are blocked while help is open), and
mouse-look did nothing (never captured) — with no on-screen text to
explain any of it. The input handlers themselves were never broken:
driving the v1.0 code with real X11 input headlessly, Esc, H, W and
click all behaved exactly as written. Only the UI assertions failed.

**Why every prior check missed it:** the automated suite is headless
core tests (no window ever opens); the shipped binary was only run
with `--selftest`, which returns before `SDL_Init`; and the one
graphical check (Xvfb launch + framebuffer readback, "45%
non-background pixels") asserted only that the 3D scene rendered —
the UI contributes almost nothing to that metric, and no check ever
probed for UI pixels or injected a single input event. **The
interactive frame loop was never exercised anywhere.** CI green was
real, and it was about a program nobody had ever actually played.

**The fix (no loop stage skipped, no workaround):** `ui2d_flush` now
disables/restores cull state for its own pass and re-specifies its
attrib pointers against the UI VBO on every flush; the scene pass
owns a dedicated VAO (`g_scene_vao`); the selection-box line VBO is
persistent instead of created/deleted per frame; `ui2d_init` leaves
no VAO bound. Each draw pass now depends only on state it sets
itself.

**The new gate (permanent):** `tools/smoke_driver.c` runs the real
app under Xvfb, drives it with synthetic OS-level X11 input (XTest —
the same path a real keyboard takes; `SDL_PushEvent` was verified
insufficient because it does not feed `SDL_GetKeyboardState`), and
asserts on the app's heartbeat (`VXS_HEARTBEAT_FILE`: per-stage
markers plus per-frame state and a framebuffer probe of the HUD
area): frames advance past 120, HUD/help pixels are present at
launch, Esc dismisses help, holding W moves the player, H reopens
help, a click captures the pointer. It runs in CI as the `smoke`
job on every push. **Before the fix it failed exactly where the
device did** (`ui_dark=0 ui_white=0`, then the app segfaulted at
frame 155); **after the fix all 7 assertions pass**, the core suite
is still 86/86, and the ASan build survives the input sequence that
previously crashed it.

**Player size (user request, same release):** the player is ~15%
smaller — collision height 1.70 → 1.45 m, half-width 0.32 → 0.27 m,
eye height 1.55 → 1.32 m. Against the 0.5 m voxel grid the player is
just under 3 voxels tall, still sees over a 2-voxel (1.0 m) ledge,
and the unchanged jump still clears ~1.5 m. The smoke test's
movement assertions run at the new eye height.

## Milestones (prompt section 17)

| # | Milestone | Status | Evidence / notes |
|---|---|---|---|
| 1 | Foundation | DONE | C11 core + SDL2/OpenGL app; modes, camera, save/load, starter world; macOS x86-64 build via CI. NOTE: v1.0's "app verified running (Xvfb readback)" evidence covered only the 3D scene — see the v1.1 Corrections above; interactive-loop verification is now the CI `smoke` gate |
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

- v1.1 (CI run 48049747026 on the shipping commit): ALL GREEN, both
  jobs. The new `smoke` job (ubuntu-24.04) built the app + driver and
  the interactive smoke test passed all 7 assertions in CI
  (ui_dark=23694 at frame 1; W moved the player 9.28 m). The `build`
  job (macos-26) repeated the v1.0 gates: native suite, x86_64 .app
  verified with file/lipo, x86_64 suite + shipped-binary `--selftest`
  executed under Rosetta 2. Deliverable: `Voxel Sandbox Mac v1.1.zip`
  (768,221 B), .app bundle version 1.1.0, Mach-O x86_64 verified in
  the delivered zip.
- Local (Linux sandbox): core suite 86/86; full app links; app runs
  headless under Xvfb and renders the starter scene (framebuffer
  readback: 45% non-background pixels — scene only; UI visibility is
  covered by the smoke gate above, not this metric).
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
