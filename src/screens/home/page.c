/* screens/home/page.c — HOME's page: the whole picture, in ONE draw().
 *
 * ── HOME IS ONE HOOK NOW ──────────────────────────────────────────────────
 *
 * The row in src/screens/pages.json names `draw: lk_home_draw` and nothing
 * else: the `menu` and `ctrl` slots HOME used to fill are GONE from its row
 * (they still exist in the struct — the other five screens fill them, and their
 * frames are byte-identical because of it). `lk_draw` runs this one function
 * and closes the sketch's segment; the page calls the layout's chrome verbs in
 * the order its picture needs. docs/SCREEN.md, 'the interface, one struct', is
 * the authority for the slot; docs/API.md for the sketch verbs it writes with.
 *
 * WHAT MOVED, AND WHY NOTHING WAS LOST. This file was a MOVE of
 * src/layers.c's HOME face and controls (lk_home_menu, lk_home_ctrl). The
 * labels, the hub name, the cursor readback and their arithmetic are UNCHANGED
 * — the committed six-label pen table (tests/test_layers.c HOMELABEL) is
 * byte-identical, which is the pin that says so. What changed is the RING: the
 * band fill became twelve sketch ops (see lk_home_draw below), which is the
 * design change this page exists for. The old cut, for the record:
 *   lk_home_menu    <- src/layers.c:182-194   (was home_ring_face)
 *   label_backwards <- src/layers.c:201-205
 *   home_label      <- src/layers.c:218-251
 *   home_hub_label  <- src/layers.c:254-275
 *   lk_home_ctrl    <- src/layers.c:283-291   (was home_ring_ctrl)
 *   str_len         <- src/layers.c:159-164   (its only callers moved here)
 *
 * ── WHAT THE PAGE OWNS, AND WHAT IT ONLY CALLS ────────────────────────────
 *
 * HOME owns the ring's six sectors, their separators and their labels. It
 * CALLS the medallion (src/layers.c lk_medallion_draw), the wash, the cover
 * site and the scrim (src/screens/layout.c) and the bezel + status band
 * (lk_layer_ind) — it shapes none of them. The kestrel tables and the two ink
 * functions stay radial.c's (lk_kestrel_bounds, lk_kestrel_point,
 * lk_radial_sector_ink, lk_radial_spike_ink): this file reads them and invents
 * no second ink or angle authority.
 *
 * THE BAND IS ON THE WIRE TOO, and this page did not have to change to get it:
 * lk_layer_ind's shapes (the parameter arc, the battery arc, the charging stub,
 * the play-state pip and — on the five non-HOME screens — the bezel bar) are
 * sketch ops now (`lk_stroke` + `lk_arc`, `lk_line`, `lk_fill` + `lk_box`), and
 * the band closes its own segment at the end of lk_layer_ind. That is why the
 * call below is unchanged and the ORDER above still reads as the frame: the
 * band is one body serving this page and the five legacy passes, so it owns its
 * own seam. The status LINE (the clock) is still a text run, which is
 * `leafos.text-blit-on-wire`'s item and not this one's.
 *
 * Integer only, allocation-free, no clock in the draw path (AGENTS.md §2).
 */
#include "leafos_core.h"

#include "leafos_sketch.h" /* lk_wedge/lk_stroke/lk_arc/lk_sketch_flush */

/* The chrome this page CALLS in its own order: wash, the 1:1 cover site and the
 * scrim (src/screens/layout.c). layout.h is internal to src/ and src/screens is
 * on this target's include path, but this file lives one directory deeper, so
 * the include names the hop — the same reason it writes "../../radial.h". */
#include "../layout.h"

#include "leafos_math.h" /* lk_q16_mul: the kit, not a local copy */

/* The polar geometry and the kestrel-table readers (LK_RADIAL_*,
 * LK_RADIAL_SLICE_IN/RING_OUT, LK_RADIAL_LABEL_CAP_Q8, LK_TURN,
 * lk_kestrel_bounds, lk_kestrel_point, lk_radial_sincos_q16) and the TWO ink
 * functions this page paints with (lk_radial_sector_ink, lk_radial_spike_ink) —
 * the same authority the band fill and the nautilus grid read, so no second ink
 * mapping exists. Two directories up: this file lives in src/screens/home/ and
 * radial.h is src/, and `src/` is deliberately NOT on the include path of every
 * target (a quoted include is resolved beside the including file, the same
 * reason src/screens/layout.c writes "../radial.h"). */
#include "../../radial.h"

#include "kestrel/kestrel.h"
#include "views.h" /* KESTREL_SECTOR_COUNT, kestrel_sector_angles/_names */

/* Byte length of a C string (freestanding: no libc strlen). */
static int str_len(const char *s) {
  int n = 0;
  while (s != 0 && s[n] != '\0')
    n += 1;
  return n;
}

/* ── THE PAGE'S OWN CURSOR READBACK (docs/SCREEN.md, 'The cursor') ─────────
 *
 * `c->selection` is ONE int with THREE encodings, and this page owns one of
 * them: HOME's ring sector is `c->home_sel`, not the legacy field. The shared
 * readback (src/tick.c lk_selection) used to decide that with a screen test
 * (`c->screen == LK_SCREEN_HOME`) because it was written where the screen id
 * is known and the encoding is not. The decode moves HERE, to the unit that
 * fills the byte, and the encoding does not move at all: while the ring is
 * armed the answer is the sector the painter draws (lk_home_draw reads the
 * same `home_sel`); with the ring switched off the answer is the legacy field,
 * which is what the shared readback's fall-through returned for HOME before
 * this change and still returns.
 *
 * `menu_polar` is the arming test and it is the SAME one the old readback
 * used, so no frame, no wasm export and no test that pins lk_selection moved.
 * Readback only: this function writes nothing (AGENTS.md §2, integer only). */
int32_t lk_home_cursor_readback(const lk_core *c) {
  if (c == 0)
    return 0;
  if (c->menu_polar != 0)
    return (int32_t)c->home_sel;
  return c->selection;
}

/* ── the ring's geometry, as ANGLE and THICKNESS ──────────────────────────
 *
 * The ring is kestrel's (`kestrel_sector_angles`, six centres at 60 degrees)
 * and its boundaries are DERIVED, never restated: lk_kestrel_bounds gives the
 * midpoint between consecutive centres, which is the same equidistant point
 * kestrel_resolve compares on a tap. edge[i] below is sector i's START
 * boundary, so edge[0] is the wrap boundary (settings | back) and edge[i+1] is
 * the boundary between sectors i and i+1 — one list, six sectors, six
 * separators, no second copy of the geometry.
 *
 * TWO FRAMES, ONE CONVERSION. A kestrel angle is CLOCK BAM (0 = up, increasing
 * clockwise on the y-down panel: the unit vector is (sin b, -cos b)). An ARC
 * angle is PANEL BAM (0 = +x, increasing towards +y). They are the same
 * rotation, a quarter turn apart:
 *
 *     arc = clock + 270 deg  (mod one turn)   ->   clock + 49152
 *
 * which is arithmetic on the table's numbers, not a second table. */
#define HOME_ARC_QUARTER_BAM ((uint16_t)((3 * (uint32_t)(LK_TURN / 4)) & 0xFFFFu))

/* The annulus's radial thickness in pixels: the band is SLICE_IN..RING_OUT
 * inclusive, and `arc`'s thickness walks INWARD from the outer radius
 * (r, r-1, ... r-t+1), so the inclusive span is exactly the weight that fills
 * it. 116 - 91 + 1 = 26. */
#define HOME_RING_T                                                           \
  ((uint8_t)(LK_RADIAL_RING_OUT - LK_RADIAL_SLICE_IN + 1))

/* ── THE BOUNDARY GAP IS BACK (docs/RADIAL_OS.md §10's sp_rays ornament) ───
 *
 * A thick stroked arc spans `a0..a1` INCLUSIVE at both ends, and `arc` always
 * emits its far endpoint so a sweep lands on `a1` (gyrfalcon prims_ring.c
 * c_arc_sweep). With the wedge spanning edge[i]..edge[i+1] that means the
 * boundary itself carried a full-thickness radial hairline of the SECTOR's own
 * ink: six bright spokes where §10 puts a 0.6-degree wash gap and a dim
 * spike. This is the defect the band-parity test (tests/test_home_band_parity.c)
 * was written to measure — it runs the reference walk (radial.c
 * lk_radial_band_fill) and this one over the same model and diffs the frames.
 *
 * The fix is the ornament's own number, not a new one: each sector's span is
 * INSET by LK_RADIAL_GAP_HALF_BAM (109 BAM = 0.6 deg) at both ends, so the
 * wash shows through as the gap exactly as the band fill's lk_radial_in_gap
 * test leaves it, and the separators are drawn afterwards at the boundary in
 * lk_radial_spike_ink — the spike ink, at the boundary ray, over both
 * neighbours' gaps. The wedge keeps its outer radius and its 26 px weight, so
 * the slice annulus below LK_RADIAL_SLICE_IN stays unpainted (r 91..116 only),
 * which is what the band fill's `r2 <= r_slice2` skip leaves. */
#define HOME_GAP_HALF_BAM ((uint16_t)LK_RADIAL_GAP_HALF_BAM)

static uint16_t home_arc_angle(uint16_t clock_bam) {
  return (uint16_t)(((uint32_t)clock_bam + (uint32_t)HOME_ARC_QUARTER_BAM) &
                    0xFFFFu);
}


/* 1 when a run laid out at panel-BAM `ang` would read upside down: the
 * reading direction (cos ang, sin ang) points into the left half exactly
 * when cos < 0, i.e. ang in (16384, 49152). The same predicate the old
 * renderer used (radial.c runs_backwards): an angle comparison, never a
 * rounded cosine. */
static int label_backwards(int32_t ang) {
  const int32_t a =
      (ang % (int32_t)LK_TURN + (int32_t)LK_TURN) % (int32_t)LK_TURN;
  return a > (int32_t)(LK_TURN / 4) && a < (int32_t)(3 * (LK_TURN / 4));
}

/* One sector label: tangential at the band's mid radius on the sector's
 * centre, flipped by half a turn in the lower half. The centre is the
 * TABLE's (kestrel_sector_angles), the pen the table's direction at
 * LK_RADIAL_MID_R (lk_kestrel_point), and the run angle is the tangent —
 * which, in clock terms, is the centre itself (panel tangent = centre +
 * quarter turn + the y-down frame's quarter turn = centre mod one turn).
 * The vocabulary is the table's too (kestrel_sector_names, verbatim —
 * lowercase: case is the table's, not the painter's). The cursor tile rule
 * for colour: the selected sector reads BASE on the accent, every other
 * label reads TEXT. Shadowed through the core's ring record (off by
 * default, byte-identical until armed). */
static int home_label(lk_core *c, int sector, int sel) {
  const char *s;
  int ax, ay, px, py, cap, em;
  int32_t ang, rs, rc;
  lk_text_style_t st;
  if (sector < 0 || sector >= (int)KESTREL_SECTOR_COUNT)
    return 0;
  s = kestrel_sector_names[sector];
  if (s == 0)
    return 0;
  em = LEAFOS_STYLE_TYPE_LABEL_EM_PX;
  cap = (em * LK_RADIAL_LABEL_CAP_Q8) >> 8;
  lk_kestrel_point(kestrel_sector_angles[sector], LK_RADIAL_MID_R, &ax, &ay);
  ang = (int32_t)kestrel_sector_angles[sector];
  if (label_backwards(ang) != 0)
    ang = (ang + (int32_t)(LK_TURN / 2)) % (int32_t)LK_TURN;
  /* The pen sits ON the baseline and caps sit ABOVE it, so the baseline is
   * `cap` on the glyph side of the anchor: local (0, cap) rotated by the
   * RUN angle (radial.c place_from). */
  lk_radial_sincos_q16(ang, &rs, &rc);
  px = ax - (int)lk_q16_mul(cap, rs);
  py = ay + (int)lk_q16_mul(cap, rc);
  st.tracking_q8 = 0;
  st.word_q8 = 0;
  st.align = LK_TEXT_ALIGN_CENTRE;
  st.flags = 0;
  return lk_text_draw_shadowed(
      c, px, py, s, str_len(s), em, (uint16_t)(ang & 0xFFFF),
      (uint8_t)(sector == sel ? LK_TOKEN_BASE : LK_TOKEN_TEXT), &st,
      &c->ring_shadow);
}

/* The hub's second-purpose line on HOME: the selected sector's name,
 * upright, centred, em capped at 14 so it never outgrows the 92 px hub.
 * Drawn only when the art is not showing — the composer owns those pixels
 * (same rule the old hub label kept). */
static void home_hub_label(lk_core *c, int sel) {
  const char *s;
  int em, cap;
  lk_text_style_t st;
  if (c->cover_src != 0 && c->cover_stride >= LK_COLOR_W && c->cover_h > 0)
    return;
  if (sel < 0 || sel >= (int)KESTREL_SECTOR_COUNT)
    return;
  s = kestrel_sector_names[sel];
  if (s == 0)
    return;
  em = LEAFOS_STYLE_TYPE_LABEL_EM_PX;
  if (em > 14)
    em = 14;
  cap = (em * LK_RADIAL_LABEL_CAP_Q8) >> 8;
  st.tracking_q8 = 0;
  st.word_q8 = 0;
  st.align = LK_TEXT_ALIGN_CENTRE;
  st.flags = 0;
  (void)lk_text_draw_styled(c, LK_RADIAL_CX, LK_RADIAL_CY + cap, s,
                            str_len(s), em, 0, (uint8_t)LK_TOKEN_TEXT, &st);
}

/* ── THE RING'S TWELVE OPS: ONE function, so the parity test drives THIS ──
 *
 * The six sectors and their six separators are emitted here and nowhere else.
 * It is a named function rather than a block inside lk_home_draw because
 * tests/test_home_band_parity.c runs the REFERENCE band painter
 * (radial.c lk_radial_band_fill, still in the tree with its own gates) and this
 * painter over the SAME model on the same core and diffs the two frames pixel
 * by pixel. A test that re-spelled the six lk_wedge calls would be measuring a
 * second copy of this arithmetic; the diff has to be against the code that
 * ships. The function emits ops and nothing else: no flush, no immediate draw,
 * no ordering decision (lk_home_draw owns both, and the flush is the z-order
 * seam its header states). */
void lk_home_ring(lk_core *c) {
  uint16_t bounds[6];
  uint16_t edge[6];
  int sel;
  int i;

  if (c == 0)
    return;
  sel = (int)c->home_sel;
  if (sel < 0 || sel >= (int)KESTREL_SECTOR_COUNT)
    sel = 0;

  lk_kestrel_bounds(bounds);
  edge[0] = bounds[(int)KESTREL_SECTOR_COUNT - 1];
  for (i = 1; i < (int)KESTREL_SECTOR_COUNT; i++)
    edge[i] = bounds[i - 1];

  /* THE SIX SECTORS: one thick stroked arc each, in the sector's own ink,
   * INSET by the boundary gap at both ends (see HOME_GAP_HALF_BAM). The
   * subtraction is unsigned BAM16 arithmetic on the table's own numbers; a
   * sector narrower than two gaps would wrap, which six 60-degree sectors
   * cannot (60 deg = 10922 BAM against 218). */
  for (i = 0; i < (int)KESTREL_SECTOR_COUNT; i++) {
    const uint16_t a0 =
        (uint16_t)(home_arc_angle(edge[i]) + HOME_GAP_HALF_BAM);
    const uint16_t a1 = (uint16_t)(home_arc_angle(edge[(i + 1) %
                                                       (int)KESTREL_SECTOR_COUNT]) -
                                   HOME_GAP_HALF_BAM);
    (void)lk_wedge(c, (int16_t)LK_RADIAL_CX, (int16_t)LK_RADIAL_CY,
                   (uint16_t)LK_RADIAL_RING_OUT, HOME_RING_T, a0, a1,
                   lk_radial_sector_ink(c, i, sel, 255));
  }
  /* THE SIX SEPARATORS, over the sectors: ang0 == ang1 is exactly ONE radial
   * spoke (ops.json `arc`), and a spoke of HOME_RING_T pixels at the outer
   * radius spans the annulus. Drawn AFTER every wedge, so the gap each wedge
   * leaves is not filled by its neighbour: the two spans are disjoint and the
   * spoke is the only thing standing in the gap. */
  for (i = 0; i < (int)KESTREL_SECTOR_COUNT; i++) {
    const uint16_t spoke = home_arc_angle(edge[i]);
    (void)lk_stroke(c, lk_radial_spike_ink(c, 255), HOME_RING_T);
    (void)lk_arc(c, (int16_t)LK_RADIAL_CX, (int16_t)LK_RADIAL_CY,
                 (uint16_t)LK_RADIAL_RING_OUT, spoke, spoke);
  }
}

/* The aperture edge carries NO outline. There used to be a 1 px accent ring at
 * r 118 here, and it read as a border painted on the glass: the panel already
 * ends at r 120, so a lit ring 2 px inside it competes with the bezel ticks and
 * the mask edge instead of separating anything. The ring band is what marks the
 * edge now; nothing draws in the rim. */

/* ── HOME's ONE draw: the whole picture, top to bottom ─────────────────────
 *
 * THIS PAGE'S HOOK IS THE TABLE'S `draw` SLOT, not `menu` + `ctrl`. HOME's
 * picture is one picture, and it is drawn in the order a reader reads it:
 *
 *   wash            the layout's backdrop (theme BASE, one rect)
 *   cover           the layout's 1:1 art site — a no-op on HOME by the layout's
 *                   own row (k_screen_cover is all zeroes: art reaches HOME
 *                   only as the centre medallion), CALLED rather than omitted so
 *                   the page's chrome sequence is the frame's and not a subset
 *                   of it chosen here
 *   twelve ops      the six ring sectors as FILLED WEDGES (lk_wedge: a thick
 *                   stroked arc, weight 26, the SELECTION ink of each sector)
 *                   and the six separators as STROKED SPOKES (lk_arc with
 *                   ang0 == ang1, the dim spike ink) — ONE segment
 *                   lk_home_ring, below: the wedges are inset by the 0.6-degree
 *                   gap at both ends, so each boundary reads as a wash gap with
 *                   the dim spike through it (RADIAL_OS §10), not as a bright
 *                   hairline of sector ink
 *   flush           close the segment and execute it into the face
 *   medallion       the shared centre composer (src/layers.c lk_medallion_draw)
 *   scrim           the layout's touch scrim, OVER the face
 *   labels          the six sector words + the hub name, above the scrim
 *   lk_layer_ind    the band: clock, the play-state pip, the battery arc, the
 *                   declared value arc — the shapes as sketch ops, closed by
 *                   the band's own flush (src/screens/layout.c)
 *
 * ORDER IS THE INTERACTION CONTRACT, NOT A PREFERENCE. The scrim composites
 * OVER the face and UNDER the controls (docs/INTERACTION.md §4c: a touch dims
 * what it is about to change, never the labels that name it), so the flush —
 * the point the ring's ops become pixels — lands BEFORE lk_layout_scrim. The
 * medallion and the ring cannot overlap (the band is r 91..116, the medallion
 * r <= 90 including its 89..90 rim), so their order is free and is stated
 * anyway: the face, then the hub.
 *
 * THE WEDGES ARE NOT A BAND FILL, AND THAT IS THE DESIGN CHANGE. The old face
 * walked the annulus one c_point per pixel through lk_radial_band_fill: a gap
 * at each boundary, a spike triangle over it, and 4,000-odd composites. The
 * sector is now ONE op — a thick stroked arc, which is what `arc` (76) draws:
 * its thickness walks inward from the outer radius at LK_TURN/(8r) angular
 * steps, so weight `OUT - IN + 1` is a gap-free annulus sector in the exact
 * 8-bit ink (include/leafos/leafos_sketch.h, "WHY fill/stroke CARRY THREE OPS").
 * A filled sector is a thick STROKED arc; nothing here re-derives that.
 *
 * THE INK IS STILL ONE AUTHORITY. Sectors take lk_radial_sector_ink (selected =
 * full accent, unselected = the slice dim) and separators lk_radial_spike_ink
 * (SELECTION at the spike dim) — the same two functions the band fill and the
 * nautilus grid painted from, at the same alpha 255. No second ink mapping is
 * invented here, and no palette literal appears in this file.
 *
 * THE LEGACY GATES SURVIVE, because they are the layer's and not the painter's:
 * the menu layer's visibility (c->reg.layers[2].visible) and the polar-menu
 * switch (c->menu_polar) still own the ring, its labels AND the medallion. With
 * either off, this page draws the wash and the status band and NOTHING else —
 * which is the two menu-off frames the committed hashes pin (save_roundtrip,
 * polar_roundtrip). */
void lk_home_draw(lk_core *c) {
  int sel;
  int ring_on;
  int i;

  if (c == 0)
    return;
  sel = (int)c->home_sel;
  if (sel < 0 || sel >= (int)KESTREL_SECTOR_COUNT)
    sel = 0;
  /* The two gates the menu layer used to carry, kept in one place: the layer's
   * visibility and the polar-menu switch. Off either, HOME is the backdrop and
   * the status band — the two committed menu-off frames. */
  ring_on = c->reg.layers[2].visible != 0 && c->menu_polar != 0;

  lk_layout_wash(c);
  lk_layout_cover(c);

  if (ring_on) {
    /* The twelve ops, one seam: the wedges (gapped) and their separators. */
    lk_home_ring(c);
    /* Before the scrim, by the interaction contract (see the comment above):
     * the ring becomes pixels here, and the scrim composites OVER them. */
    (void)lk_sketch_flush(c);

    /* The one centre composer, gated with the ring as the menu face gated it:
     * lk_home_menu's first line was this call. */
    (void)lk_medallion_draw(c);
  }

  lk_layout_scrim(c);

  if (ring_on) {
    home_hub_label(c, sel);
    for (i = 0; i < (int)KESTREL_SECTOR_COUNT; i++)
      (void)home_label(c, i, sel);
  }

  /* 4/5 + 5/5: the status band — the clock, the play-state pip, the battery
   * arc, the charging stub and the value arc this screen's row declares
   * (LK_ARC_VOLUME -> c->volume), the shapes through `lk_stroke` + `lk_arc` /
   * `lk_line` / `lk_fill` + `lk_box` and the segment closed inside the band.
   * The bezel block inside it draws nothing here (the back bar is the five
   * legacy screens'), so HOME's frame carries no bar and no pixel of this page
   * depends on where that block sits. The page does NOT paint a second value
   * arc: the declaration owns it. */
  lk_layer_ind(c);
}
