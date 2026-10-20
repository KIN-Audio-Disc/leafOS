# tools — host-only generation and measurement

Never linked into firmware. `README.md` rule 5.

## genops — the single source of the op surface

The op table is the generation spine of the whole project. One table produces:

| Output | Consumer |
|---|---|
| the primitive header | `leafos::core`, `leafos::vfx`, apps |
| the wasm import surface | the sketch SDK |
| the KDP v2 encoder/decoder | `platform/` transport |
| host bindings | browser, desktop, iOS |
| the ABI tables printed into docs | humans |

**Regeneration is a gate.** CI regenerates and fails if the committed artefacts
differ, so a table edit that was not propagated is a red build rather than a
silent divergence. This is the mechanism that makes the class of bug we kept
finding — header says one thing, wire does another, one host disagrees with the
other — impossible rather than merely discouraged.

The table lives with the library that defines the ops (`gyrfalcon/`); this tool
is the runner, so the dependency points at the source of truth, not away from it.

## golden — capture and compare

- Capture frames from the software reference and from each backend (NemaP,
  browser/wasm, desktop).
- A backend is **admitted for an op only when its fixture matches the software
  reference byte for byte**. No tolerance windows: a tolerance is a drift you
  have agreed not to notice.
- Goldens are regenerated only by a deliberate, reviewed change.

## cost — the report

Emits the cost surface for a scene set: dirty lines, panel bytes, ops, touched
pixels, estimated cycles, audio margin, relative power. Used to answer "what did
this cost" honestly, and to keep `power_est` labelled *relative* until real
coefficients exist.

## Rules

1. Host-only. `kin_enforce_splits()` fails the configure if a library links this.
2. Deterministic output: the same table produces byte-identical artefacts, so the
   regeneration gate means something.
3. No network access at build time.
