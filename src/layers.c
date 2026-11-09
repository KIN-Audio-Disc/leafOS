/* layers.c — the four draw layers. The HOME ring is kestrel's (six sectors
 * from the generated table), BROWSE is the cursor grid, PLAYING is the CD
 * face with its quadrant delineation; the remaining screens share the
 * medallion composer.
 *
 * The OS keeps ticking underneath (clock, events, motion, transitions,
 * save). The menu layer now paints the product's landing ring and the grid;
 * every remaining body keeps its signature + layer-visibility check.
 *
 * Standing contracts (do not break while re-skinning):
 * - Order: text / gfx (CDs) / menus+UI / indicator icons, composited
 *   source-over into the 240x240 working buffer; alpha is resolved here,
 *   pre-quantise (KIN_SPEC §8: alpha has no hardware meaning, so it
 *   never reaches the panel).
 * - Every layer reads core state only — screens stay data rows, never
 *   render code. Axis-aligned 6x8 c_text only applies to the stubs; the
 *   ring and the grid go through the glyph-run engine.
 * - Palette is the THREE SYSTEM COLOURS and nothing else (owner directive
 *   2026-10-31): LK_TOKEN_TEXT (slot 0, fg — every label), LK_TOKEN_BASE
 *   (slot 1, bg — the SOLID backdrop wash, never a gradient) and
 *   LK_TOKEN_SELECTION (slot 2, ac — the selection, so the Look presets
 *   reach the panel and nothing in the frame is a fixed colour). A tint is
 *   an integer blend of two of the three; there is no fourth colour, no
 *   gradient and no second colour system. The dashboard's Theme (tab 9) is
 *   the host's SHELL/stage/PCB chrome and is not a device palette: no layer
 *   here reads a CSS token.
 */
#include "leafos_core.h"
#include "leafos_user.h" /* the LIKED store the PLAYING pip reads (v0.16.1) */
#include "cd.h"
#include "radial.h"

#include "kestrel/kestrel.h"
#include "views.h"

#include "leafos_math.h" /* lk_q16_mul: the kit, not a local copy */

/* ── THE SCREEN PAGE TABLE ────────────────────────────────────────────────
 * What a screen IS — its name, which layer draws its face, which page bodies
 * draw it — is DECLARED in src/screens/pages.json and GENERATED into
 * screens/generated/pages.h (docs/SCREEN.md, 'why generated, not
 * hand-written'). Nothing below names a screen: every layer asks the table
 * which page it is looking at and calls that page's hook, so a seventh screen
 * is a row in the declaration and NO edit to this file. That is the whole of
 * step 1: the decisions move, the bodies do not, and no pixel may move.
 *
 * THE PAGE BODIES ARE DECLARED BEFORE THE TABLE THAT NAMES THEM. The table's
 * initializers are the addresses of these static functions, so a row cannot
 * name a function the compiler has not seen yet. They stay static: the page
 * bodies are this unit's, and the table is how they become reachable. */
static void home_ring_face(lk_core *c);
static void home_ring_ctrl(lk_core *c);
static void lk_playing_face(lk_core *c);
static void lk_playing_ctrl(lk_core *c);
static void lk_playing_text(lk_core *c);
static void stub_face(lk_core *c);
static void stub_name(lk_core *c);

#include "screens/generated/pages.h"

/* One system colour (LK_TOKEN_*) at `alpha`, read from the registry row. This is
 * layers.c's own reader: radial.c's `token()` is static to that unit, and the
 * alternative — exporting it — would make a renderer internal part of the
 * library surface for a four-line struct fill. There is still ONE palette row;
 * this reads it, it does not copy it.
 *
 * T2: call sites pass a palette ROLE's alpha (LEAFOS_STYLE_*_ALPHA), never a
 * bare number, for the concepts the roles name — ink, ground, accent,
 * accent-dim. What has no role keeps its literal and is pinned by
 * tests/style-allowlist.json instead of being rounded to one. */
static lk_rgba tok(const lk_core *c, int which, int alpha) {
  lk_rgba o;
  o.a = (uint8_t)alpha;
  if (which == LK_TOKEN_TEXT) {
    o.r = c->reg.tokens.fg_r;
    o.g = c->reg.tokens.fg_g;
    o.b = c->reg.tokens.fg_b;
  } else if (which == LK_TOKEN_SELECTION) {
    o.r = c->reg.tokens.ac_r;
    o.g = c->reg.tokens.ac_g;
    o.b = c->reg.tokens.ac_b;
  } else {
    o.r = c->reg.tokens.bg_r;
    o.g = c->reg.tokens.bg_g;
    o.b = c->reg.tokens.bg_b;
  }
  return o;
}

/* Byte length of a C string (freestanding: no libc strlen). */
static int str_len(const char *s) {
  int n = 0;
  while (s != 0 && s[n] != '\0')
    n += 1;
  return n;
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
static void home_ring_face(lk_core *c) {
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

static void home_ring_ctrl(lk_core *c) {
  int sel = (int)c->home_sel;
  int i;
  if (sel < 0 || sel >= (int)KESTREL_SECTOR_COUNT)
    sel = 0;
  home_hub_label(c, sel);
  for (i = 0; i < (int)KESTREL_SECTOR_COUNT; i++)
    (void)home_label(c, i, sel);
}

/* ── PLAYING face (medallion flip): cover by default, CD only on scrub ───
 *
 * The decided screen (docs/NAVIGATION-DESIGN.md §3, RADIAL_OS.md §4): the
 * 240 px circle split into four 90° wedges — top BACK, right NEXT, bottom
 * PLAY/PAUSE, left PREV — around the ONE centre medallion
 * (LK_MEDALLION_R = 88, which is also LK_PLAYING_DEAD_R and
 * LK_PLAYING_COVER_R). The wedges ARE the
 * hit regions input.c resolves (kestrel wedge band outside LK_PLAYING_DEAD_R);
 * this body draws them, so "the picture" and
 * "the tap" cannot disagree about where a quadrant is.
 *
 * THE MEDALLION IS A FLIP SIDE. At rest the centre shows the bound album
 * COVER and the CD plate is nowhere on the panel — lk_cd_draw is not called
 * on a resting PLAYING frame, so a cover-bound rest frame differs from the
 * same frame with the plate forced on and equals the frame drawn with the
 * cover medallion. While a rewind / fast-forward HOLD is live
 * (LK_PLAYING_SCRUB_TICKS, armed in input.c, counted in cd.c) the centre
 * shows the CD plate instead: a medallion-scale disc (LK_CD_SCRUB_R, cd.h)
 * is drawn, the BASE medallion and the cover are skipped, and the SELECTION
 * rim edges the plate. The panel outline does NOT come from the plate: a
 * quiet 2 px SELECTION rim at r 118..119 (the bezel outline's own weight,
 * radial.c) is drawn on every PLAYING frame, rest or scrub, so the 240 px
 * circle keeps its device silhouette with the plate gone. When the
 * window expires the face returns to the cover on its own.
 *
 * The delineation is all in the three system tokens:
 *
 *   - the medallion surface: the one composer (lk_medallion_draw) — the
 *     rotating cover by default, the CD plate on scrub, the dark disc
 *     unbound — so the no-action centre reads as one intentional surface
 *     instead of a hole;
 *   - four divider rays on the quadrant boundaries (the diagonals), 3 px in
 *     SELECTION, from just outside the medallion (89.1) to the aperture
 *     (lk_playing_dividers);
 *   - one glyph per quadrant, drawn with line primitives in TEXT (no font
 *     bound needed), each centred on its quadrant's mid radius (~102 px from
 *     the centre) and optically balanced to the same ~22x21 ink box: a back
 *     chevron top, play triangle / pause bars bottom (the transport bit
 *     picks), next bars right, previous bars left (lk_playing_glyphs);
 *   - the touched quadrant's glyph in SELECTION while the touch is fresh
 *     (flash_ticks) or scrubbing (scrub_ticks): the accent lives on the
 *     active quadrant, never as a fourth colour;
 *   - the panel rim: a quiet 2 px SELECTION ring at r 118..119, drawn on
 *     every PLAYING frame, rest or scrub — the device silhouette, independent
 *     of the plate (which never reaches past the medallion);
 *   - the centre rim: a 2 px SELECTION ring at r 89..90 edging the art in
 *     all three cases, so the cases differ ONLY inside it (never garbage,
 *     never an undithered copy).
 *
 * Integer only, no heap, no float, no RNG: straight c_line runs, c_rect fills,
 * one c_disc, three c_rings and the rotating medallion sampler. ZOOM scales
 * the whole face
 * rigidly; RISE/FADE do not touch it. Bounds: the full 240 disc is legal
 * paint; the physical aperture crops it. */
static void lk_playing_dividers(lk_core *c) {
  /* The quadrant boundaries are the diagonals: clock +-45 and +-135 deg,
   * i.e. panel directions (+-1,+-1). Inner end just outside the medallion
   * (63 * sqrt(2) ~= 89.1 > 88), outer end just inside the aperture
   * (83 * sqrt(2) ~= 117). 3 px: two offset copies, because a 1 px diagonal
   * was reported invisible on the panel (layers.c lk_layer_ind: the same
   * complaint about the arcs) and 2 px still read as a hairline next to the
   * 6 px glyph bars. */
  static const int8_t k_dir[4][2] = {{1, -1}, {1, 1}, {-1, 1}, {-1, -1}};
  int q;
  int w;
  for (q = 0; q < 4; q++) {
    int dx = (int)k_dir[q][0];
    int dy = (int)k_dir[q][1];
    for (w = 0; w < 3; w++) {
      c_line(&c->cc, LK_RADIAL_CX + dx * 63 + w, LK_RADIAL_CY + dy * 63,
             LK_RADIAL_CX + dx * 83 + w, LK_RADIAL_CY + dy * 83,
             lk_cpaint_solid(tok(c, LK_TOKEN_SELECTION,
                                 LEAFOS_STYLE_ACCENT_ALPHA)));
    }
  }
}

/* One filled triangle pointing right (apex) from a vertical side: rows
 * y0..y1, side at xs, apex at (xs + w, (y0 + y1) / 2). `flip` mirrors it to
 * point left. A horizontal c_line per row: the same scanline fill the wedge
 * dividers avoid needing. */
static void playing_tri(lk_core *c, int xs, int y0, int y1, int w, int flip,
                        lk_cpaint ink) {
  int y;
  int cy = (y0 + y1) / 2;
  int hh = cy - y0; /* > 0: the half height */
  if (hh <= 0)
    return;
  for (y = y0; y <= y1; y++) {
    int ad = y - cy;
    int ww;
    if (ad < 0)
      ad = -ad;
    ww = (w * (hh - ad)) / hh;
    if (flip != 0)
      c_line(&c->cc, xs - ww, y, xs, y, ink);
    else
      c_line(&c->cc, xs, y, xs + ww, y, ink);
  }
}

static void lk_playing_glyphs(lk_core *c, int active) {
  lk_cpaint text = lk_cpaint_solid(tok(c, LK_TOKEN_TEXT, LEAFOS_STYLE_INK_ALPHA));
  lk_cpaint sel =
      lk_cpaint_solid(tok(c, LK_TOKEN_SELECTION, LEAFOS_STYLE_ACCENT_ALPHA));
  /* One ink per quadrant: the touched quadrant's glyph carries the SELECTION
   * token while the touch is fresh, the other three stay TEXT. Geometry, not
   * tint, is what separates them — the accent is the active quadrant's. */
  lk_cpaint top = active == (int)LK_PLAYING_BACK ? sel : text;
  lk_cpaint bottom = active == (int)LK_PLAYING_PLAY ? sel : text;
  lk_cpaint right = active == (int)LK_PLAYING_NEXT ? sel : text;
  lk_cpaint left = active == (int)LK_PLAYING_PREV ? sel : text;
  /* TOP: the back chevron, pointing at 12 o'clock, centred on the quadrant's
   * mid radius (~102): apex (120,14), wings to (109,25)/(131,25) — a 22x12
   * ink box, tripled one pixel down twice for the same weight as the bars. */
  c_line(&c->cc, 120, 14, 109, 25, top);
  c_line(&c->cc, 120, 14, 131, 25, top);
  c_line(&c->cc, 120, 15, 109, 26, top);
  c_line(&c->cc, 120, 15, 131, 26, top);
  c_line(&c->cc, 120, 16, 109, 27, top);
  c_line(&c->cc, 120, 16, 131, 27, top);
  /* BOTTOM: the transport, centred on (120,222). Playing draws pause bars
   * (two 6x21 fills with a 6 px gap the ground shows through); paused draws
   * the play triangle over the same 110..130 span. */
  if (c->playing != 0) {
    c_rect(&c->cc, 111, 212, 6, 21, bottom);
    c_rect(&c->cc, 123, 212, 6, 21, bottom);
  } else {
    playing_tri(c, 110, 212, 232, 20, 0, bottom);
  }
  /* RIGHT: next — bar plus right-pointing triangle, ink 210..230. */
  c_rect(&c->cc, 225, 110, 6, 21, right);
  playing_tri(c, 210, 110, 130, 15, 0, right);
  /* LEFT: previous — the mirror, ink 10..30. */
  c_rect(&c->cc, 10, 110, 6, 21, left);
  playing_tri(c, 30, 110, 130, 15, 1, left);
}

/* ── The one centre composer ───────────────────────────────────────────────
 * Every screen's centre goes through here instead of owning centre code
 * (leafos_core.h: the medallion block): the rotating cover by default, the CD
 * plate while a rewind / fast-forward hold is live on PLAYING, the dark disc
 * + rim + pip unbound. Returns 1 when cover art is showing, 0 otherwise.
 *
 * THE FLIP: the CD plate is a scrub moment, not the ground. lk_cd_draw runs
 * ONLY while the hold window is live (input.c arms it, cd.c counts it); a
 * resting frame never calls it, so the rotating cover owns the centre by
 * default. While scrubbing, the plate owns the centre at medallion scale
 * (LK_CD_SCRUB_R, cd.h — radius 32 inside the 88 clip by construction), and
 * the rim edges the plate instead of the art. Scrub is PLAYING-only: the
 * menu screens never arm the window (input.c clears it on every departure).
 * When the window expires the face returns to the cover on its own. */
/* The medallion rim: SELECTION at r 89..90, drawn with the same exact r2
 * test as the clip (never the ring stroke: c_ring's spoke samples round to
 * the nearest pixel and would spill rim ink to r 91, past the composed
 * edge). Geometry, never a blend — and exactly bounded, which is what lets
 * the cover-hub gate hold "nothing past 90" while the art holds 88.
 *
 * The ink is `tok()`, this file's one palette reader, not a second struct fill
 * pulled off the registry row: the rim is SELECTION at the accent alpha by the
 * same path as every other paint here, so the day the accessor changes (a
 * fourth token, a Look remap) this site cannot be the one that disagrees. */
static void medallion_rim(lk_core *c) {
  const int r1 = LK_MEDALLION_R * LK_MEDALLION_R;
  const int r2 = (LK_MEDALLION_R + 2) * (LK_MEDALLION_R + 2);
  const lk_rgba sel = tok(c, LK_TOKEN_SELECTION, LEAFOS_STYLE_ACCENT_ALPHA);
  int dx, dy;
  for (dy = -(LK_MEDALLION_R + 2); dy <= LK_MEDALLION_R + 2; dy++) {
    for (dx = -(LK_MEDALLION_R + 2); dx <= LK_MEDALLION_R + 2; dx++) {
      int q = dx * dx + dy * dy;
      if (q > r1 && q <= r2)
        c_point(&c->cc, LK_RADIAL_CX + dx, LK_RADIAL_CY + dy, sel);
    }
  }
}

int lk_medallion_draw(lk_core *c) {
  int scrub;
  if (c == 0)
    return 0;
  scrub = (c->screen == (uint8_t)LK_SCREEN_PLAYING) && lk_playing_scrub(c);
  if (scrub != 0) {
    lk_cd_draw(c);
    medallion_rim(c);
    return 0;
  }
  /* THE MOUNTED CATALOG OWNS THE CENTRE FIRST (leafos_pack.h). When a pack is
   * mounted the centre is the current release's MEDALLION: the pack's own
   * 176x176 artefact, dithered into the medallion snapshot at the mount (and
   * again whenever BROWSE moves to another release), then rotated by the same
   * 1 Hz medallion angle the cover uses. It replaces the host-bound cover — a
   * pack is the album surface, and a host cover is the stand-in for not
   * having one. A release with no medallion falls THROUGH to the cover and
   * then to the placeholder disc: "this release has no art" is not a reason to
   * draw a blank (the tile grid says the same thing, browse.c pack_cell). */
  if (lk_pack_draw_medallion(c, LK_RADIAL_CX, LK_RADIAL_CY,
                             (int)LK_MEDALLION_R) > 0) {
    medallion_rim(c);
    return 1;
  }
  if (c->cover_src != 0 &&
      lk_cover_blit_medallion(c, LK_RADIAL_CX, LK_RADIAL_CY,
                              (int)LK_MEDALLION_R) > 0) {
    /* Default content: the playing cover, rotating one step a second. */
    medallion_rim(c);
    return 1;
  }
  /* Unbound: the intentional placeholder — dark disc, rim, pip. Never
   * garbage, never an undithered copy. BASE, the same ink as the unselected
   * sectors — no blend (the 2026-11-01 rule the ring already keeps). */
  c_disc(&c->cc, LK_RADIAL_CX, LK_RADIAL_CY, (int)LK_MEDALLION_R,
         lk_cpaint_solid(tok(c, LK_TOKEN_BASE, LEAFOS_STYLE_GROUND_ALPHA)));
  medallion_rim(c);
  c_disc(&c->cc, LK_RADIAL_CX, LK_RADIAL_CY, 4,
         lk_cpaint_solid(tok(c, LK_TOKEN_TEXT, LEAFOS_STYLE_INK_ALPHA)));
  return 0;
}

static void lk_playing_face(lk_core *c) {
  /* FACE only (below the scrim): the panel silhouette, then the medallion.
   * Dividers and glyphs are controls — lk_playing_ctrl, above the scrim. */
  /* The panel rim: a quiet 2 px ring at the aperture edge (r 118..119), so
   * the 240 px circle reads as a device silhouette with the plate gone. It
   * is drawn FIRST, on every PLAYING frame, rest or scrub. SELECTION at 96,
   * the same quiet weight as the bezel's own outline (radial.c band_bezel):
   * a system token, never a fourth colour, and PLAYING-only — HOME and
   * BROWSE never reach this body. */
  /* NOT ON THE PEN, AND MEASURED RATHER THAN ASSUMED — RE-MEASURED AT THE
   * 0.9.0 PIN. This ring, the three arcs below in lk_layer_ind and radial.c's
   * band_bezel are the only paint sites in this tree that feed a STROKING verb,
   * i.e. the five that pen state could in principle carry: the wire's ring
   * 0x4B / arc 0x4C are the two draws that CONSUME the stroke. Every other
   * `lk_cpaint_solid` site feeds c_line, c_rect, c_disc or c_rect_outline,
   * whose wire ops carry their own colour (ops_exec.c GFX_OP_LINE_COLOUR_OFF /
   * FILL_RECT_COLOUR_OFF / CIRCLE_COLOUR_OFF) and never read the pen at all.
   *
   * WHAT 0.9.0 SETTLED, because the first of the two old reasons is GONE. The
   * stroke payload used to have no alpha field and the executor forced a 255;
   * gyrfalcon 0.9.0 added `pen_alpha` (wire opcode 80, applied to BOTH halves
   * of the pen) and include/leafos/leafos_pen.h now carries lk_pen_alpha for
   * it. Alpha is no longer the blocker: an alpha sent as pen state reads back
   * EXACTLY (c_pen_alpha answers 96 / 128 / 255 for the three values these
   * sites use, and op 80 is not composed into any frozen payload).
   *
   * THE BLOCKER THAT IS LEFT IS THE COLOUR, and alpha does not touch it. The
   * pen's colour field is a u16 RGB565 word and these sites' ink is the
   * SELECTION token in 8 bits — 80,140,255 (src/registry.c) — which is NOT an
   * RGB565 expansion: gfx_rgb565_from_rgba then gfx_rgb565_to_rgba answers
   * 82,142,255. So a pen-driven version of these five paints a different ink
   * and moves the RGB888 work buffer at EVERY pixel they cover: 5,322 byte
   * positions across the five (1,900 here; 1,516 at radial.c band_bezel; 738,
   * 734 and 434 at the three arcs), and 84 RGB222 panel bytes under the shipped
   * dither (47 bezel, 23 context arc, 14 battery arc, 0 for this 96-alpha ring
   * and the 128-alpha one) — measured by building both paths and comparing, not
   * inferred. The same is true of every OTHER site: the three tokens are host
   * palette values (registry.c lk_tokens_*_set, the Look page), so any pen
   * migration is byte-identical only for palettes whose inks happen to survive
   * RGB565 — which is not a property of the code.
   *
   * THE GATE, RE-MEASURED RATHER THAN QUOTED, because the old note here said no
   * committed golden could see this and that is now true of exactly ONE site.
   * A trial migration of all five goes RED in eight committed rows (both coarse
   * hashes plus the pack goldens). One at a time: this ring alone reddens four
   * (frame-golden-status' playing_refusal, pack-no-mount-golden,
   * pack-medallion, pack-medallion-fallback), the context arc below reddens
   * seven including home_clock, the unknown-battery arc reddens five. The two
   * the gate CANNOT see are the known-battery arc (no test arms battery_known,
   * so neither branch of the battery paints in a golden) and radial.c
   * band_bezel's flash ring (a golden never arms a tap flash, and
   * frame-golden-status' flash gate compares a LIVE core against a twin that
   * carries the same moved bytes). So for at least one of these five the gate
   * is not the evidence, and re-baselining must never be used to make the move
   * "pass". They stay on inline lk_cpaint_solid until the wire's pen colour
   * carries a colour that round-trips (an 888 pen colour op, or a palette
   * pinned to RGB565 expansions at the source — the second is a visible,
   * deliberate re-baseline the owner owns, not a silent one). */
  c_ring(&c->cc, LK_RADIAL_CX, LK_RADIAL_CY, (int)LK_RADIAL_BEZEL_OUT, 2,
         lk_cpaint_solid(tok(c, LK_TOKEN_SELECTION,
                             LEAFOS_STYLE_ACCENT_DIM_ALPHA)));
  (void)lk_medallion_draw(c);
}

static void lk_playing_ctrl(lk_core *c) {
  int scrub = lk_playing_scrub(c);
  int active = (int)LK_PLAYING_NONE;
  lk_playing_dividers(c);
  /* The accent follows the finger: the held wedge while scrubbing, else
   * the last touched wedge while its flash lives. A stale touch (no flash,
   * no scrub) highlights nothing — an accent with no finger behind it is
   * decoration. */
  if (scrub != 0 || c->flash_ticks > 0u)
    active = (int)c->play_touch;
  lk_playing_glyphs(c, active);
  /* LIKED, made visible (deliverable: the bottom hold must SHOW its result).
   * The wedge's flash says "the hold landed"; this mark says WHAT it landed on,
   * and it stays for as long as the current record is liked — a state, not a
   * moment. One 5x5 SELECTION pip in the bottom quadrant's outer corner, inside
   * the aperture and clear of the bottom transport glyph: geometry in a system
   * colour, the same rule the status band's play pip keeps.
   *
   * IT READS THE USER IMAGE (leafos_user.h), the same bit the hold writes and
   * the same bit the PLAYLIST screen's LIKED row counts: one store, one pip. It
   * used to read `playing_liked`, a crate-row bitset, which is why a like here
   * never showed up in the LIKED playlist. `lk_record_current` is -1 while no
   * record is NAMED, and then there is nothing to draw: an unnamed record is
   * not an unlike, it is an unknown, and painting "not liked" for it would be
   * the guess the model refuses. */
  {
    int32_t rec = lk_record_current(c);
    if (rec >= 0 && lk_liked(c, rec) != 0) {
      /* One op, not five. c_rect's box is inclusive-near/exclusive-far, so a
       * 5x5 at (LK_RADIAL_CX - 30, LK_RADIAL_CY + 92) is exactly the pixel set
       * the five inclusive-endpoint c_line rows covered: same ink, same
       * pixels, five fewer draws on the wire. */
      c_rect(&c->cc, LK_RADIAL_CX - 30, LK_RADIAL_CY + 92, 5, 5,
             lk_cpaint_solid(tok(c, LK_TOKEN_SELECTION,
                                 LEAFOS_STYLE_ACCENT_ALPHA)));
    }
  }
}

void lk_layer_gfx(lk_core *c) {
  const lk_screen_page *page;
  if (c == 0)
    return;
  if (c->reg.layers[0].visible == 0)
    return;
  /* PLAYING's FACE only (below the scrim): the panel silhouette and the one
   * centre medallion — the rotating cover at rest, the CD plate while a
   * rewind / fast-forward hold is live. Dividers and glyphs are controls
   * (lk_layer_ctrl). Only a page whose row carries a `gfx` hook has a face
   * here — HOME is the kestrel ring and BROWSE is the grid, and their rows
   * carry none, so the gfx face cannot cover either. The layer VISIBILITY
   * gate is here, in the layer, because the effect's own enable bit is a
   * host/config noun (the Disc tab and the dashboard both set it). */
  page = lk_page(c->screen);
  if (page != 0 && page->gfx != 0)
    page->gfx(c);
}

/* The PLAYING state row: PLAYING while the transport bit is set, PAUSED
 * otherwise. The label step (T2): the face is the Book both label steps
 * name, the size is LEAFOS_STYLE_TYPE_LABEL_EM_PX, and the ink is the INK
 * role — the TEXT slot at full alpha (LEAFOS_STYLE_INK_ALPHA is 255, so the
 * slot IS the resolved role; the text pipeline takes the opaque slot, never
 * an rgba). Pen x 59, baseline y 30, LEFT-aligned: the 48 px line sits in the
 * top-left corner lobe, left of the top chevron (ink starts at x 109) and
 * above the medallion (every inked pixel is at r > 88, measured). */
static void lk_playing_text_state(lk_core *c) {
  static const char k_playing[] = "PLAYING";
  static const char k_paused[] = "PAUSED";
  const char *s = c->playing != 0 ? k_playing : k_paused;
  int len = 0;
  lk_text_style_t st;
  while (s[len] != '\0')
    len += 1;
  st.tracking_q8 = 0;
  st.word_q8 = 0;
  st.align = LK_TEXT_ALIGN_LEFT;
  st.flags = 0;
  (void)lk_text_draw_styled(c, 59, 30, s, len,
                            LEAFOS_STYLE_TYPE_LABEL_EM_PX, 0,
                            (uint8_t)LK_TOKEN_TEXT, &st);
}

/* Format `secs` as m:ss (the clock's hand-rolled shape, no libc): mm never
 * exceeds one digit on the normalised track (LK_SEEK_MAX seconds is 4:15),
 * but the tens branch stays so a longer platform range cannot print a lie. */
static void fmt_mmss(char *buf, int secs) {
  int mm = secs / 60;
  int ss = secs % 60;
  int n = 0;
  if (mm >= 10)
    buf[n++] = (char)('0' + (mm / 10) % 10);
  buf[n++] = (char)('0' + mm % 10);
  buf[n++] = ':';
  buf[n++] = (char)('0' + (ss / 10) % 10);
  buf[n++] = (char)('0' + ss % 10);
  buf[n] = '\0';
}

/* The PLAYING time row: elapsed / total on the ELEMENT's timeline, on a
 * translucent black tab in the bottom-right corner lobe. The track's LENGTH
 * is the element's noun (leafos_core.h media_pack — the platform owns the
 * file), so both numbers are seconds the host pushed in, rendered as m:ss.
 * An UNKNOWN total (the element has not reported a duration) renders as
 * `--:--`: the honest mark, never `0:00`, which would be an invented fact
 * about the track.
 *
 * The label-small step (T2): LEAFOS_STYLE_TYPE_LABEL_SMALL_EM_PX at the INK
 * role's slot. Pen x 136, baseline y 216, LEFT-aligned, on a black alpha-128
 * tab (x 132..184, y 203..220 — the scrim's own weight, the same rule the
 * touch scrim uses, never a fourth colour): the ~38 px line sits right of
 * the bottom transport glyph (ink ends at x 130) and below the medallion
 * (r > 88, measured), clear of the right glyph, the liked pip, both rims
 * and the status arcs. It is NOT beside the play/pause glyph — the old row
 * at pen x 60 sat between the liked pip and the transport glyph — and it is
 * not the status clock: the tick clock rides the item band (lk_layer_ind),
 * this row rides the element. Integer only, no heap, no float, no
 * tick-derived clock: the numbers are host-pushed state, laid out from a
 * stack buffer like every other row.
 *
 * The tab is gated on the TEXT: the layout below produces no runs with no
 * font bound, and a floating black box with no words is chrome, not status.
 * The gate keeps every unbound frame byte-identical to the stub era's
 * (test_core.c pins it) — the tab and the row appear together, with the
 * face that draws them. */
static void lk_playing_text_time(lk_core *c) {
  /* "59:59 / --:--" is the longest line this row prints (13 + NUL). */
  char buf[15];
  int elapsed = lk_media_position(c);
  int total = lk_media_duration(c);
  int len = 0;
  int runs;
  lk_text_style_t st;
  lk_rgba tab;
  fmt_mmss(buf, elapsed);
  while (buf[len] != '\0')
    len += 1;
  buf[len++] = ' ';
  buf[len++] = '/';
  buf[len++] = ' ';
  if (total < 0) {
    buf[len++] = '-';
    buf[len++] = '-';
    buf[len++] = ':';
    buf[len++] = '-';
    buf[len++] = '-';
    buf[len] = '\0';
  } else {
    fmt_mmss(buf + len, total);
    while (buf[len] != '\0')
      len += 1;
  }
  st.tracking_q8 = 0;
  st.word_q8 = 0;
  st.align = LK_TEXT_ALIGN_LEFT;
  st.flags = 0;
  runs = lk_text_layout_styled(c, buf, len, 136, 216,
                                LEAFOS_STYLE_TYPE_LABEL_SMALL_EM_PX, 0,
                                (uint8_t)LK_TOKEN_TEXT, &st);
  if (runs <= 0)
    return;
  tab.r = 0u;
  tab.g = 0u;
  tab.b = 0u;
  tab.a = 128u;
  c_rect(&c->cc, 132, 203, 52, 17, lk_cpaint_solid(tab));
  (void)lk_text_draw_styled(c, 136, 216, buf, len,
                            LEAFOS_STYLE_TYPE_LABEL_SMALL_EM_PX, 0,
                            (uint8_t)LK_TOKEN_TEXT, &st);
}

/* PLAYING's text pass, as ONE hook: the state row, then the element's time
 * row. The table carries a hook per screen, not per row, so the two rows are
 * one body here — and it is the SAME two calls in the SAME order the layer
 * made before the table existed. A screen whose row has no `text` hook draws
 * no rows, which is what every other page already did. */
static void lk_playing_text(lk_core *c) {
  lk_playing_text_state(c);
  lk_playing_text_time(c);
}

void lk_layer_text(lk_core *c) {
  const lk_screen_page *page;
  /* The page's text rows (T2 text layer), through the page's `text` hook —
   * today only PLAYING has one (the transport state and the
   * element's time, drawn through the MSDF pipeline
   * (lk_text_draw_styled — the same sampler every other verb uses, never a
   * second rasteriser or a bitmap font). The host binds the baked Book face
   * (the face both steps below name) plus its atlas past `__heap_base`
   * (`lk_wasm_text_bind` / `lk_wasm_atlas_bind`); an UNBOUND face lays out no
   * runs, so this layer draws nothing rather than garbage — the unbound
   * PLAYING frame is byte-identical to the stub era's (test_core.c pins it).
   *
   * The state row lives in the top-left lobe (pen x 59, baseline y 30); the
   * time row rides a translucent black tab in the bottom-right lobe (pen
   * x 136, baseline y 216). Centred rows cannot clear the medallion (r 88)
   * and the lobe walls at the same time — a 48 px line is longer than the
   * 88..118 band is wide along the diagonal. What the rows must clear, and
   * do: the medallion disc (every inked pixel is at r > 88), the four
   * quadrant glyphs (the state row sits left of the top chevron, the time
   * row right of the bottom transport glyph), the liked pip, the centre rim
   * (r 89..90) and the panel rim (r 118..119), and the screen chrome (the
   * back bar, the status arcs).
   * Integer only, no heap, no float: two stack buffers, one strlen-class loop
   * each. HOME's and BROWSE's text stays where it was: the ring's own hub +
   * sector labels (lk_layer_menu) and the status clock (lk_layer_ind) — this
   * layer paints nothing on those screens, and RISE only moves the rows with
   * the layer. */
  if (c == 0)
    return;
  if (c->reg.layers[1].visible == 0)
    return;
  page = lk_page(c->screen);
  if (page == 0 || page->text == 0)
    return;
  page->text(c);
}

/* A stub screen's face: the one centre composer (the medallion), nothing
 * else. The medallion IS the album art surface, so a stub with a bound cover
 * still shows the record — the screen chrome (back bar, status, hint) lives
 * in lk_layer_ind. No glyphs, no ring, no grid: the stub must not invent
 * affordances the router does not dispatch. */
static void stub_face(lk_core *c) { (void)lk_medallion_draw(c); }

/* The stub's name line: the registry row's own name, uppercased into a
 * stack buffer (the table is lowercase vocabulary; case is presentation),
 * centred in the hub at the label step capped at 14 — the same cap the HOME
 * hub keeps. Drawn only when the art is not showing: the composer owns
 * those pixels. */
static void stub_name(lk_core *c) {
  const char *src;
  char name[LK_SCREEN_NAME];
  int i, em, cap;
  lk_text_style_t st;
  if (c->screen >= c->reg.n_screens)
    return;
  if (c->cover_src != 0 && c->cover_stride >= LK_COLOR_W && c->cover_h > 0)
    return;
  src = c->reg.screens[c->screen].name;
  for (i = 0; i < (int)LK_SCREEN_NAME - 1 && src[i] != '\0'; i++) {
    char ch = src[i];
    name[i] = (ch >= 'a' && ch <= 'z') ? (char)(ch - 32) : ch;
  }
  name[i] = '\0';
  if (i == 0)
    return;
  em = LEAFOS_STYLE_TYPE_LABEL_EM_PX;
  if (em > 14)
    em = 14;
  cap = (em * LK_RADIAL_LABEL_CAP_Q8) >> 8;
  st.tracking_q8 = 0;
  st.word_q8 = 0;
  st.align = LK_TEXT_ALIGN_CENTRE;
  st.flags = 0;
  (void)lk_text_draw_styled(c, LK_RADIAL_CX, LK_RADIAL_CY + cap, name, i, em,
                            0, (uint8_t)LK_TOKEN_TEXT, &st);
}

void lk_layer_menu(lk_core *c) {
  const lk_screen_page *page;
  /* The menu's FACE (below the scrim), whichever page the core is on. The
   * screen-to-body mapping that used to be a five-branch chain HERE is now
   * the `menu` column of the generated page table (screens/generated/pages.h,
   * declared in src/screens/pages.json):
   *   HOME     the kestrel ring — medallion + six sectors (home_ring_face)
   *   BROWSE   the cursor grid (lk_browse_draw, browse.c)
   *   PLAYLIST the playlist list + its edit pane (lk_playlist_draw,
   *            src/screens_playlist.c)
   *   HISTORY  the session timeline (lk_history_draw, src/screens_history.c)
   *   SETTINGS the one centre composer (stub_face)
   * PLAYING's row carries no menu hook: its face is the CD face
   * (lk_layer_gfx). That absence is why the list screens never draw the centre
   * medallion under their rows — a list of rows IS the content, so the album
   * surface would be a second picture behind the text. Each screen module owns
   * its face; this layer only routes. Input has already moved the model by the
   * time this runs (lk_tick), so this body is pure composition. The layer is
   * gated on the menu flag: off leaves the backdrop, and the save/scene
   * round-trips pin exactly that. */
  if (c == 0)
    return;
  if (c->reg.layers[2].visible == 0)
    return;
  if (c->menu_polar == 0)
    return;

  page = lk_page(c->screen);
  if (page == 0 || page->menu == 0)
    return;
  page->menu(c);
}

void lk_layer_ctrl(lk_core *c) {
  const lk_screen_page *page;
  /* The controls pass (above the scrim): each page's own `ctrl` hook.
   *
   * A PAGE'S CONTROLS ARE GATED BY THE LAYER THAT DREW ITS FACE, and that is
   * a fact about the page, so the page declares it: a `gfx` face means the gfx
   * layer's visibility flag owns the controls (the dividers + glyphs ride
   * above a face the gfx layer owns), a `menu` face means the menu layer's
   * flag AND the polar-menu switch do (the hub name, the ring's labels). Both
   * gates are exactly the ones that were here before this pass; what changed
   * is that no screen id is named to choose between them. Same visibility
   * flags as the face passes, one layer at a time — a hidden layer hides its
   * controls too. */
  if (c == 0)
    return;
  page = lk_page(c->screen);
  if (page == 0 || page->ctrl == 0)
    return;
  if (page->face == LK_PAGE_FACE_GFX) {
    if (c->reg.layers[0].visible != 0)
      page->ctrl(c);
    return;
  }
  if (c->menu_polar == 0)
    return;
  if (c->reg.layers[2].visible == 0)
    return;
  page->ctrl(c);
}

/* ── The status line's free arc, per screen (clock frame) ─────────────────
 *
 * The three overlays below ride the item band TANGENTIALLY at the band's
 * mid radius (lk_status_band_pen, radial.c — the sector labels' own
 * machinery: mid radius, LK_RADIAL_LABEL_CAP_Q8 cap, lk_text_draw_styled
 * with an angle), never axis-aligned across the medallion. The angle is
 * per screen because the band's occupants differ:
 *
 *   HOME     17° clock (LK_STATUS_HOME_BAM): the back/browse boundary gap.
 *            The six sector words sit at 60° spacing; back and browse are
 *            the shortest labels, so their boundary gap is the widest, and
 *            17° sits inside it clear of the boundary spike (30° ± ~2°)
 *            and of both label edges. The only HOME string is the clock —
 *            the hint never arms on HOME (screens.c clears it there) and a
 *            refusal keeps the centre (below).
 *   PLAYING  65° clock (LK_STATUS_PLAYING_BAM): the right quadrant between
 *            the diagonal divider (45°) and the next glyph (90°). Clear of
 *            the top chevron and back bar (clock 0°), both corner text rows
 *            (upper- and lower-left lobes), the bottom transport glyph and
 *            the liked pip.
 *   BROWSE / HISTORY / PLAYLIST / SETTINGS: 180° clock
 *            (LK_STATUS_BOTTOM_BAM): the bottom arc, below the BROWSE grid
 *            (ends y 198), the HISTORY/PLAYLIST row blocks (end y ~156 /
 *            ~136) and every title, and above the bezel arcs (r 117).
 *
 * Transient vs persistent, and what gives: a refusal and the hint EXPIRE
 * (LK_REASON_TICKS / LK_HINT_TICKS); the clock does not. The persistent
 * clock must never sit on content, so it takes ONLY the free arc above —
 * and stays suppressed where a host cover owns the centre (D1: the tick is
 * the clock, and the cover suppresses it). A transient may cover content
 * only where there is truly no free arc: on HOME and PLAYING the longest
 * refusal ("SAVE UNREADABLE", 14 glyphs ≈ 39° of arc) fits no gap
 * without striking a sector word, a divider or a glyph, so there the
 * refusal keeps the centre — a transient refusal over art beats an
 * invisible refusal. Everywhere else (BROWSE, HISTORY, PLAYLIST,
 * SETTINGS) the bottom arc is empty, so the refusal rides the band too
 * and the centre stays clean on every screen that has room.
 *
 * Exposed for the gates (tests/test_layers.c reads the same placement the
 * layer draws, never a re-derivation): the angle, and whether the refusal
 * keeps the centre on this screen. */
int32_t lk_status_arc_bam(const lk_core *c) {
  if (c != 0 && c->screen == (uint8_t)LK_SCREEN_HOME)
    return (int32_t)LK_STATUS_HOME_BAM;
  if (c != 0 && c->screen == (uint8_t)LK_SCREEN_PLAYING)
    return (int32_t)LK_STATUS_PLAYING_BAM;
  return (int32_t)LK_STATUS_BOTTOM_BAM;
}

int lk_status_refusal_centre(const lk_core *c) {
  if (c == 0)
    return 0;
  return c->screen == (uint8_t)LK_SCREEN_HOME ||
         c->screen == (uint8_t)LK_SCREEN_PLAYING;
}

void lk_layer_ind(lk_core *c) {
  /* The always-available status band (owner directive 2026-11-01: clock,
   * play-state, volume and battery, on every screen).
   *
   * THE STUB'S COORDINATES WERE UNREACHABLE. It said "battery shell x 200..224,
   * y 8..18" and "clock row at (16, 8)" — rectangle corners on a round panel.
   * (16,8) is 152 px from the centre and the aperture is r = 120, so the clock
   * would have been cropped away by gyrfalcon's round clip and the battery with
   * it; neither could ever have appeared. The panel is a disc, so the status
   * band is a RING, and it lives where the geometry leaves room:
   *
   *   - CLOCK / REFUSAL / HINT, one status line on the item band's free
   *     arc (status_arc_bam above): tangential at the mid radius, em 11
   *     for the clock, em 9 for the refusal and the hint, fg token. The
   *     line used to print axis-aligned across the hub (CY + 22) — over
   *     the medallion art on HOME and PLAYING, through row 3 on HISTORY
   *     and PLAYLIST — and moved out for exactly that reason; a refusal
   *     keeps the centre only where no arc fits it (HOME, PLAYING).
   *   - PLAY-STATE, a short segment at 12 o'clock on the bezel's outer edge.
   *   - VOLUME, an arc from 12 o'clock CLOCKWISE, length = volume/255 of a half
   *     turn (180 deg), so full volume exactly reaches 6 o'clock.
   *   - BATTERY, an arc from 12 o'clock COUNTER-CLOCKWISE, length = level/100 of
   *     a quarter turn (90 deg). Unknown level draws the arc's OUTLINE and no
   *     fill — "I don't know" is a visible state, not a guess.
   *
   * Volume and battery run in opposite directions from the same origin, which is
   * what makes two arcs on one thin ring readable: they can never overlap, and
   * each grows away from 12 o'clock. Both sit at r 116..117, INSIDE the bezel's
   * 1 px outline at 118 and OUTSIDE the item ticks at 106..111, so nothing here
   * competes with the position ring. The rim (118..120) still paints nothing
   * (RADIAL_OS §3).
   *
   * Three colours, no exception: the arcs and the play mark are the SELECTION
   * token, the clock is the TEXT token, and the ground is whatever is already
   * there. Nothing in this layer blends.
   *
   * The clock is suppressed when a COVER owns the centre on any screen: the
   * hub/medallion IS the album (layers.c lk_medallion_draw) and a timestamp
   * printed over the artwork is noise, not status. */
  const int CX = LK_RADIAL_CX;
  const int CY = LK_RADIAL_CY;
  /* The arcs are 2 px thick and sit IN the bezel band (r 116..118), between
   * the slice band's outer edge and the aperture. One pixel was invisible on
   * a 240 px panel with a 2.6x aperture scale — owner report: "I can't see any
   * icons you claimed you added". Thickness is a WEIGHT, not a colour. */
  const int R_ARC = LK_RADIAL_BEZEL_OUT - 1; /* 117 */
  const int ARC_T = 2;
  const int32_t SLOT = (int32_t)LK_RADIAL_SLOT_BAM; /* 12 o'clock, y-down */
  int32_t span;
  int pct = 0;
  int charging = 0;
  int known;

  if (c == 0)
    return;
  if (c->reg.layers[3].visible == 0)
    return;

  /* ---- THE STATUS LINE, by priority ----
   * Three things want one slot, and the hub is the only band that ever
   * held two lines (RADIAL_OS §3) — until the centre collision moved them:
   * the line no longer prints axis-aligned across the medallion (over the
   * art on HOME and PLAYING, through row 3 on HISTORY and PLAYLIST), it
   * rides the item band tangentially on the free arc status_arc_bam names.
   * What each line SAYS, its size, its ink and its units are unchanged —
   * only the placement moved.
   *
   *   1. a REFUSAL   — urgent, and the only one that must not be missed
   *   2. the HOLD HINT — a teaching nudge for 2 s on a non-HOME screen
   *   3. the CLOCK   — the default
   *
   * Each is a different kind of information rather than a different word for
   * the same thing, so the order is by urgency, not by preference. Only one is
   * drawn; the persistent clock never sits on content (free arc or
   * suppression), and a transient covers content only where no arc is free
   * (a refusal on HOME or PLAYING keeps the centre). */
  /* ---- REFUSAL LINE: it REPLACES the clock while it lives ---- *
   * On the band where there is room (every screen but HOME and PLAYING);
   * in the centre where the longest refusal fits no free arc (HOME,
   * PLAYING): a transient refusal over art beats an invisible refusal.
   * Same em and ink as before — only the placement moved. A refusal that
   * cannot be drawn (no font bound) is not lost — `lk_reason`/
   * `lk_wasm_last_reason` still report it, which is why D1 asked for both. */
  if (c->reason_ticks > 0u && c->reason != (uint8_t)LK_REASON_NONE) {
    const char *why = lk_reason_text((int)c->reason);
    int len = 0;
    int px, py;
    uint16_t ang = 0;
    lk_text_style_t st;
    while (why[len] != '\0' && len < 31)
      len += 1;
    st.tracking_q8 = 0;
    st.word_q8 = 0;
    st.align = LK_TEXT_ALIGN_CENTRE;
    st.flags = 0;
    if (lk_status_refusal_centre(c) != 0) {
      (void)lk_text_draw_styled(c, CX, CY + 22, why, len,
                                LEAFOS_STYLE_TYPE_LABEL_SMALL_EM_PX, 0,
                                (uint8_t)LK_TOKEN_TEXT, &st);
    } else {
      lk_status_band_pen(lk_status_arc_bam(c),
                         LEAFOS_STYLE_TYPE_LABEL_SMALL_EM_PX, &px, &py, &ang);
      (void)lk_text_draw_styled(c, px, py, why, len,
                                LEAFOS_STYLE_TYPE_LABEL_SMALL_EM_PX, ang,
                                (uint8_t)LK_TOKEN_TEXT, &st);
    }
  }
  /* ---- BACK HINT: the 12 o'clock control, announced on the band ---- */
  else if (c->hint_ticks > 0u) {
    /* "BACK HIGH": every character is in the test fixture's A..P + space
     * set, so the gate can prove this line reaches pixels instead of trusting
     * it. HIGH means the top bezel: back lives at 12 o'clock now that
     * long-press no longer navigates (2026-11-06). */
    /* Tangential on the band's free arc (status_arc_bam), not across the
     * medallion: the same em and ink, only the placement moved. */
    static const char k_hint[] = "BACK HIGH";
    int px, py;
    uint16_t ang = 0;
    lk_text_style_t st;
    st.tracking_q8 = 0;
    st.word_q8 = 0;
    st.align = LK_TEXT_ALIGN_CENTRE;
    st.flags = 0;
    /* Dim: 128 alpha over the base reads as a hint, not as content. Alpha is
     * a WEIGHT, not a fourth colour — the same rule the bezel's unselected
     * ticks already use. */
    lk_status_band_pen(lk_status_arc_bam(c),
                       LEAFOS_STYLE_TYPE_LABEL_SMALL_EM_PX, &px, &py, &ang);
    (void)lk_text_draw_styled(c, px, py, k_hint, 9,
                              LEAFOS_STYLE_TYPE_LABEL_SMALL_EM_PX, ang,
                              (uint8_t)LK_TOKEN_TEXT, &st);
  }
  /* ---- clock: mm:ss from the tick index (the tick IS the clock, D1) ---- */
  /* Suppressed wherever a cover owns the centre: on HOME, PLAYING and the
   * stubs the medallion IS the album (layers.c lk_medallion_draw) — the
   * clock waits rather than printing over artwork. The clock itself never
   * sits on content either: it takes ONLY the band's free arc
   * (status_arc_bam), tangentially at the mid radius, so no glyph box
   * intersects the medallion disc or a list row band. Refusals and the hint
   * above still draw: a transient must be seen, the clock can wait. */
  else if (c->cover_src == 0) {
    char buf[8];
    uint32_t secs = c->tick / (uint32_t)(c->prof != 0 && c->prof->tick_hz > 0
                                             ? c->prof->tick_hz
                                             : 60u);
    uint32_t mm = secs / 60u;
    uint32_t ss = secs % 60u;
    int n = 0;
    lk_text_style_t st;
    /* Hand-rolled, no snprintf: this is firmware and the core has no libc. */
    if (mm > 99u)
      mm = 99u;
    if (mm >= 10u)
      buf[n++] = (char)('0' + (mm / 10u) % 10u);
    buf[n++] = (char)('0' + mm % 10u);
    buf[n++] = ':';
    buf[n++] = (char)('0' + (ss / 10u) % 10u);
    buf[n++] = (char)('0' + ss % 10u);
    st.tracking_q8 = 0;
    st.word_q8 = 0;
    st.align = LK_TEXT_ALIGN_CENTRE;
    st.flags = 0;
    /* 11 px is the clock's own row: no type step is 11 (the steps are
     * 9/12/13/16/22), so it stays a literal, pinned by
     * style-allowlist.json instead of being rounded to a step. Tangential
     * on the band's free arc — same size and ink, only the placement
     * moved. */
    {
      int px, py;
      uint16_t ang = 0;
      lk_status_band_pen(lk_status_arc_bam(c), 11, &px, &py, &ang);
      (void)lk_text_draw_styled(c, px, py, buf, n, 11, ang,
                                (uint8_t)LK_TOKEN_TEXT, &st);
    }
  }

  /* ---- play-state: a marker in the hub ----
   * It was a segment at 12 o'clock on the bezel, which was WRONG and invisible:
   * the bezel already paints one tick per item AT the bisectors, and item 0's
   * bisector for a two-sector ring IS 12 o'clock — so the mark landed exactly on
   * the selected tick and changed nothing measurable (531 px of arc with and
   * without it, measured). The hub is the band that owns "what is happening"
   * (RADIAL_OS §3) and it has room beside the clock, so the transport mark goes
   * there: a 5x5 accent square (CX-22..CX-18 by CY+19..CY+23 — five rows, five
   * columns, counted off the fill below, not off this sentence), present while
   * playing. PLAYING is exempt: its
   * transport state is the bottom quadrant's own glyph (pause bars vs play
   * triangle), so the pip would be the same information twice. */
  if (c->playing != 0 && c->screen != (uint8_t)LK_SCREEN_PLAYING) {
    c_rect(&c->cc, CX - 22, CY + 19, 5, 5,
           lk_cpaint_solid(tok(c, LK_TOKEN_SELECTION,
                               LEAFOS_STYLE_ACCENT_ALPHA)));
  }

  /* ---- the CONTEXT PARAMETER: 12 o'clock clockwise, half a turn at full ----
   *
   * This arc is whatever the wheel is driving right now (input.c
   * lk_apply_rotation), which is the whole point of a context-dependent control:
   * the same gesture, the same place on the panel, a different number.
   *
   *     HOME     volume
   *     PLAYING  seek
   *     BROWSE   nothing — the grid already IS the position display, so a
   *              second progress arc there would be the same information
   *              twice, in a band that has no room for it.
   *
   * Half a turn at full keeps the arc clear of the battery's quarter turn on the
   * other side of 12 o'clock. */
  {
    /* VOLUME IS THE DEFAULT, the context parameter BORROWS the arc while it is
     * being turned (LK_PARAM_TICKS). "Volume always available" and "context
     * dependent" are both owner requirements, and this is the one shape that
     * honours both with a single arc. */
    int param = c->volume;
    if (c->param_ticks > 0u && c->screen == (uint8_t)LK_SCREEN_PLAYING)
      param = (int)c->seek;
    if (param > 0) {
      span = (int32_t)((int64_t)LK_TURN * (int64_t)param) / (255 * 2);
      c_arc(&c->cc, CX, CY, R_ARC, ARC_T, (int)SLOT, (int)(SLOT + span),
            lk_cpaint_solid(tok(c, LK_TOKEN_SELECTION,
                                LEAFOS_STYLE_ACCENT_ALPHA)));
    }
  }

  /* ---- back control: fixed at 12 o'clock, every non-HOME screen ----
   * One 13x3 accent bar at the top bezel (x = CX-6..CX+6, three rows at
   * y = CY-118..CY-116 — R_ARC is the bezel's 117, so the bar starts one pixel
   * outside it), r 116..118: inside the aperture, in the bezel band, straddling
   * the reading
   * slot. It is the visible half of lk_screen_back; the hint names it for two
   * seconds after arrival, this bar stays for as long as back exists. Three
   * system colours only: SELECTION on BASE, geometry not tint. */
  if (c->screen != (uint8_t)LK_SCREEN_HOME) {
    c_rect(&c->cc, CX - 6, CY - (R_ARC + 1), 13, 3,
           lk_cpaint_solid(tok(c, LK_TOKEN_SELECTION,
                               LEAFOS_STYLE_ACCENT_ALPHA)));
  }

  /* ---- battery: 12 o'clock counter-clockwise, a quarter turn at 100% ---- */
  known = lk_battery(c, &pct, &charging);
  if (known == 0) {
    /* Unknown: a hollow quarter-arc, so the indicator still OCCUPIES its
     * place ("there is a reading to be had") without asserting a level.
     * SELECTION at 128: not the scrim role (that is BASE at 128) — a dimmer
     * state marker with no role, pinned by style-allowlist.json. */
    c_arc(&c->cc, CX, CY, R_ARC, ARC_T, (int)(SLOT - LK_TURN / 4), (int)SLOT,
          lk_cpaint_solid(tok(c, LK_TOKEN_SELECTION, 128)));
  } else {
    span = (int32_t)((int64_t)LK_TURN * (int64_t)pct) / (100 * 4);
    /* `c_arc` SWEEPS FORWARD from ang0 to ang1 (prims_ring.c: base is ang0 mod
     * a turn, span is (ang1 - ang0) mod a turn), so a "counter-clockwise" arc is
     * expressed by putting the SMALLER angle first, not by passing a
     * descending pair. Passing (SLOT, SLOT - span) draws (TURN - span), i.e. a
     * 270 deg sweep for a full battery instead of 90 — measured, then fixed. */
    c_arc(&c->cc, CX, CY, R_ARC, ARC_T, (int)(SLOT - span), (int)SLOT,
          lk_cpaint_solid(tok(c, LK_TOKEN_SELECTION,
                              LEAFOS_STYLE_ACCENT_ALPHA)));
    if (charging != 0) {
      /* Charging: a second, INNER stub at 12 o'clock. Same token, same width —
       * a weight difference, not a fourth colour. */
      c_line(&c->cc, CX - 3, CY - (R_ARC - 2), CX, CY - (R_ARC + 1),
             lk_cpaint_solid(tok(c, LK_TOKEN_SELECTION,
                                 LEAFOS_STYLE_ACCENT_ALPHA)));
    }
  }
}