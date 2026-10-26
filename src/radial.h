/* radial.h — the polar OS: four bands, n sectors, one wheel (docs/RADIAL_OS.md).
 *
 * WHAT THIS IS. The skeleton of the pie-menu renderer described by
 * docs/RADIAL_OS.md §3. Text, the wheel and the polar model already exist; this
 * is the first thing that puts them in the same picture:
 *
 *   1  HUB       r2 <= 46^2            one line of context (the focused label)
 *   2  ITEM RING 46^2 < r2 <= 104^2    n sectors, one selected, each labelled
 *   3  BEZEL    104^2 < r2 <= 118^2    a tick per item, the selected tick long,
 *                                      and the ONE-GLYPH index mode
 *   4  RIM      118^2 < r2 <= 120^2    nothing is drawn; the aperture edge
 *
 * The bands are r^2 THRESHOLDS, not overlapping fills, so every aperture pixel
 * belongs to exactly one band (r^2 <= 14400 is the aperture, the same
 * `lk_color_visible` predicate gyrfalcon gates every plot with).
 *
 * WHY THE STATE IS NOT IN lk_core. The context below is caller-owned, exactly
 * like nautilus's `nt_polar_i_t` (see that header's "STORAGE" note) and for the
 * same reason: the model already documents that a consumer holds it as words in
 * memory it owns. lk_core is inside the PUBLISHED wasm module and inside the
 * pinned arena budget (`sizeof(lk_core)` appears as an immediate in
 * `lk_init`), so growing it would change the bytes of dist/leafos-core.wasm,
 * whose sha256 the website pins. Adding a field for a UI that is not wired into
 * `lk_draw` yet would make a pin decision in a skeleton commit. So: no growth,
 * no re-pin, and `radial-frame-determinism` runs the same draw in a SECOND wasm
 * module (leafos-radial.wasm) that is built but not published.
 *
 * WHAT IS NOT HERE (the boundary this header exists to state):
 *
 *  - The INDEX MODE TRIGGER used to be the item here and is now WIRED
 *    (2026-10-26, second pass): `lk_radial_wheel_scroll()` pushes
 *    `nautilus/nt_scroll` (which IS in the pin, nautilus 0.5.0) and mirrors
 *    its `fast` latch into `lk_radial_set_index_mode()`, so the ring collapses
 *    to one glyph on a fling and stays item-by-item when turned slowly. The
 *    model is not restated here: there is still no local velocity ladder, and
 *    the gear, the gain, the dwell and the click cadence are all the pin's
 *    (RADIAL_OS.md §5). What remains open is what the collapse looks like —
 *    see §9/§10 of the contract.
 *  - LIVE COMPOSITION. Nothing calls this from `lk_draw`: the four `layers.c`
 *    bodies stay stubs and every pinned frame stays byte-identical.
 *    `tools/radialpreview` is how you look at it until the wiring is decided.
 *  - Antialiasing. Sector edges are hard, exactly as `c_arc`'s are
 *    (RADIAL_OS.md §9 leaves AA open). The sector fill below does not use
 *    `c_arc` at all — see "TILING" in radial.c for why the contract's
 *    "t == r for a pie sector" does not survive its own tiling gate.
 *
 * Integer only (AGENTS.md §2): no float, no heap, no RNG, no libm. Every angle
 * is BAM16 in gyrfalcon's y-down frame (`0 = +x`, `16384 = +y`), every radius is
 * whole pixels, and the only trigonometry is `lk_bam_sincos`.
 */
#ifndef LEAFOS_RADIAL_H
#define LEAFOS_RADIAL_H

#include "leafos_core.h"

/* ── Band geometry (pixels from the panel centre) ──────────────────────────
 *
 * RADIAL_OS.md §3 gives approximate radii (46 / 104 / 118 / 120). They are
 * fixed here as the integers the composition uses, and the band predicate is
 * the squared comparison, so no pixel can be in two bands (a `<=`/`<` pair on
 * r^2 is a partition; an r^2 test on integers never needs a square root). */
#define LK_RADIAL_CX 120
#define LK_RADIAL_CY 120
#define LK_RADIAL_HUB_R 46            /* hub fill:       r2 <= 46^2  */
#define LK_RADIAL_RING_IN 46          /* item ring:      46^2 < r2 <= 104^2 */
#define LK_RADIAL_RING_OUT 104
#define LK_RADIAL_BEZEL_IN 104        /* bezel:          104^2 < r2 <= 118^2 */
#define LK_RADIAL_BEZEL_OUT 118
#define LK_RADIAL_APERTURE_R 120      /* the rim: nothing is painted past 118 */

/* The reading slot: the angle the SELECTED sector's bisector parks on. The
 * contract does not name it, so this file decides: the top of the panel
 * (270 degrees in the y-down frame, i.e. -16384 BAM). A pie menu read by a
 * thumb on a round wheel is read at 12 o'clock; the old HOME arc parked its
 * reading slot at the top too (layers.c, the retired lk_polar_draw_menu). */
#define LK_RADIAL_SLOT_BAM 49152

/* Item count. The floor is 3 (two sectors is a toggle, not a ring — and the
 * model's lowest useful window) and the ceiling is nautilus's
 * NT_POLAR_I_COUNT_MAX, which is 16; both are asserted in radial.c against the
 * pin so a nautilus change cannot silently move the skeleton's domain. */
#define LK_RADIAL_ITEM_MIN 3
#define LK_RADIAL_ITEM_MAX 16

/* Dirty-band mask: which bands a redraw covers. A turn rotates the ITEM and
 * BEZEL bands and must not touch the HUB (RADIAL_OS.md §6: "a selection change
 * repaints the ring band, not the hub"). */
#define LK_RADIAL_BAND_HUB 0x01u
#define LK_RADIAL_BAND_ITEM 0x02u
#define LK_RADIAL_BAND_BEZEL 0x04u
#define LK_RADIAL_BAND_ALL 0x07u

/* Label orientation (RADIAL_OS.md §9 left this open; decided in §10 there).
 *
 *   TANGENT  the run is perpendicular to the radius, reading along the arc at
 *            the bisector's mid-radius point: a straight chord, because
 *            `lk_text_draw` places ONE angle for the whole line — a curved
 *            baseline would need per-glyph angles and a second layout pass.
 *   RADIAL   the run points outward along the bisector ray, reading from the
 *            hub to the bezel.
 *
 * TANGENT is the default: measured over 3..16 sectors (tools/radialpreview,
 * RADIAL_OS.md §10) it fits at every count where RADIAL does, and it keeps
 * every label the same distance from the edge, which is what makes a ring look
 * like a wheel instead of a starburst. */
#define LK_RADIAL_LABEL_TANGENT 0u
#define LK_RADIAL_LABEL_RADIAL 1u

/* The label's optical centre: the baseline is placed this far 'below' the
 * anchor in the run's own frame (Q8 of an em), because a run's pen sits ON the
 * baseline and cap height is above it. 92/256 em ~= the centre of Arial's cap
 * band (-1491..0 fu of 2048 = 0.728 em, half of it is 0.364 em). */
#define LK_RADIAL_LABEL_CAP_Q8 92

/* Index mode's glyph size: one large initial, centred on the hub. 56 px fills
 * the 92 px hub diameter with a cap height of ~41 px and leaves the ring
 * legible as a ring. */
#define LK_RADIAL_INDEX_EM 56

/* ── The context (caller-owned; see the header note above) ───────────────── */
typedef struct {
  /* The polar model, verbatim: nautilus/nt_polar_i_t (32 B = 8 words). The
   * SELECTION is `sel` inside it and the RENDER ANGLE is `phi` inside it —
   * there is no second copy of either here, which is the whole point of the
   * model being in the pin. radial.c asserts the size and alignment. */
  int32_t polar[LK_POLAR_CTX_WORDS];
  /* Item labels: caller-owned pointers, never copies (same rule as the metrics
   * table and the cover art — the strings belong to the caller's flash). NULL
   * or a short table is legal: a sector with no label draws none. */
  const char *const *labels;
  int nlabels;
  int16_t em_px;      /* label em in pixels; 0 = LK_RADIAL_EM_DEFAULT */
  uint8_t label_mode; /* LK_RADIAL_LABEL_* */
  uint8_t armed;      /* 0 = every entry point draws nothing */
  int16_t index_glyph; /* -1 = labels; >= 0 = INDEX MODE on item i */
} lk_radial_t;

#define LK_RADIAL_EM_DEFAULT 12

/* ── Setup ────────────────────────────────────────────────────────────────
 *
 * `lk_radial_init` configures the model on the product grid: `count` items,
 * `spacing = LK_TURN / count` (truncated), parked on item 0. It is the ONLY
 * place the grid is configured, so `nt_polar_i_init`'s clamps are the only
 * clamps. A count outside 3..16 is CLAMPED (init cannot report failure, the
 * model's own precedent) — and the renderer's domain is then the model's.
 */
void lk_radial_init(lk_radial_t *r, int count);
void lk_radial_set_count(lk_radial_t *r, int count); /* re-inits: parks item 0 */
int lk_radial_count(const lk_radial_t *r);
int lk_radial_selection(const lk_radial_t *r);
int32_t lk_radial_spacing(const lk_radial_t *r);

/* Labels, em and orientation. `n` is how many strings the table has; entries
 * beyond it are treated as absent. A NULL table clears. */
void lk_radial_labels(lk_radial_t *r, const char *const *labels, int n);
void lk_radial_em(lk_radial_t *r, int em_px);
void lk_radial_label_mode(lk_radial_t *r, int mode);
void lk_radial_arm(lk_radial_t *r, int on); /* 0 disarms: nothing draws */

/* ── Index mode: the contextual UI shift ─────────────────────────────────
 *
 * `glyph_or_index` >= 0 turns index mode ON and shows the FIRST GLYPH of
 * `labels[glyph_or_index]` (uppercased, see lk_radial_initial) as one large
 * glyph (`LK_RADIAL_INDEX_EM`) centred on the hub, with the item-ring labels
 * suppressed. A value < 0 turns it OFF.
 *
 * THE TRIGGER IS `nautilus/nt_scroll`'s, VIA lk_radial_wheel_scroll() above.
 * RADIAL_OS.md §5 gives velocity -> gear -> index mode to the pin, so the
 * POLICY (when, and which item) lives in that call and this entry point stays
 * an INPUT: a caller with a different staging model can still drive it, and
 * nothing in radial.c decides when. Do not add a second velocity test here. */
void lk_radial_set_index_mode(lk_radial_t *r, int glyph_or_index);
int lk_radial_index_mode(const lk_radial_t *r); /* -1 = off */

/* ── Input: one detent, one item, at any speed ────────────────────────────
 *
 * `lk_radial_turn` pushes ONE `spacing` per detent through `nt_polar_i_push`,
 * so the model's own nearest-item reselect moves the selection by exactly one
 * item per detent whatever n is and however fast the detents arrive: a detent
 * is a step in the GRID, not in the finger's BAM travel. (Pushing raw wheel
 * steps instead would move 8184 BAM per click — 12 steps on the shared 96-grid
 * — which is 1.5 sectors at n=12 and 2 at n=16, i.e. a skipped item; that is
 * the mutation `radial-selection-moves` was written to catch.)
 *
 * `lk_radial_wheel` is the same thing wired to the IQS7222A: it drains the
 * click edges `nt_wheel` counted (lk_wheel_take_detents, read-and-clear) and
 * feeds them here, so the wheel's own detent count (sensor clicks per turn)
 * and the ring's item count stay independent — you cannot have "one click is
 * one item" mandated by two different curves.
 *
 * Both return the selection after the move. */
int lk_radial_turn(lk_radial_t *r, int32_t detents);
int lk_radial_wheel(lk_core *c, lk_radial_t *r);

/* ── The STAGED wheel path: nt_scroll decides how far, nt_polar_i where ────
 *
 * RADIAL_OS.md §4/§5: "fast travel is not a different gesture; it is the same
 * gesture with velocity staging", the staging is `nautilus/nt_scroll`, and the
 * ring's own model (`nt_polar_i`) owns the window, the seam, the damp and the
 * snap-exact settle. This entry point is the wiring between the three:
 *
 *   1. lk_wheel_scroll()   drains the detent edges and pushes the model with
 *                          the converted velocity (src/wheel.c) -> ITEMS;
 *   2. `items`             goes through nt_polar_i as ONE push of
 *                          `items * spacing_bam` — the model's own grid unit,
 *                          never a second selection path (a wrap is a
 *                          homomorphism mod count*spacing, so one push of N
 *                          spaced items selects exactly what N pushes of one
 *                          would; the slow path's "exactly one item per
 *                          detent" is preserved because out == steps there);
 *   3. nt_scroll_fast()    drives lk_radial_set_index_mode(), the input that
 *                          used to have no trigger.
 *
 * `remaining_items` is the CALLER's count of items behind the ring — how much
 * list there is to index, which is not the number of visible sectors (the
 * model's window is at most 16). It is the model's §4 "remaining list" input;
 * below NT_SCROLL_INDEX_MIN_ITEMS index mode cannot be entered and a short
 * menu therefore never collapses to a letter. `dt_ticks` is ticks since the
 * previous push (1 at the core's 60 Hz tick).
 *
 * THE GLYPH. Index mode shows the initial of the RANGE a push crossed; this
 * file takes the range's LEADING item (the model's post-push selection, i.e.
 * the item the ring has arrived at) because that is the letter the dwell
 * leaves on screen — a range is read at its end. The character itself is
 * derived from the ring's OWN labels (lk_radial_initial below), never from a
 * hard-coded alphabet, so a ring labelled with numbers or punctuation still
 * collapses to something real. A ring with no usable initial does not enter
 * index mode at all (there is nothing to show, and a blank hub is worse than
 * a labelled ring).
 *
 * Returns the selection after the move (-1 on a NULL argument). */
int lk_radial_wheel_scroll(lk_core *c, lk_radial_t *r, int remaining_items,
                           unsigned dt_ticks);

/* ── The index glyph: derived from the ring's labels ──────────────────────
 *
 * Copies the FIRST UTF-8 scalar of `labels[item]` into `out` (NUL-terminated
 * bytes, at most 4 of them) and returns the byte count, or 0 when the item has
 * no label, an empty one, or `item` is outside the table.
 *
 * UPPERCASED FOR DISPLAY. The ring's labels are lowercase because a label is
 * a word, and the collapse is one large glyph, which is an INITIAL: the first
 * render of the sheet showed a lowercase "r" filling the hub and it reads as a
 * bug, not as a style. ASCII a..z and the Latin-1 supplement's lowercase
 * letters are folded with the language-independent range rule (subtract 0x20);
 * everything else — digits, punctuation, symbols, an uppercase letter — is
 * left exactly as the caller wrote it. A NON-LETTER INITIAL IS NOT AN ERROR:
 * a ring labelled "01", "100%", "#tags" collapses to '0', '1', '#', all of
 * which are one scalar and none of which is special-cased. Nothing here
 * substitutes a letter for a missing glyph: whether the face can draw what we
 * derived is the sampler's answer (an absent codepoint emits no run).
 *
 * Not language-aware case mapping, deliberately: full Unicode casing needs a
 * table, a table is data this core would have to ship, and the faces here are
 * baked to a short codepoint set (FONT_ARTEFACT §2.3). The rule above covers
 * every lowercase letter those faces carry. */
#define LK_RADIAL_INITIAL_MAX 8
int lk_radial_initial(const lk_radial_t *r, int item,
                      char out[LK_RADIAL_INITIAL_MAX]);

/* One damp tick toward the selection's parked angle (`nt_polar_i_park_target`),
 * snap-exact inside the model's 0.1 degree band. Returns 1 when settled. The
 * ring ROTATES to the new selection instead of jumping: this is the model's
 * damped render angle, not a second animator. */
int lk_radial_tick(lk_radial_t *r);

/* ── Geometry (all of it, so a gate can check it without reading pixels) ──
 *
 * `lk_radial_angle` is the ring's leading edge in BAM16: sector 0 starts here
 * and sector i spans [edge + i*spacing, edge + (i+1)*spacing) modulo a turn
 * (the LAST sector absorbs the truncation remainder, so the n spans add up to
 * exactly LK_TURN).
 * `lk_radial_bisector` is sector i's centre angle.
 * `lk_radial_sector_at` is the owner of a panel pixel: the same function the
 * fill uses, so "the picture" and "the query" cannot disagree. Returns -1 for a
 * pixel outside the item band or outside the aperture. */
int32_t lk_radial_angle(const lk_radial_t *r);
int32_t lk_radial_bisector(const lk_radial_t *r, int item);
int lk_radial_sector_at(const lk_radial_t *r, int x, int y);

/* ── Drawing ──────────────────────────────────────────────────────────────
 *
 * `lk_radial_draw` paints the bands in `bands` (a LK_RADIAL_BAND_* mask) into
 * the core's working buffer, in the contract's order (hub, item, bezel). The
 * caller owns the backdrop: this draws ON what is already there, so a preview
 * clears first and the shipped frame path would wash first.
 *
 * `lk_radial_fill_sectors` is the item band ALONE, with every pixel painted
 * exactly once with its owner's colour (see TILING in radial.c):
 *   only < 0  every sector
 *   only >= 0 just that one sector (the partition probe: n of these, run
 *             separately, must be disjoint and cover the band)
 * `alpha` scales the sector colours (255 = the composed picture); the tiling
 * gate paints at 128 to prove no pixel is composited twice.
 *
 * `lk_radial_draw_labels` paints ONLY the labels, on a clean buffer: it is the
 * probe `radial-labels-rotated` measures, so "every painted pixel" is a
 * statement about labels and not about the pie under them.
 *
 * Every entry point returns the number of glyph runs drawn (0 when it painted
 * no text), and no-ops on a NULL core / NULL context / disarmed context. */
void lk_radial_draw(lk_core *c, lk_radial_t *r, unsigned bands);
int lk_radial_fill_sectors(lk_core *c, lk_radial_t *r, int only, int alpha);
int lk_radial_draw_labels(lk_core *c, lk_radial_t *r);
/* ONE sector's label. After the call `lk_text_runs(c)` holds exactly that
 * item's runs, so a gate can read the runs of a sector without re-deriving the
 * style the renderer chose (which would be a test of its own copy). */
int lk_radial_draw_label(lk_core *c, lk_radial_t *r, int item);

/* The per-item label colour slot (LK_TEXT palette index) and the pen the label
 * is drawn at, exposed so the rotated-label gate can check the anchor instead
 * of trusting the draw. `pen_angle` is the run angle the label is laid out
 * with, `pen_x`/`pen_y` the pen origin on the baseline. Returns 0 when the
 * item has no label. */
int lk_radial_label_pen(const lk_radial_t *r, int item, int *pen_x, int *pen_y,
                        uint16_t *pen_angle, uint8_t *colour);

#endif /* LEAFOS_RADIAL_H */
