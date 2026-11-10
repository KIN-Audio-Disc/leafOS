# leafos — the enforceable rules

`leafos` is the deterministic OS core for the KIN device: tick, input, screens,
layers, the polar OS, the text engine, and the freestanding wasm artefact that
consumers pin.

**Section numbers are cited from source comments and from `docs/`.** Keep the
numbering stable, or update every citation in the same change — a rule that
points at the wrong section is worse than no rule.

## 1. Every library proves itself on the host before it touches hardware

The host runner and the wasm build are the proof surface. A change is not
"works on device" until the host gates pass, because the device is the least
observable target and the last one you get to debug.

## 2. The core is integer-only, deterministic and vendor-free

A `§2` citation from a source comment or a doc means all of the following:

- **Integer only.** No `float`, no `double`, no libm (`exp`, `log`, `sin`,
  `pow`), no heap allocation, no RNG. Trigonometry is `lk_bam_sincos` (Q16.16)
  and nothing else; every angle is BAM16.
- **Widen, never guess.** `long` is 32 bits on the ILP32 target, so a derived
  coordinate that fits a host does not fit the device. Widened coordinate paths
  use `int64_t`.
- **Deterministic by contract.** Two cores in one process must not share state:
  the wheel, the polar context and the scroll gear live in the core, never in a
  file-scope static. The same `(registry, input log, tick count)` produces a
  byte-identical frame, and the goldens are what says so.
- **Fixed tick.** The logical tick is fixed per build at 60 Hz
  (`docs/KERNEL.md`). A port never passes elapsed milliseconds into the core; a
  sketch that wants milliseconds derives them from the tick.
- **No vendor SDK code inside a library.** WAMR, NemaGFX, Cordio and friends
  live in a port or in the consuming firmware project, behind an interface —
  never linked into `src/`.

## 3. Single writer, and the pin is one-way

`third_party/kin-engines` is a submodule pinned at a **commit** — the latest
one whose gyrfalcon gate is green, never a branch tip and never picked for its
tag — and CMake refuses to configure without it. **Never edit inside the
submodule**: change `kin-engines`, make its gate green, then move the pin here
and quote the pinned SHA, the gate command and its measured result in the
commit message. The dependency never runs the other way — the engines do not
reference leafos.

`dist/leafos-core.pin.json` is written by `scripts/publish-pin.mjs` and derived
from the artefact bytes and the runners. Hand-editing it fabricates a contract.

`docs/kin-engines-op-surface.json` is the record of what the pin **claims**
(gyrfalcon's version string, the op-table version, the op count, the pinned SHA,
each with the `file:line` it came from); `tests/leafos-op-surface.test.mjs`
re-derives all four from `third_party/kin-engines` and the gate runs it, so a pin
move that does not re-state the record is a red gate — and it reads the submodule
only, never a kin-engines clone elsewhere.

## 4. Git

Commits and tags are the agent's: stage explicit paths, run the gate first, and
commit only what the gate covered. Publishing is the owner's — never `git push`,
force-push or delete a remote ref. The git guard in `KIN-AGENTS/extensions/git/`
blocks that half mechanically.

## 5. Evidence: cite it, or mark it OPEN

Stated once in `KIN-AGENTS/docs/ORCHESTRATOR.md` ("Verification, in order"). The
two markers this repo adds: `OPEN` for a claim nothing here reproduces,
`ESTIMATE` for a number nothing here measured.

## 6. A material fork belongs to the owner

See "Forks belong to the owner" in `KIN-AGENTS/docs/ORCHESTRATOR.md`.

## 7. The gate

```bash
npm test                                  # the host gates — `node --test tests/*.test.mjs`, which names its own totals
scripts/gate.sh                           # the C gate — configure, clean build, ctest, then the node suite (its own summary is where the design-golden skip count comes from; docs/SCREEN.md, 'The design-goldens switch'); its header says why never by hand
node scripts/build-leafos-wasm.mjs        # dist/leafos-core.wasm + its sha256
```

The wasm artefact must stay freestanding with **zero imports** —
`tests/leafos-radial.test.mjs` asserts it — because it is dropped into a WAMR
host that supplies nothing. A new import is a design change, not a build fix.
