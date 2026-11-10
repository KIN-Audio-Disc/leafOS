/* screens/playing/page.c — PLAYING's page: the transport face, its controls and
 * its two text rows.
 *
 * ── THIS FILE IS A MOVE, NOT A REWRITE ────────────────────────────────────
 *
 * docs/SCREEN.md, "Move one page at a time", second of three: PLAYING's page
 * leaves src/layers.c for its own directory, cut out BYTE FOR BYTE. Every
 * committed frame hash is unmoved, which is the whole proof that this is a
 * move and not a redraw.
 *
 * WHAT MOVED, AND FROM WHERE (`git show <parent>:src/layers.c`, the line
 * numbers this file's own commit cites):
 *   the section comment        <- src/layers.c:170-223
 *   lk_playing_dividers        <- src/layers.c:224-250
 *   playing_tri                <- src/layers.c:251-270
 *   lk_playing_glyphs          <- src/layers.c:271-306
 *   lk_playing_gfx             <- src/layers.c:388-452  (was lk_playing_face)
 *   lk_playing_ctrl            <- src/layers.c:453-490
 *   lk_playing_text_state      <- src/layers.c:511-538
 *   fmt_mmss                   <- src/layers.c:539-577
 *   lk_playing_text_time       <- src/layers.c:578-623
 *   lk_playing_text            <- src/layers.c:624-632
 *
 * ── THE PAGE'S HOOKS ARE ITS OWN SYMBOLS ──────────────────────────────────
 *
 * `lk_playing_gfx`, `lk_playing_ctrl` and `lk_playing_text` are the PLAYING
 * row's `gfx`, `ctrl` and `text` hooks in src/screens/pages.json, so the table
 * in screens/generated/pages.h names THIS file's functions instead of static
 * bodies of src/layers.c, which declares them (it is the one TU that includes
 * the table). The interface is docs/SCREEN.md's one struct, `lk_screen_page`,
 * unchanged: these are three of its five `void (lk_core *)` slots, and the
 * face moved from the `menu` shape to the `gfx` slot it already filled —
 * nothing was widened, and there is no second registration shape.
 *
 * The face renamed `lk_playing_face` -> `lk_playing_gfx` because the row's
 * slot is `gfx`: the symbol now says which hook it fills.
 *
 * ── WHAT THE PAGE OWNS ────────────────────────────────────────────────────
 *
 * The page draws only its own cells: the panel rim, the dividers, the four
 * glyphs, the liked pip and the two rows. The medallion (and the CD plate on a
 * scrub) is the shared composer, src/layers.c lk_medallion_draw, which stays
 * there because three screens call it. The wash, the scrim, the bezel and the
 * status band are the layout's (src/screens/layout.c).
 *
 * Integer only, allocation-free, no clock in the draw path (AGENTS.md §2).
 */
#include "leafos_core.h"

/* The LIKED store the pip reads (v0.16.1): one store, one pip. */
#include "leafos_user.h"

/* The polar geometry (LK_RADIAL_CX/CY, LK_RADIAL_BEZEL_OUT). Two directories
 * up: this file lives in src/screens/playing/ and radial.h is src/, and `src/`
 * is deliberately NOT on the include path of every target (a quoted include is
 * resolved beside the including file, the same reason src/screens/layout.c
 * writes "../radial.h"). */
#include "../../radial.h"

/* ── THE PAGE'S OWN CURSOR READBACK (docs/SCREEN.md, 'The cursor') ─────────
 *
 * PLAYING is one of the two screens whose cursor IS the legacy field: the
 * shared readback's answer for this row was the fall-through `c->selection`
 * (its declaration is LK_PARAM_SEEK, so neither the ring branch nor the grid
 * branch could reach it). The readback moves onto the page the encoding
 * already belongs to, and the answer does not change: `c->selection`, the int
 * the save blob persists (src/save.c, as i16), returned as it is stored. No
 * new field, no re-encoding, nothing drawn. */
int32_t lk_playing_cursor_readback(const lk_core *c) {
  return c == 0 ? 0 : c->selection;
}

/* One system colour (LK_TOKEN_*) at `alpha`, read from the registry row.
 *
 * A LOCAL COPY OF src/layers.c's `tok`, and the same precedent that file's own
 * comment argues for src/screens/layout.c: radial.c's `token()` is static to
 * that unit, and the alternative — exporting a four-line struct fill — would
 * make a renderer internal part of the library surface. There is still ONE
 * palette row; this reads it, it does not copy it. The original stays in
 * src/layers.c because the shared composer (lk_medallion_draw, medallion_rim)
 * reads it there too. */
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
   * was reported invisible on the panel (screens/layout.c lk_layer_ind: the
   * same complaint about the arcs) and 2 px still read as a hairline next to
   * the 6 px glyph bars. */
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

void lk_playing_gfx(lk_core *c) {
  /* FACE only (below the scrim): the panel silhouette, then the medallion.
   * Dividers and glyphs are controls — lk_playing_ctrl, above the scrim. */
  /* The panel rim: a quiet 2 px ring at the aperture edge (r 118..119), so
   * the 240 px circle reads as a device silhouette with the plate gone. It
   * is drawn FIRST, on every PLAYING frame, rest or scrub. SELECTION at 96,
   * the same quiet weight as the bezel's own outline (radial.c band_bezel):
   * a system token, never a fourth colour, and PLAYING-only — HOME and
   * BROWSE never reach this body. */
  /* NOT ON THE PEN, AND MEASURED RATHER THAN ASSUMED — RE-MEASURED AT THE
   * 0.9.0 PIN. This ring, the three arcs in screens/layout.c lk_layer_ind and
   * radial.c's band_bezel are the only paint sites in this tree that feed a
   * STROKING verb,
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

void lk_playing_ctrl(lk_core *c) {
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
void lk_playing_text(lk_core *c) {
  lk_playing_text_state(c);
  lk_playing_text_time(c);
}
