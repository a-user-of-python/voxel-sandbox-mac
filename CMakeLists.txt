cmake_minimum_required(VERSION 3.20)
project(VoxelSandbox VERSION 1.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(VXS_BUILD_APP "Build the game application" ON)
option(VXS_BUILD_TESTS "Build the test suite" ON)

# ---- warnings (development hygiene, prompt section 16) -------------------
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
  add_compile_options(-Wall -Wextra -Wshadow -Wno-unused-parameter)
endif()

# ---- simulation core: no SDL / OpenGL dependency --------------------------
add_library(vxs_core STATIC
  src/core/vecmath.c
  src/core/diag.c
  src/core/game.c
  src/materials/materials.c
  src/materials/reactions.c
  src/world/world.c
  src/physics/physics.c
  src/simulation/sim.c
  src/vehicles/components.c
  src/construction/builder.c
  src/save/save.c
)
target_include_directories(vxs_core PUBLIC src)
if(NOT WIN32)
  target_link_libraries(vxs_core PUBLIC m)
endif()

# ---- game application ------------------------------------------------------
if(VXS_BUILD_APP)
  find_package(SDL2 REQUIRED CONFIG)
  if(TARGET SDL2::SDL2-static)
    set(VXS_SDL_TARGET SDL2::SDL2-static)
  elseif(TARGET SDL2::SDL2)
    set(VXS_SDL_TARGET SDL2::SDL2)
  else()
    message(FATAL_ERROR "SDL2 found but no SDL2::SDL2 target")
  endif()
  find_package(OpenGL REQUIRED)

  set(VXS_APP_SOURCES
    src/platform/main.c
    src/render/render.c
    src/render/text.c
    src/ui/ui.c
    # the acceptance suite, embedded for the app's --selftest mode
    tests/test_main.c
  )
  if(APPLE)
    add_executable(VoxelSandbox MACOSX_BUNDLE ${VXS_APP_SOURCES})
    set_target_properties(VoxelSandbox PROPERTIES
      OUTPUT_NAME "Voxel Sandbox"
      MACOSX_BUNDLE_INFO_PLIST ${CMAKE_SOURCE_DIR}/cmake/Info.plist.in
      MACOSX_BUNDLE_BUNDLE_NAME "Voxel Sandbox"
      MACOSX_BUNDLE_GUI_IDENTIFIER "com.user.voxelsandboxmac"
      MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
      MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}")
    # Ship the data files inside the bundle's Resources folder.
    set(VXS_DATA_FILES
      ${CMAKE_SOURCE_DIR}/data/materials.txt
      ${CMAKE_SOURCE_DIR}/data/reactions.txt
      ${CMAKE_SOURCE_DIR}/data/keybinds.txt)
    target_sources(VoxelSandbox PRIVATE ${VXS_DATA_FILES})
    set_source_files_properties(${VXS_DATA_FILES} PROPERTIES
      MACOSX_PACKAGE_LOCATION "Resources/data")
  else()
    add_executable(VoxelSandbox ${VXS_APP_SOURCES})
  endif()
  target_link_libraries(VoxelSandbox PRIVATE vxs_core ${VXS_SDL_TARGET} OpenGL::GL)
  target_include_directories(VoxelSandbox PRIVATE src)
  target_compile_definitions(VoxelSandbox PRIVATE VXS_EMBED_TESTS)
endif()

# ---- interactive smoke driver (X11/XTest; Linux CI gate) -------------------
# Drives the real app with synthetic OS-level input and asserts on the
# app's heartbeat. Not part of the macOS deliverable; see
# tools/smoke_driver.c and the "smoke" job in .github/workflows/build.yml.
if(NOT APPLE AND VXS_BUILD_APP)
  find_package(X11 QUIET)
  if(X11_FOUND AND TARGET X11::Xtst)
    add_executable(smoke_driver tools/smoke_driver.c)
    target_link_libraries(smoke_driver PRIVATE X11::X11 X11::Xtst m)
  endif()
endif()

# ---- tests -------------------------------------------------------------------
if(VXS_BUILD_TESTS)
  enable_testing()
  add_executable(vxs_tests tests/test_main.c)
  target_link_libraries(vxs_tests PRIVATE vxs_core)
  target_include_directories(vxs_tests PRIVATE src)
  add_test(NAME vxs_tests COMMAND vxs_tests)
  # tests load data/ relative to the source tree
  set_tests_properties(vxs_tests PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
endif()
