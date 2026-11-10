/* screens/home/page.c — HOME's page: the kestrel ring's face and its labels.
 *
 * ── THIS FILE IS A MOVE, NOT A REWRITE ────────────────────────────────────
 *
 * docs/SCREEN.md, "Move one page at a time": the bodies below are
 * src/layers.c's HOME page cut out BYTE FOR BYTE — `home_ring_face`,
 * `home_ring_ctrl`, the three helpers only they called (`home_label`,
 * `home_hub_label`, `label_backwards`) and the freestanding `str_len` they
 * share. Every committed frame hash is unmoved, which is the whole proof that
 * this is a move and not a redraw.
 *
 * WHAT MOVED, AND FROM WHERE (`git show <parent>:src/layers.c`, the line
 * numbers this file's own commit cites):
 *   lk_home_menu    <- src/layers.c:182-194   (was home_ring_face)
 *   label_backwards <- src/layers.c:201-205
 *   home_label      <- src/layers.c:218-251
 *   home_hub_label  <- src/layers.c:254-275
 *   lk_home_ctrl    <- src/layers.c:283-291   (was home_ring_ctrl)
 *   str_len         <- src/layers.c:159-164   (its only callers moved here)
 *
 * ── THE PAGE'S HOOKS ARE ITS OWN SYMBOLS ──────────────────────────────────
 *
 * `lk_home_menu` and `lk_home_ctrl` are the HOME row's `menu` and `ctrl` hooks
 * in src/screens/pages.json, so the table in screens/generated/pages.h names
 * THIS file's functions instead of a static body of src/layers.c, which
 * declares them (it is the one TU that includes the table). The interface is
 * docs/SCREEN.md's one struct, `lk_screen_page`, unchanged: these are two of
 * its five `void (lk_core *)` slots. Nothing here widens it, and there is no
 * second registration shape.
 *
 * ── WHAT THE PAGE OWNS ────────────────────────────────────────────────────
 *
 * The page draws only its own cells. The medallion is the shared composer
 * (src/layers.c lk_medallion_draw), the band fill and the kestrel tables are
 * radial.c's (lk_radial_band_fill, lk_kestrel_rays, lk_kestrel_point), and the
 * wash, the scrim, the bezel and the status band are the layout's
 * (src/screens/layout.c). HOME owns the ring's six sectors and their labels.
 *
 * Integer only, allocation-free, no clock in the draw path (AGENTS.md §2).
 */
#include "leafos_core.h"

#include "leafos_math.h" /* lk_q16_mul: the kit, not a local copy */

/* The polar geometry and the kestrel-table readers (LK_RADIAL_*,
 * LK_RADIAL_LABEL_CAP_Q8, LK_TURN, lk_kestrel_rays, lk_kestrel_point,
 * lk_radial_band_fill, lk_radial_sincos_q16). Two directories up: this file
 * lives in src/screens/home/ and radial.h is src/, and `src/` is deliberately
 * NOT on the include path of every target (a quoted include is resolved
 * beside the including file, the same reason src/screens/layout.c writes
 * "../radial.h"). */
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
 * armed the answer is the sector the painter draws (lk_home_menu reads the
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

/* ── HOME ring, from kestrel's table (face: medallion + sectors) ────────────
 *
 * Six sectors at 60 degrees, read FROM kestrel_sector_angles via
 * lk_kestrel_rays (radial.c): the boundaries are the runtime midpoints
 * between consecutive centres, so "the picture" (ownership here) and "the
 * tap" (kestrel_resolve's nearest centre, input.c) agree by construction —
 * the boundary IS the equidistant point.
 *
 * THE BAND IS NOT WALKED HERE (the fold). The annulus loop — owner, spike,
 * gap, slice start, the two inks, ONE c_point per pixel — is
 * lk_radial_band_fill (radial.c), the same call the nautilus-grid fill takes;
 * this function supplies what is kestrel's and nothing else: the table's
 * rays, KESTREL_SECTOR_COUNT, and the selection byte. The copy of that loop
 * that used to sit here was the approved sp_rays ornament (RADIAL_OS.md §10)
 * restated pixel for pixel against the same predicates; the picture is
 * byte-identical because it was the same tests in the same order. */
void lk_home_menu(lk_core *c) {
  int32_t bx[6], by[6], ex, ey;
  int sel = (int)c->home_sel;
  if (sel < 0 || sel >= (int)KESTREL_SECTOR_COUNT)
    sel = 0;
  /* THE ONE CENTRE first (leafos_core.h: the medallion block) — the rotating
   * cover when bound, the dark disc + rim + pip unbound — then the sectors
   * around it. Contract order (RADIAL_OS.md §3): hub, then the item ring. */
  (void)lk_medallion_draw(c);
  lk_kestrel_rays(bx, by, &ex, &ey);
  (void)lk_radial_band_fill(c, bx, by, ex, ey, (int)KESTREL_SECTOR_COUNT, sel,
                            -1, 255);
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

/* The aperture edge carries NO outline. There used to be a 1 px accent ring at
 * r 118 here, and it read as a border painted on the glass: the panel already
 * ends at r 120, so a lit ring 2 px inside it competes with the bezel ticks and
 * the mask edge instead of separating anything. The ring band is what marks the
 * edge now; nothing draws in the rim. */

void lk_home_ctrl(lk_core *c) {
  int sel = (int)c->home_sel;
  int i;
  if (sel < 0 || sel >= (int)KESTREL_SECTOR_COUNT)
    sel = 0;
  home_hub_label(c, sel);
  for (i = 0; i < (int)KESTREL_SECTOR_COUNT; i++)
    (void)home_label(c, i, sel);
}
