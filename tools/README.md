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

## textpreview — look at the sampler

`tools/textpreview` draws one line through `lk_text_draw` into a 240x240 plane
and writes it as a P6 PPM (no image library: PPM is a header and raw bytes, the
same reason `atlas.rgb` exists). It reads the REAL artefact — a generated
`sepia_metrics.h` and its `atlas.rgb` — by parsing the header's rows, so a
re-bake needs no rebuild and the row format has a second reader.

```
textpreview --metrics <out>/sepia_metrics.h --atlas <out>/atlas.rgb \
            --text "NOW PLAYING" --x 20 --y 130 --em 24 --angle 0 \
            --color 0 --out /tmp/now.ppm
```

It prints the layout's run count, the runs DRAWN (a space or an off-panel run is
not a draw), a per-run line (pen **and its Q8 fraction**, glyph, cell rect, em,
angle, palette slot), how many plane bytes changed, the coverage statistics
(ink, edge, mass, weight per em square) and the FNV-1a of the plane — the same
hash form the gates print, so a picture and a number can be compared.

Three more modes, all dependency-free (PPM out; convert with anything):

```
                        ... --tracking 64 --word 32 --align 1 --flags 2
   --measure     the optical-weight table: em 16/24/32/48 with the size bias
                 ON and OFF (ink, edge population, mean coverage, weight)
   --sheet F.ppm one comparison sheet: em 16/24/32/48/64 rows of one string, the
                 tracking series 0/+64/+128 q8, centred and right-aligned rows,
                 and the same 45-degree line with and without tracking
```

`--tracking` / `--word` are in **1/256 em** (64 = a quarter em = 8 px at
em 32), `--align` is 0 left / 1 centre / 2 right, and `--flags` bit0 trims the
first glyph's left bearing while bit1 disables the optical weight bias. Each
`--sheet` row is drawn on a zeroed plane and cropped into a stacked PPM with a
grey separator, and one `SHEETROW` line per row carries its parameters, ink
count, mass, weight and the FNV-1a of the band — so a reviewer has a picture
AND a number for every row.

Host-only, not a test, not in the library: it exists so a human can see whether
text is blurry, clipped, hollow, wrong-facing or right, instead of trusting a
hash. Convert the PPM with anything; nothing here depends on the converter.

## radialpreview — look at the pie menu

`tools/radialpreview` renders the polar-OS skeleton (`src/radial.c`,
`docs/RADIAL_OS.md` §3) through the same real artefact `textpreview` reads, and
writes one PPM per frame plus a 5 x 3 contact sheet:

```
radialpreview --metrics out/book/sepia_metrics.h --atlas out/book/atlas.rgb               --out /tmp/radial      # /tmp/radial-sheet.ppm + /tmp/radial-*.ppm
```

The frames are the ones the contract asks to be seen: n = 3/6/8/12/16 at em 12,
the same ring at em 16 (where labels stop fitting), n = 16 at em 10, a RADIAL
label ring, a **rotated** ring (one detent + three damp ticks, so the grid is
caught between two parks), two **index-mode** frames, and a ring with a
different item selected.

Every frame prints, beside its picture:

| field | meaning |
|---|---|
| `hash` | FNV-1a of the packed 240x240 RGB222 frame (the gates' hash form) |
| `draw` | wall-clock milliseconds for that frame's band draws |
| `ink`, `r2` | inked pixels and the radius² range they occupy |
| `beyond_118` | ink past the bezel's radius (c_ring's documented 1 px rounding) |
| `aperture_out` | ink the 120 px aperture would clip — must be 0 |
| `label_spill` | label pixels standing in a NEIGHBOUR sector's wedge (collisions) |
| `widest_label`, `chord@75` | the fit, as two numbers the same units |

It is how the label-orientation decision in `RADIAL_OS.md` §10 was measured (and
how the upside-down-lower-half bug was found: the first sheet was half mirrored).

## Rules

1. Host-only. `kin_enforce_splits()` fails the configure if a library links this.
2. Deterministic output: the same table produces byte-identical artefacts, so the
   regeneration gate means something.
3. No network access at build time.
