#!/bin/sh
# Build the pinned SDL2 as a static library for a single macOS architecture.
# Usage: build-sdl2.sh <arch> <install-prefix>
# The result is cached by the CI workflow, keyed on this script's contents.
set -eu
ARCH="$1"
PREFIX="$2"
SDL_VERSION="2.30.9"
TARBALL="SDL2-${SDL_VERSION}.tar.gz"
URL="https://github.com/libsdl-org/SDL/releases/download/release-${SDL_VERSION}/${TARBALL}"

if [ -f "${PREFIX}/lib/libSDL2.a" ]; then
  echo "SDL2 ${SDL_VERSION} (${ARCH}) already built at ${PREFIX}"
  exit 0
fi

WORK="$(mktemp -d)"
cd "${WORK}"
echo "Downloading ${URL}"
curl -fL -o "${TARBALL}" "${URL}"
tar xzf "${TARBALL}"
cd "SDL2-${SDL_VERSION}"
cmake -S . -B build \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES="${ARCH}" \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0 \
  -DCMAKE_INSTALL_PREFIX="${PREFIX}" \
  -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_TEST=OFF
cmake --build build -j 4
cmake --install build
echo "Installed SDL2 ${SDL_VERSION} (${ARCH}) to ${PREFIX}"
ls -la "${PREFIX}/lib"
