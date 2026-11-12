/* screens/playing/page.c — PLAYING's page: the whole picture, in ONE draw().
 *
 * ── PLAYING IS ONE HOOK NOW ───────────────────────────────────────────────
 *
 * The row in src/screens/table.h names `draw: lk_playing_draw` and nothing
 * else: the `gfx`, `ctrl` and `text` slots PLAYING used to fill are GONE from
 * its row (the slots stay in the struct for the screens that have not moved),
 * and `lk_draw` runs this one function and closes the sketch's segment. The
 * order below is the frame's, which is what the five passes could not say:
 *
 *   wash → cover → panel rim + centre → scrim → dividers, glyphs, pip →
 *   the two rows → the status band
 *
 * docs/SCREEN.md, 'the interface, one struct' (the PLAYING paragraph),
 * carries the argument for that order and for what is deliberately still on
 * the canvas; this file carries the picture.
 *
 * ── WHAT MOVED, AND WHAT DID NOT ──────────────────────────────────────────
 *
 * Nothing was redrawn from memory: the bodies below are the bodies PLAYING
 * shipped (src/layers.c's lk_playing_face/lk_playing_ctrl, which the
 * page-files change cut out byte for byte). THIS change gave them one draw()
 * and changed three emissions to sketch verbs:
 *
 *   the panel rim     c_ring          → lk_stroke + lk_ring
 *   the glyph bars    c_rect          → lk_fill + lk_box
 *   the liked pip     c_rect          → lk_fill + lk_box
 *   the CD plate      c_cd_disc       → op 11, in src/cd.c lk_cd_draw
 *
 * and left one thing where it was, on purpose: the 1-px strokes (the twelve
 * divider lines and the glyph marks) are still c_line, because the wire's only
 * line op carries its colour as a frozen RGB565 word and no alpha (`line`, op
 * 5). tests/test_playing_parity.c measures what migrating them would cost —
 * 252 work-buffer positions and 22 panel bytes on a resting frame — which is a
 * visible ink drift, not a port, so they wait for an 8-bit line verb. The text
 * rows stay on the MSDF façade (lk_text_draw_styled / _shadowed): that fork is
 * the owner's to decide.
 *
 * ── WHY THE SUBSTRATE CHANGE MOVES NO PIXEL ───────────────────────────────
 *
 * `fill`/`stroke` carry a u16 RGB565 word, which is lossy against an 8-bit
 * token — so lk_stroke and lk_fill emit `pen_rgb888` (83) over that half and
 * `pen_alpha` (80) for the coverage, and the paint the executor builds is the
 * one lk_cpaint_solid built (leafos_sketch.h). The ring, the rects and the
 * medallion are therefore byte-identical to the canvas calls they replace,
 * which is what the parity row proves pixel by pixel rather than asserting.
 *
 * Integer only, allocation-free, no clock in the draw path (AGENTS.md §2).
 */
#include "leafos_core.h"

/* The LIKED store the pip reads (v0.16.1): one store, one pip. */
#include "leafos_user.h"

/* The sketch verbs the face and the rects draw with. */
#include "leafos_sketch.h"

/* The polar geometry (LK_RADIAL_CX/CY, LK_RADIAL_BEZEL_OUT). Two directories
 * up: this file lives in src/screens/playing/ and radial.h is src/, and `src/`
 * is deliberately NOT on the include path of every target (a quoted include is
 * resolved beside the including file, the same reason src/screens/layout.c
 * writes "../radial.h"). */
#include "../../radial.h"

/* The chrome this page CALLS in its own order: wash, the 1:1 art site and the
 * scrim (src/screens/layout.c). */
#include "../layout.h"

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
 * palette row; this reads it, it does not copy it. */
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

/* ── THE FOUR DIVIDERS: STILL ON THE CANVAS, AND THE MEASUREMENT WHY ───────
 *
 * The quadrant boundaries are the diagonals: clock +-45 and +-135 deg, i.e.
 * panel directions (+-1,+-1). Inner end just outside the medallion
 * (63 * sqrt(2) ~= 89.1 > 88), outer end just inside the aperture
 * (83 * sqrt(2) ~= 117). 3 px: two offset copies, because a 1 px diagonal was
 * reported invisible on the panel (screens/layout.c lk_layer_ind: the same
 * complaint about the arcs) and 2 px still read as a hairline next to the
 * 6 px glyph bars.
 *
 * THESE TWELVE LINES ARE THE ONE PART OF PLAYING'S PICTURE THE WIRE CANNOT
 * CARRY. The only line op is `line` (5), whose colour is an RGB565 word with
 * no `pen_rgb888` companion and no alpha field, and the SELECTION token
 * (80,140,255) does not survive the round trip: it lands as (82,142,255). With
 * the shipped RGB222 error-diffusion the green shift flips the dither decision
 * at one Bayer cell in four rows, so the frame does not merely read 2/255
 * darker — 22 panel bytes of every PLAYING frame move with it
 * (tests/test_playing_parity.c measures both numbers, and classifies every one
 * of them). A refactor may not repaint the panel, so the lines stay here until
 * the wire has a line verb that carries an 8-bit ink. */
static void lk_playing_dividers(lk_core *c) {
  static const int8_t k_dir[4][2] = {{1, -1}, {1, 1}, {-1, 1}, {-1, -1}};
  const lk_cpaint ink =
      lk_cpaint_solid(tok(c, LK_TOKEN_SELECTION, LEAFOS_STYLE_ACCENT_ALPHA));
  int q;
  int w;
  for (q = 0; q < 4; q++) {
    int dx = (int)k_dir[q][0];
    int dy = (int)k_dir[q][1];
    for (w = 0; w < 3; w++)
      c_line(&c->cc, LK_RADIAL_CX + dx * 63 + w, LK_RADIAL_CY + dy * 63,
             LK_RADIAL_CX + dx * 83 + w, LK_RADIAL_CY + dy * 83, ink);
  }
}

/* One filled triangle pointing right (apex) from a vertical side: rows
 * y0..y1, side at xs, apex at (xs + w, (y0 + y1) / 2). `flip` mirrors it to
 * point left. A horizontal c_line per row — a stroke, so it stays on the
 * canvas with the dividers above and for the same reason. */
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

/* ── A FILLED RECT, IN EITHER DOOR ─────────────────────────────────────────
 *
 * The bars and the liked pip are RECTANGLES, and a rectangle is one of the two
 * shapes the wire carries in EXACT 8-bit ink: `pen_rect` (81) in the fill pen,
 * with op 83 putting the exact triple back over `stroke`'s lossy 565 word and
 * op 80 the coverage. So the shipped frame draws them with lk_fill + lk_box —
 * and `via_canvas` is how tests/test_playing_parity.c runs the SAME placements
 * through the call they replaced, so the equality is measured rather than
 * claimed. It selects a door and nothing else: no geometry, no ink, no order
 * depends on it, and no row reads it from core state. */
static void playing_rect(lk_core *c, int x, int y, int w, int h, lk_rgba ink,
                         int via_canvas) {
  if (via_canvas != 0) {
    c_rect(&c->cc, x, y, w, h, lk_cpaint_solid(ink));
    return;
  }
  (void)lk_fill(c, ink);
  (void)lk_box(c, (int16_t)x, (int16_t)y, (uint16_t)w, (uint16_t)h);
}

/* The four quadrant glyphs, one ink each: the touched quadrant's glyph carries
 * the SELECTION token while the touch is fresh, the other three stay TEXT.
 * Geometry, not tint, is what separates them — the accent is the active
 * quadrant's. The backs of each shape are the panel's: top is the back chevron
 * at 12 o'clock, bottom the transport (pause bars while playing, the play
 * triangle while paused), right next, left previous. */
static void lk_playing_glyphs(lk_core *c, int active, int via_canvas) {
  const lk_rgba text = tok(c, LK_TOKEN_TEXT, LEAFOS_STYLE_INK_ALPHA);
  const lk_rgba sel =
      tok(c, LK_TOKEN_SELECTION, LEAFOS_STYLE_ACCENT_ALPHA);
  const lk_rgba top = active == (int)LK_PLAYING_BACK ? sel : text;
  const lk_rgba bottom = active == (int)LK_PLAYING_PLAY ? sel : text;
  const lk_rgba right = active == (int)LK_PLAYING_NEXT ? sel : text;
  const lk_rgba left = active == (int)LK_PLAYING_PREV ? sel : text;
  /* TOP: the back chevron, pointing at 12 o'clock, centred on the quadrant's
   * mid radius (~102): apex (120,14), wings to (109,25)/(131,25) — a 22x12
   * ink box, tripled one pixel down twice for the same weight as the bars. */
  c_line(&c->cc, 120, 14, 109, 25, lk_cpaint_solid(top));
  c_line(&c->cc, 120, 14, 131, 25, lk_cpaint_solid(top));
  c_line(&c->cc, 120, 15, 109, 26, lk_cpaint_solid(top));
  c_line(&c->cc, 120, 15, 131, 26, lk_cpaint_solid(top));
  c_line(&c->cc, 120, 16, 109, 27, lk_cpaint_solid(top));
  c_line(&c->cc, 120, 16, 131, 27, lk_cpaint_solid(top));
  /* BOTTOM: the transport, centred on (120,222). Playing draws pause bars
   * (two 6x21 fills with a 6 px gap the ground shows through); paused draws
   * the play triangle over the same 110..130 span. */
  if (c->playing != 0) {
    playing_rect(c, 111, 212, 6, 21, bottom, via_canvas);
    playing_rect(c, 123, 212, 6, 21, bottom, via_canvas);
  } else {
    playing_tri(c, 110, 212, 232, 20, 0, lk_cpaint_solid(bottom));
  }
  /* RIGHT: next — bar plus right-pointing triangle, ink 210..230. */
  playing_rect(c, 225, 110, 6, 21, right, via_canvas);
  playing_tri(c, 210, 110, 130, 15, 0, lk_cpaint_solid(right));
  /* LEFT: previous — the mirror, ink 10..30. */
  playing_rect(c, 10, 110, 6, 21, left, via_canvas);
  playing_tri(c, 30, 110, 130, 15, 1, lk_cpaint_solid(left));
}

/* ── THE PANEL RIM: THE DEVICE SILHOUETTE, ON THE PEN ──────────────────────
 *
 * A quiet 2 px SELECTION ring at r 118..119, drawn on every PLAYING frame,
 * rest or scrub, so the 240 px circle reads as a device silhouette with the CD
 * plate gone. It was the last paint in this tree that `draw.pen-migrate` could
 * not move: the pen carried RGB565 and the ring's ink is the 8-bit SELECTION
 * token. That blocker is GONE — `pen_rgb888` (83) over the enable's 565 half
 * is the exact triple and `pen_alpha` (80) is the 96 — so the ring is
 * lk_stroke + lk_ring and the executor hands c_ring exactly the paint
 * lk_cpaint_solid built (include/leafos/leafos_sketch.h). Played back on the
 * shipped palette the pixels are identical; the parity row holds them to it. */
static void playing_rim(lk_core *c) {
  (void)lk_stroke(c,
                  tok(c, LK_TOKEN_SELECTION, LEAFOS_STYLE_ACCENT_DIM_ALPHA),
                  2u);
  (void)lk_ring(c, (int16_t)LK_RADIAL_CX, (int16_t)LK_RADIAL_CY,
                (uint16_t)LK_RADIAL_BEZEL_OUT);
}

/* ── THE CONTROLS PASS: dividers, glyphs and the LIKED pip ─────────────────
 *
 * The accent follows the finger: the held wedge while scrubbing, else the last
 * touched wedge while its flash lives. A stale touch (no flash, no scrub)
 * highlights nothing — an accent with no finger behind it is decoration.
 *
 * THE PIP IS ONE STORE, ONE MARK. It says WHAT the bottom hold landed on, and
 * it stays for as long as the current record is liked — a state, not a moment.
 * One 5x5 SELECTION rectangle in the bottom quadrant's outer corner, inside
 * the aperture and clear of the bottom transport glyph. It reads the USER
 * IMAGE (leafos_user.h), the same bit the hold writes and the same bit the
 * PLAYLIST screen's LIKED row counts. `lk_record_current` is -1 while no
 * record is NAMED, and then there is nothing to draw: an unnamed record is not
 * an unlike, it is an unknown, and painting "not liked" for it would be the
 * guess the model refuses. */
static void playing_controls(lk_core *c, int via_canvas) {
  int scrub = lk_playing_scrub(c);
  int active = (int)LK_PLAYING_NONE;
  lk_playing_dividers(c);
  if (scrub != 0 || c->flash_ticks > 0u)
    active = (int)c->play_touch;
  lk_playing_glyphs(c, active, via_canvas);
  {
    int32_t rec = lk_record_current(c);
    if (rec >= 0 && lk_liked(c, rec) != 0)
      playing_rect(c, LK_RADIAL_CX - 30, LK_RADIAL_CY + 92, 5, 5,
                   tok(c, LK_TOKEN_SELECTION, LEAFOS_STYLE_ACCENT_ALPHA),
                   via_canvas);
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
 * and the status arcs.
 *
 * THE TAB IS THE ROW'S OWN GROUND, so it stays on the canvas with the row: a
 * text run and the plate it sits on are one drawing (and the text is still the
 * MSDF façade's — putting the tab on the wire here would split one row across
 * two substrates and buy nothing but a segment boundary). The tab is gated on
 * the TEXT: the layout produces no runs with no font bound, and a floating
 * black box with no words is chrome, not status. */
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

/* PLAYING's text pass, as ONE body: the state row, then the element's time
 * row — the SAME two calls in the SAME order the layer made before the page
 * table existed, and now called by the page's own draw() instead of by
 * lk_layer_text. The text rows do not move to the wire in this change: the
 * MSDF façade is the owner's fork (leafos.text-blit-on-wire), so both the
 * shipped draw() and the parity test's reference painter call THIS. */
void lk_playing_text(lk_core *c) {
  lk_playing_text_state(c);
  lk_playing_text_time(c);
}

/* ── PLAYING's ONE draw: the whole picture, top to bottom ─────────────────
 *
 *   wash           the layout's backdrop (theme BASE, one rect)
 *   cover          the layout's 1:1 art site — a no-op on PLAYING by the
 *                  layout's own row (k_screen_cover is all zeroes: PLAYING's
 *                  art reaches the panel as the centre medallion), CALLED
 *                  rather than omitted so the page's chrome sequence is the
 *                  frame's and not a subset of it chosen here
 *   rim            the panel silhouette, one stroked ring (lk_stroke + lk_ring)
 *   centre         the shared composer (src/layers.c lk_medallion_draw): the
 *                  rotating cover, the mounted pack's medallion, the CD plate
 *                  while a hold is live (op 11, through src/cd.c), or the
 *                  dark disc + rim + pip. It opens and closes its own
 *                  segments; the last one must land BEFORE the scrim
 *   scrim          the layout's touch scrim, OVER the face
 *   controls       the four dividers, the four glyphs and the LIKED pip
 *   rows           the transport state and the element's time (the façade)
 *   status band    lk_layer_ind: the clock/refusal, the battery arc, the seek
 *                  arc this row declares — the shapes as sketch ops, closed by
 *                  the band's own flush (src/screens/layout.c)
 *
 * ORDER IS THE INTERACTION CONTRACT. The scrim composites OVER the face and
 * UNDER the controls (docs/INTERACTION.md §4c: a touch dims what it is about
 * to change, never the labels that name it), so the face's segment is closed
 * before lk_layout_scrim — and the controls' segment is closed before the rows
 * and the band, because a glyph or a pip left as an open op would execute on
 * top of the status band at the frame's end.
 *
 * THE LAYER GATES ARE THE SAME TWO THE PASSES CARRIED. `layers[0]` owns the
 * face AND its controls (that is the row's `face = LK_PAGE_FACE_GFX`), and
 * `layers[1]` owns the text rows; with either hidden this page draws the wash,
 * the scrim and the status band, which is the frame the layer switches pinned
 * before the port. The menu layer's flag and the polar switch own nothing here
 * — PLAYING's row names no `menu` hook, and never did. */
void lk_playing_draw(lk_core *c) {
  int face_on;
  int rows_on;
  if (c == 0)
    return;
  face_on = c->reg.layers[0].visible != 0;
  rows_on = c->reg.layers[1].visible != 0;

  lk_layout_wash(c);
  lk_layout_cover(c);

  if (face_on) {
    playing_rim(c);
    (void)lk_medallion_draw(c);
  }

  lk_layout_scrim(c);

  if (face_on) {
    playing_controls(c, 0);
    /* The controls become pixels here, under the rows and the band. */
    (void)lk_sketch_flush(c);
  }

  if (rows_on)
    lk_playing_text(c);

  lk_layer_ind(c);
}

/* ── THE PARITY TEST'S REFERENCE PAINTER (tests/test_playing_parity.c) ─────
 *
 * These two are the emission PLAYING shipped before this port, kept callable
 * for EXACTLY one comparison: the test runs them and lk_playing_draw over the
 * same core and the same model and diffs the frames pixel by pixel. No row
 * names them any more (PLAYING's row is `draw`), nothing in the shipped frame
 * path calls them, and they are frozen — the point of the reference is that it
 * does not move when the port does. When the legacy layer passes are deleted
 * (leafos.screens-last-legacy-pass) they go with them, and the parity row with
 * its reason. */
void lk_playing_gfx(lk_core *c) {
  if (c == 0)
    return;
  c_ring(&c->cc, LK_RADIAL_CX, LK_RADIAL_CY, (int)LK_RADIAL_BEZEL_OUT, 2,
         lk_cpaint_solid(tok(c, LK_TOKEN_SELECTION,
                             LEAFOS_STYLE_ACCENT_DIM_ALPHA)));
  (void)lk_medallion_draw(c);
}

void lk_playing_ctrl(lk_core *c) {
  if (c == 0)
    return;
  playing_controls(c, 1);
}
