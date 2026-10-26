# RADIAL_OS — the shape of the OS

Status: **contract.** Decided by the owner: both the input and the display are
circles, so the OS is polar. There is no rectangle anywhere in this product.

This document is the shape. It is deliberately short: it fixes what every later
screen inherits, and nothing here is a mock-up.

## 1. Two circles, one coordinate system

- **Input** is a clickwheel: a 4-fang capacitive slider reporting one *absolute*
  angle, 0..`Slider Resolution`, with on-chip tap/swipe/flick. One dimension.
- **Display** is a round 240×240 panel behind a circular aperture (r ≈ 120, a
  measured 45,223 px of visible area — see `docs/DISPLAY.md`).

Both are angular, so the OS is described in polar terms end to end:

| quantity | domain |
|---|---|
| angle | BAM16, 65536 per turn, **y-down** (`0 = +x`, `16384 = +y`) |
| radius | integer pixels from the centre |
| pen/position | Q16.16 where sub-pixel matters (text, damping) |
| time | ticks at the core's fixed 60 Hz |

`gfx_bam_sin_q15` is the **single** trigonometric authority (polar, the CD face,
`c_ring` and text rotation all walk it). There is no second table, no float, no
degrees.

## 2. The polar grid

Layout is two orthogonal families, which is what a rectangular grid is for
rectangles:

- **radial bands** — concentric regions: hub, item ring, bezel, rim.
- **angular sectors** — an item's slice, `LK_TURN / count` wide, at a known
  offset.

Every element is placed by `(band, sector)`. A "column" is an angle. A "row" is
a radius. Nothing needs a bounding box, so nothing needs a rectangle.

**CORRECTION (found while implementing, recorded rather than quietly fixed).**
This section used to say "the renderer's only curved verb is `c_arc` with
`t == r` for a filled pie sector". That is true of the *picture* and false of
this contract's own tiling gate, and `gyrfalcon/src/prims_ring.c` is the
measurement:

- `c_arc` samples **spokes** every `LK_TURN/(8r)` (78 BAM at r = 104) and walks
  `t` pixels inward per spoke. At r = 104 neighbours are 0.79 px apart; at
  rr = 3 they are 0.02 px apart, so ~40 consecutive spokes land on the same
  pixel near the centre. At alpha < 255 that pixel is composited ~40 times.
- `c_arc` always emits the far endpoint so a sweep "lands exactly on ang1".
  n sectors of `LK_TURN/n` means sector k's far endpoint IS sector k+1's start
  spoke: the boundary pixels are painted twice, and sector 0/sector n−1 do it
  again at angle 0.

Both behaviours are correct for an arc STROKE and both violate §8's "exactly
once at alpha 255". So the item band is a **scanline with an exact integer
angular ownership test** (`src/radial.c`), one `c_point` per pixel: n−1 boundary
rays at `edge + k*spacing`, and `owner(p) = |{k : rel(b_k) <= rel(p)}|`, which is
the number of boundaries at or before the pixel's direction in the linear frame
whose origin is the ring's leading edge. The boundaries are strictly increasing,
so a binary search is exact (4 comparisons at the 16-item ceiling). `c_arc` is
still the verb for the bezel's outline; it is not the verb for a pie fill.

Consequence to respect rather than fight: **text is not horizontal**. A label in
a sector is rotated to its sector's bisector, which is why the text engine
carries an angle per glyph run and why tracking exists at all.

## 3. The composition

Four bands, drawn in this order (`GYRFALCON` z-order is call order):

1. **Hub** (r ≲ 46): current context — now playing title/artist, or the focused
   item's detail. The only band allowed two lines.
2. **Item ring** (r ≈ 46..104): the pie menu. `n` sectors, one selected, each
   with its label. This is the primary navigation surface.
3. **Bezel** (r ≈ 104..118): the index/position ring — a tick per item, the
   selected tick extended, and the contextual large glyph during fast travel.
4. **Rim**: the aperture edge. Nothing is drawn on it; it is the frame.

The pie menu is the main way the OS is shaped: **there are no screens that are
not sectors.** "Going to a screen" means the ring rotates and the item set
rebuilds.

## 4. Navigation model

- **n items, a window, a seam.** The ring is a circular list; the model is
  `nautilus/nt_polar_i` (BAM16, integer: window, wrap on the seam, damped
  render angle, snap-exact settle). The consumer does not get its own copy —
  that is why the model was lifted into `nautilus` in the first place.
- **Turning moves selection.** One detent is one item at any speed
  (`nt_wheel` → `nt_polar_i`). Fast travel is not a different gesture; it is the
  same gesture with velocity staging (`nautilus/docs/NT_SCROLL.md`).
- **Tap = activate** the selected item. **Long-press = out one level.** There is
  no "back" affordance in a circle; turning is lossless, so going back is
  turning back, and long-press is the escape from a dead end.
- **Fast travel collapses the ring.** Past the index stage the item labels are
  replaced by one large glyph: the initial of the range being crossed. This is
  the contextual UI shift, and the model reports the range — the renderer picks
  the glyph. **Wired (see §11):** `lk_radial_wheel_scroll()` mirrors
  `nt_scroll_fast()` into `lk_radial_set_index_mode()` and derives the glyph
  from the ring's own labels, uppercased.

## 5. Ownership

| concern | owner |
|---|---|
| detent quantisation, reversal hysteresis, velocity | `nautilus/nt_wheel` |
| the *conversion* velocity ↔ permille of a revolution (needs `period`) | `leafos` / the platform that reads the sensor config |
| velocity → gear, exponential gain, index mode, click cadence | `nautilus/nt_scroll` |
| window/seam/damped angle/settle | `nautilus/nt_polar_i` |
| glyph runs, tracking, alignment | `leafos/text.c` |
| coverage, sectors, rings, compositing, quantise | `gyrfalcon` |
| what an item *is*, what tap does, click volume | `leafos` / platform |
| which glyph index mode shows (the initial of a label) | `leafos/radial.c` — `nt_scroll` reports distance, never a character |

## 6. Budget (measured, not estimated)

- 60 Hz frame, 33.3 ms.
- `c_arc` sector: dominated by area; 12 sectors ≈ one full disc pass.
- `c_disc` r=62: 3.0 µs. `c_ring`: radial stack, cheap at these radii.
- Text: 1.3 µs per 16×16 glyph cell via `c_blit_a8`; a 12-item ring with short
  labels ≈ 60 glyphs ≈ 80 µs of compositing.
- Full frame quantise: 63–88 µs.
So the skeleton must be **dirty-line aware**: a selection change repaints the
ring band, not the hub, and the aperture means the corners are never touched.

## 7. What the skeleton is not

- No inertia. The original device was direct; a flick does not coast.
- No scrolling list. A sector that scrolls is a pie with a moving window, and
  that is `nt_scroll`'s job once a ring has more items than visible sectors.
- No rectangles, no cards, no dialogs. A modal is a band, not a box.
- No float. No heap. No RNG. Frame content is a pure function of state.

## 8. Gates

The skeleton is only a skeleton if the shape is provable:

- `radial-sectors-tile` — `n` sectors of `LK_TURN/n` cover the ring exactly:
  every pixel in the item band is painted by exactly one sector at alpha 255,
  and no pixel is painted twice. (Tiling is the discrete version of "the angles
  add up", and it is the one property a pie menu must have.)
- `radial-selection-moves` — turning one detent moves the selected sector by
  exactly one, at every count from 3 to 16, and never leaves the ring.
- `radial-seam` — crossing 0 in both directions selects the adjacent item, with
  no skipped or repeated item across the wrap.
- `radial-labels-rotated` — a sector's label runs are rotated to its bisector
  and stay inside the band; no run leaves the aperture.
- `radial-frame-determinism` — the same state sequence produces a byte-identical
  frame; wasm and native agree on the frame hash (not just the run array).
- `radial-budget` — a selection change repaints only the bands it must
  (dirty-line count asserted), and a full recomposition stays inside the frame
  budget with the measured numbers printed.
- `radial-scroll-slow-exact` — at a slow speed N detents move exactly N items,
  per push and in total, at ring counts 3/8/12/16. The invariant the whole
  staged path must not break.
- `radial-scroll-accelerates` — a faster spin moves strictly more items per
  detent and the ratio grows with the gear, with items-per-8-detents printed at
  every gear.
- `radial-scroll-index-trigger` — a fling on a long list collapses the ring and
  the glyph tracks the range it crosses; a slow turn never collapses; a short
  list never collapses even at top speed; digits, punctuation and Latin-1
  initials are derived without crashing.
- `radial-scroll-index-dwell` — a single slow sample does not exit index mode,
  and exiting takes at least the model's dwell (measured, printed).
- `radial-scroll-inert` — `period == 0` makes the whole staged path inert (no
  motion, no division by zero) under ASan+UBSan.
- `radial-scroll-budget` — a ring-only repaint during a fling leaves every hub
  pixel byte-identical, index mode makes the ring band cheaper, and the frame
  stays inside budget with the numbers printed.

Implemented as `tests/test_radial.c` (six `--gate` entries, one CTest row each)
plus the wasm half of `radial-frame-determinism` in
`tests/leafos-radial.test.mjs`. Two notes on what the gates forced:

- **Dirty LINES cannot prove "the ring band, not the hub"** on a round panel:
  the item+bezel band spans 237 of the 240 rows, because a disc's rows are
  almost all of them. `radial-budget` therefore asserts BOTH the line count
  (237 vs 240) and that every hub pixel is byte-identical after a turn — the
  pixel comparison is the real claim, the line count is the transfer number.
- **`radial-labels-rotated` checks the band, not the wedge.** A label that
  spills into its neighbour's wedge is measured and printed ("label_spill") but
  is not a failure: at n = 16 the chord at the mid radius is 29 px and the
  widest label is 29 px, so the ring is at its limit there and a wedge test
  would fail for a legitimate reason. The gate that must not move is "inside
  the aperture and inside the item band".

## 9. Open

- **Sector count per ring.** 6, 8, 12? A 12-item ring with 96 detents is 8
  detents per item, which is comfortable; 16 items is 6, still fine; 20 is 4.8
  and the labels stop fitting. Not decided.
- **Label orientation.** Tangent (text curves around the ring) vs radial (text
  points outward) vs upright-with-rotated-baseline. Radial is easier and reads
  well at 8 sectors; tangent is what makes a pie menu feel like a wheel. This
  is the single biggest visual decision and it is not made.
- **Depth.** Whether a ring can contain a ring (nested pie), or whether depth is
  always a rotation to a new ring. Nested pies get unreadable fast; rotation is
  cheap and lossless.
- **The hub's authority.** Whether the hub always shows detail, or only when a
  sector is focused. Affects the dirty-line budget, not the shape.
- **Antialiasing.** Sectors are hard-edged today (`c_arc` has no edge coverage;
  the scanline fill in `src/radial.c` is hard-edged per pixel too, and it is
  2x2 supersampling away from being able to say otherwise). A pie menu is *all*
  edges, so this is the strongest argument yet for the AA decision — but the
  algorithm is the same whichever door AA enters by. **Still open.**

Two of the items above are now decided and moved to §10: label orientation and
"sector count per ring" (the ring's count is a runtime input 3..16, and the
*default* is 8). Depth, the hub's authority and antialiasing stay open.

## 10. Decided while implementing the skeleton (2026-10-26)

Every number below was chosen here because §1–§8 did not fix it, and each one is
implemented in `src/radial.c` + gated in `tests/test_radial.c`.

**Bands are r² thresholds, and they partition.** `hub: r² <= 46²`,
`item: 46² < r² <= 104²`, `bezel: 104² < r² <= 118²`, rim: `118² < r² <= 120²`
untouched. Squared comparisons, so no square root anywhere and no pixel is in
two bands — the same lattice rule `c_disc` uses (`dx² + dy² <= r²` on pixel
centres), which is why the hub's outermost pixel and the ring's innermost one
are the same pixel's two sides of one inequality.

**The reading slot is the top of the panel** (`LK_RADIAL_SLOT_BAM = 49152`,
i.e. −16384 in the y-down frame). §3 does not name one; a wheel read by a thumb
is read at 12 o'clock, and the retired HOME arc parked its reading slot there
too. Substituting the model's own parked target cancels the sel term exactly:

```
edge(sel) = SLOT - (sel + ½)s + (phi - park(sel)) = SLOT + phi - 3s/2
bisector(i) = edge + i·s + s/2
```

so the ring's rotation is the model's `phi` alone: a detent does not jump the
picture, `phi` damps one sector onto the new park, and the selected sector's
bisector is exactly the slot when settled. **One detent is one item at any
speed** because a detent pushes ONE `spacing` through `nt_polar_i_push` — a
step in the GRID, not in the finger's BAM travel. (Pushing raw wheel steps,
12 steps = 8184 BAM per click, moves 1.5 sectors at n = 12 and 2 at n = 16; that
is the mutation `radial-selection-moves` was written to catch.)

**Label orientation: TANGENT, with a half-turn flip in the lower half.** §9 left
this open; measured with `tools/radialpreview` at 3/6/8/12/16 sectors × em
10/12/16, TANGENT is the orientation that fits at every count where RADIAL does
and keeps every label the same distance from the edge (RADIAL leaves the text
hugging the bezel: measured band radii r 72..101 against TANGENT's 68..84 in a
band of 46..104). Concretely: the run is perpendicular to the radius
(`bisector + ¼ turn`), centred on the bisector's mid-radius point (75), with the
baseline shifted so the cap band straddles that point (`cap = 92/256 em`).

**The bug that decision found, and the rule it forced.** A plain tangential run
draws every label from 3 o'clock round to 9 o'clock MIRRORED — the first render
of the sheet was half upside-down ("ǝlq", "oıpɐɹ"). The fix is the one every
radial menu uses: flip the run by half a turn when its reading direction points
leftwards. The predicate is on the ANGLE, not on a rounded cosine —
`cos < 0 ⟺ ang ∈ (16384, 49152)` — so it is exact and the gate can apply the
same comparison (a lerped cosine can disagree with a raw one within a hair of
90°; an angle comparison cannot). The anchor does not move; only the direction
the baseline runs. RADIAL mode pays one extra consequence: its pen is the
OUTER end of the run, so it is right-aligned when upright and left-aligned when
flipped (the ink occupies the same radial span either way).

**Sector count for the preview: 3, 6, 8, 12, 16 at em 10/12/16**, and the
skeleton's default ring is **8**. The measurement (`radialpreview`, real face,
Arial at bake 32), chord = `2·75·sin(π/n)` and the widest label measured in
pixels:

| n | chord @ r75 | widest label @ em 12 | em 16 | verdict |
|---|---|---|---|---|
| 3 | 129 px | 18 px | 24 px | lots of room; labels look lost |
| 6 | 74 px | 18 px | 25 px | comfortable |
| 8 | 57 px | 27 px | 35 px | comfortable at both |
| 12 | 36 px | 27 px | 36 px | em 12 fine, em 16 exactly touches |
| 16 | 29 px | 29 px | — (em 10: 25 px) | em 12 touches: 2 px spill measured |

So: labels fit at em 12 up to n = 15, and at n = 16 they are exactly at the
chord and start to intrude on their neighbours (measured: 2 px of ink in a
neighbour's wedge). The honest recommendation is **n ≤ 12 for labelled rings at
em 12**, and n = 16 only at em ≤ 10 or in index mode. Nothing is auto-shrunk:
the renderer draws what it is asked for and the preview prints the measurement.

**Selection styling: fill, fixed.** The selected sector is filled with the fixed
selection orange `#FF5E00` at full alpha (not a token, so a theme edit cannot
move the selection — the rule `layers.c` states) and its label is drawn in
palette slot 1 (`bg`, near-black) for contrast. Unselected sectors alternate two
tints of the ACCENT token over the background (20% / 52%): a ring of identical
sectors reads as one blob at 64 colours, and the first attempt (26% / 44%)
quantised to the SAME RGB222 code, so the alternation was invisible — measured,
then widened. The bezel's selected tick is extended (r 106..117 against
106..111) and also orange.

**Index mode is an input, and the trigger is `nt_scroll`'s — now WIRED (§11).**
`lk_radial_set_index_mode(r, glyph_or_index)`: `>= 0` shows the FIRST GLYPH of
`labels[i]` (uppercased, §11) at em 56 centred on the hub with the ring's labels
suppressed, `< 0` restores them. When this section was written the trigger was a
follow-up because `nautilus/nt_scroll` was not in the pin; it is in the pin now
(nautilus 0.5.0) and `lk_radial_wheel_scroll()` is the single call site that
reads it. There is still no local velocity model anywhere in this tree.

**The hub shows the selected item's label** (one line, em capped at 14) when
labels are on, and the index glyph when index mode is on. That makes a turn
dirty the hub in principle, which is why the budget gate's "a turn repaints the
ring" is expressed as an explicit band mask the caller passes
(`LK_RADIAL_BAND_*`): the skeleton's turn passes ITEM|BEZEL, and the hub only
repaints when the thing it shows changes. Whether the hub should chase the
selection at all is §9's "hub's authority" and **stays open**.

**The state is caller-owned, and `sizeof(lk_core)` did not move.** The context
(`lk_radial_t`, 56 B: the 32 B `nt_polar_i_t` word overlay + label pointers +
em/mode/arm/index) lives with the caller, exactly as the model's own header
documents. `lk_core` is inside the PUBLISHED wasm module: a new field would move
`dist/leafos-core.wasm`'s bytes (its sha256 is the website's pin) for a renderer
nothing calls yet. So the skeleton costs the arena 0 B, and its wasm parity half
runs in a separate, unpublished `leafos-radial.wasm`.

**Still true after the collapse was wired, with one deliberate exception.** The
context above is unchanged: `lk_radial_t` still costs the arena 0 B and still
lives with the caller. What DID grow is `lk_core`, by 48 B, for the `nt_scroll`
context the wheel path now owns (see the next section) — so
`dist/leafos-core.wasm` moved and the pin must be re-cut by the owner. The
renderer is still not called from `lk_draw`; the growth is the *model's* arena
cost, not the renderer's.

## 11. Decided while wiring the collapse (2026-10-26, second pass)

Every number and every rule below is implemented in `src/wheel.c` +
`src/radial.c` and gated by `radial-scroll-*` in `tests/test_radial.c`.

**The trigger is `nt_scroll`, and it is the ONLY trigger.** §4 wanted fast travel
to collapse the ring and §5 gave the policy to `nautilus/nt_scroll`; that model is
now in the pin (nautilus 0.5.0) and this is the wiring. One call site:
`lk_radial_wheel_scroll(c, r, remaining_items, dt_ticks)` →

1. `lk_wheel_scroll()` (src/wheel.c) drains the wheel's detent edges, converts
   the wheel velocity and pushes the model, returning **items**;
2. those items go through `nt_polar_i` as one push of `items × spacing_bam`
   (the model's own grid unit — §4's "one detent is one item" is preserved by
   construction, because at gear 0 `out == steps`);
3. `nt_scroll_fast()` drives `lk_radial_set_index_mode()`. There is no second
   velocity test anywhere in this tree, which is the point of §5.

**The velocity conversion, and why it is the easy bug.** `nt_scroll` is specified
in *permille of a revolution per tick*; `nt_wheel_velocity()` returns *slider
position units per tick*, a hardware-scaled number. So
`vel_pm = velocity * 1000 / period`, with `period` = the IQS7222A's Slider
Resolution, and the product done in `int64` (two int32s, not assumed to fit
int32). Passing slider units would look almost right and be a different feel on
every panel — a ladder rung (8 permille) is 33 slider units at period 4080 and 2
at period 240. `period == 0` (UNCONFIGURED) makes the whole path inert: no push,
no division, no motion. Divisor is 1 detent per item, so a slow turn is exact
rather than merely close (no carry to lose).

**The glyph is derived, uppercased, and non-letters are first-class.**
`lk_radial_initial()` takes the first UTF-8 scalar of `labels[item]` — the ring's
OWN label, never a hard-coded alphabet — and uppercases ASCII a..z and the
Latin-1 supplement's lowercase letters with the range rule (subtract 0x20).
Everything else passes through: a ring labelled "01", "#tags" collapses to `0`
and `#`, not to a substitute letter and not to a crash. The earlier render showed
a lowercase "r" filling the hub, which reads as a bug; that is fixed at the
source (the derivation), not at the draw site.

**Which item's initial.** The *leading* item of the range the push crossed — the
model's post-push selection. A range is read at its end, and the dwell (below) is
what makes the end stable enough to read. A ring that cannot derive an initial
does not collapse at all: a blank hub is worse than the ring it replaced.

**Cadence authority: the model, not the page.** `nt_scroll_click_ticks()` /
`_gap_pm()` are read out through `lk_wheel_scroll_click_ticks()` /
`_gap_pm()` and are REPORTED, never played (decision 17 — leafos reports, it
never plays). Measured ladder (printed by `radial-scroll-accelerates`):
gears 0..5 → `click_ticks` 32, 16, 8, 4, 2, 2 and `gap_pm` 1000, 500, 250, 125,
62, 62, i.e. `max(2, 32 >> stage)` with the clamp binding from gear 4. The `/kin`
web page derives its own cadence client-side in a separate repo; that copy is
**not authoritative** — a cadence that does not shorten with the gain sounds
broken, and only the side that knows the gear can guarantee it. It is not wrong
today, it is a second derivation of one number, and the day the ladder is
retuned the page will disagree with the device. The page should read
`click_ticks`/`gap_pm` from the module and keep its own value only as a fallback
for hosts that never configure a wheel.

**What index mode does NOT buy, measured rather than assumed.** At top gear the
model moves `gain = 32` items per detent, so on a 96-detent wheel (~12 detents a
tick) the glyph changes every frame and the hub is repainted every frame. The
collapse is a saving on the *item band* (12 labels suppressed: 8.6 ms → 6.2 ms in
the host-debug/ASan build, i.e. −28%), not a promise that the hub is static. The
budget gate therefore asserts the honest form: a tick whose mask excludes the
hub leaves every hub pixel byte-identical, and the hub is redrawn only when the
letter changes. Constraining the redraw further would need a slower wheel or a
bigger alphabet, and that is a feel decision for §9, not a renderer one.

**Still open.** (1) Every `nt_scroll` threshold, the 12-push dwell and the
32-item index floor are PROVISIONAL and unmeasured (NT_SCROLL.md §8) — the
defaults must not be quoted as tuned. (2) `remaining_items` is the CALLER's
belief about how much list is behind the ring; today the only list a ring has is
its own ≤ 16 items, which is below the model's index floor of 32, so a ring with
no catalogue behind it can NEVER collapse. That is a real hole and it is why the
trigger takes `remaining_items` as an argument: a moving window over a longer
list (§7's "no scrolling list") is the thing that makes the collapse reachable
in production. (3) Whether the collapse should also suppress the bezel, and
whether the glyph should be one letter or a letter plus a count, are undecided.

