# wasm32-toolchain.cmake — raw clang --target=wasm32 -nostdlib (no emscripten).
# LEAFOS §6: no malloc in the core => a fixed-memory module with no allocator;
# emscripten links libc + allocator + JS glue, which is the wrong direction.
# S1 only DEFINES this file; the wasm build is S3 (decide size from measured
# output there).
#
# Usage (S3) — gyrfalcon root:
#   cmake -S packages/gyrfalcon -B packages/gyrfalcon/build-wasm \
#         -DCMAKE_TOOLCHAIN_FILE=cmake/wasm32-toolchain.cmake -DLEAFOS_GFX_WASM=ON \
#         -DCMAKE_C_COMPILER=/opt/homebrew/bin/wasm32-clang
# Usage (S3) — leafos root (pulls gyrfalcon in via add_subdirectory, read-only):
#   cmake -S packages/leafos -B packages/leafos/build-wasm \
#         -DCMAKE_TOOLCHAIN_FILE=../gyrfalcon/cmake/wasm32-toolchain.cmake \
#         -DLEAFOS_CORE_WASM=ON -DLEAFOS_GFX_WASM=ON \
#         -DCMAKE_C_COMPILER=/opt/homebrew/bin/wasm32-clang
#
# S3 compiler override (proven 2026-10-09, log:
# docs/archive/evidence-2026-10-09/leafos-s3-smoke.log): the default below
# stays raw `clang`, but Apple clang 17 answers `No available targets are
# compatible with triple "wasm32"`, so the S3 build MUST pass
# -DCMAKE_C_COMPILER=/opt/homebrew/bin/wasm32-clang (the
# emscripten-bundled clang 24, Target: wasm32). Flags are unchanged.

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR wasm32)

if(NOT CMAKE_C_COMPILER)
  set(CMAKE_C_COMPILER clang)
endif()
set(CMAKE_C_COMPILER_TARGET wasm32)

# -nostdlib means the try-compile link would fail; build a static library only.
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

set(CMAKE_C_FLAGS_INIT "-nostdlib -ffreestanding -fno-builtin -fvisibility=hidden -mbulk-memory")
