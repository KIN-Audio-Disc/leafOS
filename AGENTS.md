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

`src/*.c`, `include/leafos/*.h` and several `docs/` cite this section by number.
All of the following is what that citation means:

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
  live in `platform/` or in a port, behind an interface — never linked into
  `src/`.

## 3. Single writer, and the pin is one-way

`third_party/kin-engines` is a submodule pinned at a released tag, and CMake
refuses to configure without it. **Never edit inside the submodule**: change
`kin-engines`, release it, bump the pin here. The dependency never runs the
other way — the engines do not reference leafos.

`dist/leafos-core.pin.json` is written by `scripts/publish-pin.mjs` and derived
from the artefact bytes and the runners. Hand-editing it fabricates a contract.

## 4. Git

Agents never `git commit`, `git push`, or mutate git state — no branch, stash,
checkout, restore, reset or clean. The human session integrates. Stage explicit
paths only; `git add -A` and `commit -a` are blocked by the guard.

## 5. Evidence: cite it, or mark it OPEN

A claim that is not reproduced by a command in this repository is `OPEN`, not
done. "It looks right", "should be fine" and "the docs say" are not evidence.
Where a number is measured, name the command that measured it. Where it is
estimated, use the word `ESTIMATE` in the sentence that contains it.

## 6. A material fork belongs to the owner

Scope, risk, two defensible strategies — raise it with the `ask` tool, with the
options and their costs. Do not resolve a fork in prose, and do not take the
cheaper option silently.

## 7. The gate

```bash
npm test                                  # 36 host gates: golden, parity, determinism, budget, ABI, text
cmake -S . -B build && cmake --build build -j
ctest --test-dir build                    # 46 C tests
node scripts/build-leafos-wasm.mjs        # dist/leafos-core.wasm + its sha256
```

The wasm artefact must stay freestanding with **zero imports**: it is dropped
into a WAMR host that supplies nothing. A new import is a design change, not a
build fix.
