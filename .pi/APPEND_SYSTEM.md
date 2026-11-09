# leafos — session delta

You are in `~/Desktop/FIRMWARE/leafos`: the deterministic OS core for the KIN
device — tick, input, screens, layers, the polar OS, the text engine, and the
freestanding wasm artefact that consumers pin.

**Not here:** the rasteriser and the input/audio engines (`kin-engines`, a
pinned submodule), the platform driver and BLE (`AP510DL_TEMPLATE`), the store or
the browser emulator (`WEBSITE`). leafos pins the engines; the engines never
reference leafos.

**`AGENTS.md` is the enforceable rulebook** and wins on conflict — §2 in
particular, which every `src/*.c` header cites by number. The portable
orchestration argument is `KIN-AGENTS/docs/ORCHESTRATOR.md`; cited, never
restated here.

## Pointers (do not restate these)

- The shape of the OS — bands, sectors, the one wheel: `docs/RADIAL_OS.md`. Its
  §9 "Open" list is the live list of undecided things; read it before proposing
  a change to the polar model, and do not treat an open item as settled.
- The human-factors reasoning behind the shape: `docs/INTERACTION.md`.
- Core model, kernel, ABI: `docs/OS_MODEL.md`, `docs/KERNEL.md`, `docs/ABI.md`.
- The wire is the interface: `docs/ADR/0001-the-wire-is-the-interface.md`.
- Text and glyph runs: `docs/CATALOG.md` (code points, fold, size gates),
  `docs/GLYPH_RUN.md`.
- The pinned artefact and its manifest: `dist/leafos-core.pin.json`,
  `scripts/publish-pin.mjs`, `docs/LEAFOS_SDK.md`.

## The gate

`npm test` runs the host gates — 36 checks covering golden frames, native/wasm
parity, determinism, budget, ABI and the text rasteriser. The C side is
`cmake -S . -B build && cmake --build build -j` then `ctest --test-dir build`
(46 tests). `node scripts/build-leafos-wasm.mjs` rebuilds the artefact with a
pinned compiler.

Run the gate in the same turn as the edit that changed code. A green gate you
did not run is a rumour.

## Harness quirks

- CMake refuses to configure without `third_party/kin-engines` checked out
  (`git submodule update --init --recursive`, and it says so). That is setup,
  not a regression — do not "fix" it by vendoring the engines in.
- The wasm module is freestanding with zero imports, and the size ceiling is
  enforced by the consumer (`WASM_MODULE_MAX_BYTES` in the template's
  `src/wasm_engine.h`), not by a number written here.
- `runtime/` is contract-only: WAMR is vendor code and belongs in a port, never
  in `src/`.
- Agents never `git commit`, `git push`, or mutate git state. The human session
  integrates.
