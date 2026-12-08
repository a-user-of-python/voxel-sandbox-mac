# Voxel Sandbox (macOS, x86-64)

A unified voxel sandbox: build structures and machines out of real
materials — all 118 elements plus engineering compounds, each with
density, strength, thermal and chemical properties — then watch one
shared simulation push back. Things bend, break, melt, burn, react,
collapse, drive and fly, all from the same material data. Nothing is
scripted per-object: if a machine fails, it fails because its parts
overheated, lost power or broke.

Native macOS application for Intel (x86-64) Macs. The simulation core
is portable C11 with no platform dependencies; the app shell is
SDL2 + OpenGL 3.3.

## Running

The CI build produces `Voxel Sandbox.app` (unsigned). macOS will
refuse to open an unsigned app by double-clicking; either
right-click the app and choose **Open**, or run:

```
xattr -dr com.apple.quarantine "Voxel Sandbox.app"
```

Requires macOS 11 or later on an Intel Mac.

On first launch you spawn next to a starter kit — a drivable car, a
crash-test wall, a water basin and some energy cells — with the help
screen open. Press **E** aiming at the car's seat to drive it.

## Controls

| Input | Action |
|---|---|
| Click window | Capture mouse (mouse-look) |
| Esc | Menu / exit vehicle |
| 1 / 2 / 3 | Walk / Build / Assemble mode |
| WASD, Space | Move, jump (walk mode) |
| F | Toggle fly (walk mode); fly: Space up, Ctrl down |
| Tab | Open material/part palette (mouse) |
| Left / right click | Place / remove (Build), assemble / add part (Assemble) |
| [ ] or wheel | Cycle material |
| P | Paint target with selected material |
| T | Cycle place option (steering, control channel, thruster facing) |
| E | Enter/exit a body (aim at it; a seat makes it respond) |
| W/S, A/D | Throttle, steering (driving) |
| Arrow keys | Pitch / roll (flying) |
| R / F | Yaw (flying) |
| Space / B | Fire launcher / brake (driving) |
| Ctrl+Z / Ctrl+Y | Undo / redo |
| C / V | Copy aimed body / paste it |
| Del | Delete aimed body |
| F5 / F9 | Save / load world |
| N | New world |
| H | Help |
| F3 | Diagnostics overlay |

## Building from source

Dependencies: CMake 3.20+, a C11 compiler (Clang on macOS), SDL2 2.30.x
and OpenGL. On macOS without any package manager, build SDL2 first
with the pinned script (it produces a static library):

```
ci/build-sdl2.sh /path/to/prefix        # downloads + builds SDL2 2.30.9
cmake -B build -DCMAKE_PREFIX_PATH=/path/to/prefix \
      -DCMAKE_OSX_ARCHITECTURES=x86_64
cmake --build build -j
ctest --test-dir build                  # acceptance/unit suite
./build/VoxelSandbox.app/Contents/MacOS/VoxelSandbox --selftest
```

The application binary also accepts `--selftest`, which runs the full
acceptance suite in-process and exits non-zero on any failure.

On Linux there is also an *interactive* smoke test, which is the
gate that covers what `--selftest` cannot: it launches the real app
under Xvfb, drives it with synthetic OS-level input (XTest), and
asserts on the app's heartbeat file that frames advance, the HUD and
help overlay are actually visible, keys dismiss/reopen help, W moves
the player, and a click captures the mouse. It runs in CI on every
push (the `smoke` job in `.github/workflows/build.yml`):

```
cmake --build build -j   # also builds tools/smoke_driver.c
xvfb-run -a -s "-screen 0 1280x800x24" ./build/smoke_driver \
  --app ./build/VoxelSandbox --data "$PWD/data" \
  --heartbeat /tmp/smoke-heartbeat.log
```

Setting `VXS_HEARTBEAT_FILE=<path>` for a normal run makes the app
write per-stage frame markers and per-frame state (player position,
UI state, HUD pixel probe) to that file — useful for diagnosing a
stall, which will leave the dying frame's stage as the last line.

## Architecture

- `src/core` — game state, math, diagnostics. `src/materials` — the
  material database and reaction table, loaded from `data/` at
  runtime (edit the text files to change the world). `src/world` —
  sparse chunked voxel world + raycasts. `src/physics` — rigid-body
  voxel assemblies, collision (sequential impulses with accumulated
  clamping), material stress damage, fracture, debris, projectiles.
  `src/simulation` — temperature field, phase changes, burning,
  data-driven reactions, cellular fluids/gases/powders, corrosion.
  `src/vehicles` — functional components (seat, wheel, motor,
  thruster, wing, control surface, battery, launcher, sensor) acting
  on bodies through the same physics. `src/construction` — edit
  operations with undo/redo, blueprints. `src/save` — versioned,
  checksummed world saves. `src/render`, `src/ui`, `src/platform` —
  OpenGL renderer, HUD/menus, SDL shell.
- One simulation: components, damage, heat and chemistry all read and
  write the same state. A thruster's thrust drops because its
  temperature rose and its condition fell — state, not a script.
- Tests: `tests/test_main.c` maps each test to the acceptance
  criteria it covers; CI builds and runs them on every push, builds
  the x86-64 app, verifies its architecture with `lipo`, and runs the
  suite under Rosetta 2 when the runner provides it.

See `docs/ARCHITECTURE.md` for the design and the milestone plan,
`docs/DEPENDENCIES.md` for dependency and license notes, and
`PROGRESS.md` for the honest per-milestone status ledger, including
every simplification and what is not implemented.

## Limitations (v1.0)

- No dynamic shadow maps; lighting is directional shading + ambient
  occlusion.
- One power network per body; fluids inside bodies are cargo mass,
  not simulated sloshing.
- Thermal conduction is time-scaled (x40) so cause and effect are
  visible in play; pressure is radial impulses from energy releases,
  not a full pressure solver.
- The player does not collide with moving bodies (walk on static
  terrain; fly or drive to interact with machines).
- The sensor component measures body speed internally; it is not
  wired to displays or logic in v1.0.
- No audio in v1.0.
- The app is unsigned (see Running, above).

## License

The game's own code and data are all rights reserved: you may view
the source, but you may not use, copy or redistribute it without
written permission. Third-party dependencies keep their own licenses
(see `docs/DEPENDENCIES.md`); SDL2 is zlib-licensed.
