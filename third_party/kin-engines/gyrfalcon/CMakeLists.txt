# gyrfalcon — Gyrfalcon: the freestanding 1-bit rasteriser.
#
# One CMake root => one compile_commands.json (S1_PLAN §2 D-a). The native build
# needs only cmake + clang; the wasm32 build is a separate configuration using
# cmake/wasm32-toolchain.cmake (defined in S1, exercised in S3).
cmake_minimum_required(VERSION 3.20)

# Prefer clang when present (on macOS `cc` already is clang). A toolchain file
# sets CMAKE_C_COMPILER before this point, so the wasm path is untouched.
if(NOT DEFINED CMAKE_C_COMPILER)
  find_program(LEAFOS_CLANG clang)
  if(LEAFOS_CLANG)
    set(CMAKE_C_COMPILER "${LEAFOS_CLANG}" CACHE FILEPATH "C compiler" FORCE)
  endif()
endif()

project(leafos_gfx C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(LEAFOS_GFX_WASM "Select the wasm32 target (configure with the committed toolchain file)" OFF)

# Freestanding, no float (D2 guarded by -Werror=float-conversion), warnings are
# errors (S1_PLAN §5).
add_compile_options(-Wall -Wextra -Werror -ffreestanding -fno-builtin -Werror=float-conversion)

set(LEAFOS_GFX_SOURCES
  src/canvas.c
  src/color.c
  src/color_dither.c
  src/paint.c
  src/line.c
  src/rect.c
  src/disc.c
  src/ring.c
  src/bitmap.c
  src/font_6x8.c
  src/text.c
  src/hash.c
  src/support.c
)

add_library(leafos_gfx STATIC ${LEAFOS_GFX_SOURCES})
target_include_directories(leafos_gfx PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")

# Native golden-frame runner (the thing tests/gyrfalcon.test.mjs drives).
# Skipped under the wasm32 configuration: the wasm toolchain sets global
# -nostdlib with no sysroot, so hosted executables cannot compile/link there.
if(NOT LEAFOS_GFX_WASM)
  add_executable(leafos-gfx-tests tests/test_main.c tests/scenes.c)
  target_include_directories(leafos-gfx-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
  target_link_libraries(leafos-gfx-tests PRIVATE leafos_gfx)

  # PNG / ANSI dumper so a frame is lookable (mono + S1b colour scenes).
  add_executable(kin-emu tools/kin-emu/main.c tools/kin-emu/dump.c tests/scenes.c tests/scenes_color.c)
  target_include_directories(kin-emu PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/kin-emu"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests"
  )
  target_link_libraries(kin-emu PRIVATE leafos_gfx)

  # S1b colour golden-frame runner (raw RGB222 FNV-1a + two-buffer determinism).
  add_executable(leafos-gfx-tests-color tests/test_color.c tests/scenes_color.c)
  target_include_directories(leafos-gfx-tests-color PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
  target_link_libraries(leafos-gfx-tests-color PRIVATE leafos_gfx)
endif()

enable_testing()
if(NOT LEAFOS_GFX_WASM)
  add_test(NAME golden-frames COMMAND leafos-gfx-tests)
  add_test(NAME golden-frames-color COMMAND leafos-gfx-tests-color)
endif()

if(LEAFOS_GFX_WASM)
  message(STATUS "LEAFOS_GFX_WASM=ON — configure with -DCMAKE_TOOLCHAIN_FILE=cmake/wasm32-toolchain.cmake")
endif()

# S3 wasm objects (LEAFOS S3): the same sources compiled under the wasm32
# toolchain's -nostdlib flags. OBJECT, not STATIC — this toolchain's
# llvm-ar cannot index wasm objects, so the final --no-entry module link
# (owned by the leafos root, which adds the bridge + entry points)
# consumes objects directly. Hosted tests/emu above stay behind
# if(NOT LEAFOS_GFX_WASM) and never build under wasm.
if(LEAFOS_GFX_WASM)
  add_library(leafos_gfx_wasm OBJECT ${LEAFOS_GFX_SOURCES})
  target_include_directories(leafos_gfx_wasm PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
endif()
