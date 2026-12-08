# Dependencies and licenses

| Dependency | Version | License | How it is obtained |
|---|---|---|---|
| SDL2 | 2.30.9 (pinned) | zlib license | Built from the official release tarball by `ci/build-sdl2.sh` (CI caches the result, keyed on the script + version). On a dev machine, a system SDL2 (Homebrew, apt, distro) is used instead — see README. |
| OpenGL | system framework | — | Provided by macOS (OpenGL.framework) / the OS on Linux. No code is vendored. |
| C standard library / libm | system | — | — |

No other third-party code is used. The bitmap font in
`src/render/font8x8.h` was drawn for this project as raw pixel data.
Material property data in `data/materials.txt` are standard published
physical constants (density, melting/boiling points, hardness, etc.).
