/* layout.c — the chrome every screen gets, drawn once (LEAFOS S2, docs/SCREEN.md).
 *
 * ── THIS FILE IS A MOVE, NOT A REWRITE ────────────────────────────────────
 *
 * SCREEN.md's migration, step 2 ("Hoist the layout"): the five pieces of frame
 * chrome that every screen gets were drawn inline in two files, in the middle
 * of two functions that also do other work. They are hoisted here verbatim, and
 * the frame is byte-identical — every committed golden hash unmoved, which is
 * the whole proof that this is a refactor and not a redraw.
 *
 * Each piece names the file:line it came FROM, so the move is checkable rather
 * than trusted (`git show f03db7a:src/draw.c`, `git show f03db7a:src/layers.c`):
 *
 *   1/5  WASH         lk_layout_wash    <- src/draw.c:452-463   (in lk_draw)
 *   2/5  COVER        lk_layout_cover   <- src/draw.c:56-101    (the capability
 *                                        row + screen_shows_cover)
 *                                        <- src/draw.c:464-472  (the draw site)
 *   3/5  SCRIM        lk_layout_scrim   <- src/draw.c:480-490
 *                     lk_scrim_alpha    <- src/draw.c:359-376  (the alpha curve)
 *   4/5  BEZEL        lk_layout_bezel   <- src/layers.c:1109-1121 (in lk_layer_ind)
 *   5/5  STATUS BAND  lk_layer_ind      <- src/layers.c:829-1150 (the band's
 *                                        placement policy, lk_status_arc_bam /
 *                                        lk_status_refusal_centre, and the band
 *                                        body itself)
 *        (support)   tok (static)      <- src/layers.c:61-88    (the palette
 *                                        reader the band calls — a local copy,
 *                                        not an export, per the note there)
 *
 * WHAT DID NOT MOVE, AND WHY IT STILL DECIDES THE FRAME: the ORDER. lk_draw
 * still sequences the passes, because the page hooks run BETWEEN them and the
 * scrim's position is an interaction decision, not a drawing one — it sits
 * above the page's face and below its controls (docs/INTERACTION.md §4c). So
 * the layout owns WHAT each chrome piece is; lk_draw owns WHEN, in one list you
 * can read top to bottom.
 *
 * The bezel is drawn from inside the status band, at exactly the point it was
 * always drawn (above the context arc, below the battery arc): hoisting it into
 * its own verb must not reorder two overlapping strokes, or a golden moves.
 *
 * ── THE BAND IS ON THE WIRE, AND BOTH CALLERS USE THE SAME BODY ────────────
 *
 * Every shape below the status line — the bezel bar, the play-state pip, the
 * parameter arc, the battery arc and the charging stub — is a SKETCH OP now
 * (include/leafos/leafos_sketch.h): `lk_fill` + `lk_box` (81) for the two
 * boxes, `lk_stroke` + `lk_arc` (73/83/80/76) for the two arcs and `lk_line`
 * (5) for the stub. ONE body, TWO callers: HOME's `draw` hook and the five
 * legacy passes (src/draw.c). There is no second bezel and no second arc —
 * the geometry is written once — and the segment is closed by the flush at the
 * end of lk_layer_ind, which is the band's last act in either arm and the seam
 * the sketch header describes. The ops therefore land where the canvas calls
 * they replaced landed, which is why the five-passes arm is byte-identical:
 * this file changed the SUBSTRATE of the band, not one pixel of it.
 *
 * THAT IS THE ONE PLACE src/draw.c's NOTE NEEDS READING A SECOND TIME. "No op
 * is emitted, no segment is opened and no flush runs on a screen without a
 * `draw`" stays true of the five PASSES, which are unchanged and still reach
 * no sketch verb; the BAND is not one of the passes, it is this file, and it
 * emits ops for both callers because there is one implementation of it. The
 * pixels are what the hashes above hold, and they did not move.
 *
 * WHAT DID NOT MOVE TO THE WIRE, and why: the status LINE (refusal, hint,
 * clock) is a text run and text goes on the wire in its own change
 * (`leafos.text-blit-on-wire` — op 6 needs the font-resource machine), and the
 * wash, the cover site and the scrim stay canvas calls because they are the
 * frame's backdrop and its z-order seam, not band furniture.
 *
 * Integer only, allocation-free, no clock in the draw path (AGENTS.md §2).
 */
#include "leafos_core.h"

#include "layout.h"
/* The sketch verbs the band's shapes are emitted with (lk_fill/lk_stroke/
 * lk_box/lk_arc/lk_line) and lk_sketch_flush, the seam that lands them. */
#include "leafos_sketch.h"
/* The polar geometry the bezel and the status band are placed with
 * (LK_RADIAL_CX/CY, LK_RADIAL_BEZEL_OUT, LK_RADIAL_SLOT_BAM, LK_STATUS_*_BAM,
 * lk_status_band_pen). One directory up: this file lives in src/screens/ and
 * radial.h is src/, and `src/` is deliberately NOT on the include path of
 * every target (a quoted include is resolved beside the including file, so
 * src/draw.c writes "radial.h" and this file has to say where it is). */
#include "../radial.h"

/* ── 1/5  WASH ────────────────────────────────────────────────────────────
 *
 * FROM src/draw.c:452-463: the backdrop block inside lk_draw, plus the
 * `lk_rgba bgwash` it declared. Same token reads, same 240x240 c_rect, same
 * place in the frame. */
void lk_layout_wash(lk_core *c) {
  lk_rgba bgwash;
  if (c == 0)
    return;
  /* Backdrop wash, then layers, then quantise. SOLID, by directive
   * (2026-10-31, LEAFOS no gradient): the device frame is one flat BASE
   * colour (LK_TOKEN_BASE — the Look's `base` role, slot 1). The old
   * `lk_cpaint_gradient(bgwash, {24,32,72,255}, 1)` put a
   * second, unthemeable colour system under every screen; a gradient is not a
   * palette entry a 64-colour panel can express, so it is gone rather than
   * retuned. Nothing else in this frame is decorative paint. */
  bgwash.r = c->reg.tokens.bg_r;
  bgwash.g = c->reg.tokens.bg_g;
  bgwash.b = c->reg.tokens.bg_b;
  bgwash.a = 255;
  c_rect(&c->cc, 0, 0, 240, 240, lk_cpaint_solid(bgwash));
}

/* ── 2/5  COVER ───────────────────────────────────────────────────────────
 *
 * FROM src/draw.c:56-101 — the k_screen_cover capability row and
 * screen_shows_cover, both static in draw.c and used by nothing but the draw
 * site below — and src/draw.c:464-472, the draw site itself, inside lk_draw.
 *
 * The row travels with the site because "which screen shows 1:1 art" IS the
 * question the site asks; leaving it behind would mean the layout calling back
 * into the frame writer for a policy. The cover's bytes, stride, row band and
 * medallion are still draw.c's (there is no copy here, and none was added). */
/* Which screens carry the FULL-frame cover art. The registry's screen rows
 * (registry.c, lk_screen_desc) express a name, a layer window and an entry
 * transition — they do NOT carry "this screen shows art" today, so that
 * capability is a committed data row here and the draw site reads the row
 * rather than hardcoding `screen == LK_SCREEN_PLAYING`. HOME is the kestrel
 * ring
 * and does NOT blit the whole cover: since the sp_rays ring its medallion
 * is the whole cover AREA-AVERAGED into the 176x176 snapshot and rotated
 * (`lk_cover_resample` at bind, `lk_cover_blit_medallion` at draw, both
 * below), which is a medallion draw and not this row — so on HOME the art
 * is never 1:1.
 *
 * NO SCREEN BLITS A FULL-FRAME COVER SINCE v0.12.0 — the row is all zeroes, and
 * that is the fix for two separate defects found on the same day: *
 *   1. BROWSE's predecessor stopped being the cover screen when it became a
 *      ring (owner directive 2026-11-01) and then a grid. This blit runs
 *      BEFORE the layers, so a 1:1 cover there was not a backdrop — it was
 *      45,223 px of art with navigation painted over it, and the ring's
 *      BASE-coloured sectors vanished into it.
 *   2. PLAYING (then called NOW PLAY) carried the cover AND the CD face. The
 *      face was left parked (see lk_init), so the only live visual was a fixed
 *      sample photograph: the owner's "random pic instead of a CD, since the
 *      start". PLAYING's visual is the DISC plus its quadrant delineation
 *      (RADIAL_OS §12, layers.c lk_playing_face), so a 1:1 cover has no
 *      business there either — art reaches PLAYING only as the 176 px centre
 *      medallion, averaged into the snapshot at bind and rotated per second.
 *
 * A bound cover is still reachable — as every screen's centre medallion,
 * averaged into the snapshot and rotated there, which is the album-art
 * surface and a layer-time draw, not this row. PLAYING shows the medallion by
 * default and the CD plate only while a rewind / fast-forward hold is live
 * (the flip side, layers.c lk_playing_face) — art still reaches PLAYING only
 * through this same verb, never 1:1. The row stays because "which
 * screens show art 1:1" is still a real
 * capability a future screen could turn on; it simply has no takers today, and
 * an all-zero row is a fact rather than a hole. If the registry grows the flag,
 * this row is what it replaces. */
/* home, browse, playing, playlist, history, settings: six screens, no 1:1
 * art anywhere (the row stays all zeroes — see above). Art reaches every
 * screen only as the centre medallion, averaged into the snapshot at bind
 * and rotated there. */
static const uint8_t k_screen_cover[6] = {0u, 0u, 0u, 0u, 0u, 0u};

static int screen_shows_cover(uint8_t id) {
  return (size_t)id < sizeof(k_screen_cover) && k_screen_cover[id] != 0u;
}

void lk_layout_cover(lk_core *c) {
  if (c == 0)
    return;
  /* Cover art between the wash and the layer draws, so text / menu /
   * indicator overlays composite on top of it. The whole panel is the box
   * until the hand-programmed UI lands (the cover is the 240x240 face). With
   * nothing bound — or on a screen whose data row says it shows no cover —
   * this performs NO canvas operation at all (the early-out is inside
   * lk_cover_blit_rows), so every unbound frame is byte-identical to one
   * from before cover art existed. */
  if (c->cover_src != 0 && screen_shows_cover(c->screen))
    (void)lk_cover_blit_rows(c, 0, 0, 0, c->cover_h);
}

/* ── 3/5  SCRIM ───────────────────────────────────────────────────────────
 *
 * FROM src/draw.c:359-376 (lk_scrim_alpha, the curve, unchanged and still the
 * public reader the tests pin) and src/draw.c:480-490 (the paint block inside
 * lk_draw).
 *
 * The scrim is the piece whose POSITION is a decision rather than a way of
 * drawing: it sits between the page's face and its controls (INTERACTION.md
 * §4c), which is why lk_draw still calls it in the middle of the pass list
 * instead of here. Alpha 0 paints nothing, so an untouched frame is
 * byte-identical to one from before the scrim existed. */
int lk_scrim_alpha(const lk_core *c) {
  uint32_t age;
  if (c == 0 || c->scrim_touch == 0u)
    return 0;
  /* Ticks since the touch, in the tick's own arithmetic (u32 wraps with it).
   * 0 with no touch yet; the touch stamps tick+1, so a real touch at tick 0
   * still reads as age 0 rather than as "never". */
  age = (c->tick + 1u) - c->scrim_touch;
  if (age >= (uint32_t)LK_SCRIM_IDLE_TICKS)
    return 0;
  /* Fade IN over the first four ticks: 32, 64, 96, then full. */
  if (age <= 3u)
    return (int)((age + 1u) * 32u);
  /* Hold full strength, then fade OUT linearly over the last 32 ticks. */
  if (age > (uint32_t)(LK_SCRIM_IDLE_TICKS - 32))
    return (int)(128u * ((uint32_t)LK_SCRIM_IDLE_TICKS - age) / 32u);
  return LK_SCRIM_MAX;
}

void lk_layout_scrim(lk_core *c) {
  {
    int a = lk_scrim_alpha(c);
    if (a > 0) {
      lk_rgba ink;
      ink.r = 0u;
      ink.g = 0u;
      ink.b = 0u;
      ink.a = (uint8_t)a;
      c_rect(&c->cc, 0, 0, 240, 240, lk_cpaint_solid(ink));
    }
  }
}

/* ── the palette reader the band needs, as a local copy ───────────────────
 *
 * FROM src/layers.c:61-88 (static `lk_rgba tok`). The status band is the
 * layout's now and counts the palette row like every other draw site, so this
 * unit needs the four-line reader too.
 *
 * A COPY, NOT AN EXPORT, and deliberately: layers.c's own note on that reader
 * (reproduced below) refuses to export radial.c's `token()` for exactly this
 * size of thing — "it would make a renderer internal part of the library
 * surface for a four-line struct fill". Exporting this one would do the same
 * thing one layer up, so the pattern is followed instead: two readers, ONE
 * palette row, and the original comment kept so the reason travels with it.
 *
 * The consequence for the style baseline is a clean one: every call site below
 * reads `tok(...)` exactly as it did in src/layers.c, so the two baseline
 * entries that pin this band's literals are a FILE move in
 * tests/style-allowlist.json — the match text is unchanged, which is what makes
 * the move checkable. */
/* One system colour (LK_TOKEN_*) at `alpha`, read from the registry row. This is
 * this unit's own reader: radial.c's `token()` is static to that unit, and the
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

/* ── 4/5  BEZEL ───────────────────────────────────────────────────────────
 *
 * FROM src/layers.c:1109-1121: the back bar, inside lk_layer_ind. The CX / CY /
 * R_ARC it reads were that function's locals; they are re-derived here from the
 * same macros to the same values (LK_RADIAL_CX, LK_RADIAL_CY,
 * LK_RADIAL_BEZEL_OUT - 1 == 117), so the rect lands on the same pixels.
 *
 * It is called from lk_layer_ind at its original position — see the note there.
 * Geometry only: three system colours, SELECTION on BASE, no tint.
 *
 * THE BAR IS THREE ROWS ON THE WIRE. `pen_rect` (81) is a filled box like any
 * other, so a 13x3 bar could be ONE op; it is written as three 13-px rows
 * because that is the bar's own shape (three rows at y = CY-118..CY-116) and
 * because c_rect's coverage rule makes 13x1 three times the same pixels as
 * 13x3 once (both exclude the far edge), which the committed non-HOME hashes
 * prove. The three calls sit in one place, off one variable, so the bar has
 * one set of numbers and not two. */
void lk_layout_bezel(lk_core *c) {
  const int CX = LK_RADIAL_CX;
  const int CY = LK_RADIAL_CY;
  const int R_ARC = LK_RADIAL_BEZEL_OUT - 1; /* 117 */
  if (c == 0)
    return;
  /* ---- back control: fixed at 12 o'clock, every non-HOME screen ----
   * One 13x3 accent bar at the top bezel (x = CX-6..CX+6, three rows at
   * y = CY-118..CY-116 — R_ARC is the bezel's 117, so the bar starts one pixel
   * outside it), r 116..118: inside the aperture, in the bezel band, straddling
   * the reading
   * slot. It is the visible half of lk_screen_back; the hint names it for two
   * seconds after arrival, this bar stays for as long as back exists. Three
   * system colours only: SELECTION on BASE, geometry not tint. */
  if (c->screen != (uint8_t)LK_SCREEN_HOME) {
    const int x = CX - 6;
    const int y = CY - (R_ARC + 1);
    const lk_rgba bar = tok(c, LK_TOKEN_SELECTION, LEAFOS_STYLE_ACCENT_ALPHA);
    /* Three rows, one fill state: `pen_rect` draws in the FILL pen, so the
     * ink is stated once and the three boxes follow it (leafos_sketch.h,
     * lk_box). */
    (void)lk_fill(c, bar);
    (void)lk_box(c, (int16_t)x, (int16_t)y, 13u, 1u);
    (void)lk_box(c, (int16_t)x, (int16_t)(y + 1), 13u, 1u);
    (void)lk_box(c, (int16_t)x, (int16_t)(y + 2), 13u, 1u);
  }
}

/* ── 5/5  STATUS BAND ─────────────────────────────────────────────────────
 *
 * FROM src/layers.c:829-883 — the band's placement policy (the free-arc angle
 * per screen and the refusal's centre fallback), both still public and still
 * read by the gates — and src/layers.c:885-1150, lk_layer_ind's body.
 *
 * The band keeps its name: lk_layer_ind is declared in include/leafos/
 * leafos_core.h (the published surface) and this step is a move, so renaming it
 * would be a second change with no pixel to show for it. The `ind` hook on
 * every page row is still NULL (src/screens/pages.json) — a per-screen
 * indicator pass does not exist, and this hoist does not invent one.
 *
 * The bezel block that used to sit between the context arc and the battery arc
 * is now lk_layout_bezel(c), called at the same line it was drawn on. */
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
    /* One box in the FILL pen: `lk_fill` states the ink, `lk_box` (81) draws
     * it (leafos_sketch.h, lk_box). */
    (void)lk_fill(c, tok(c, LK_TOKEN_SELECTION, LEAFOS_STYLE_ACCENT_ALPHA));
    (void)lk_box(c, (int16_t)(CX - 22), (int16_t)(CY + 19), 5u, 5u);
  }

  /* ---- battery: 12 o'clock counter-clockwise, a quarter turn at 100% ----
   *
   * ON A SCREEN THAT DECLARES AN ARC, and nowhere else. This arc is the SECOND
   * caller of c_arc in this band and it used to be unconditional, which is why
   * a screen whose row says `arc = LK_ARC_NONE` still painted a quarter arc in
   * the top-left: the phantom volume arc af63570 removed started at
   * `c->volume` (90.35 deg, 12 o'clock CLOCKWISE), and this one starts at
   * 9 o'clock and runs to 12 (90.00 deg, COUNTER-clockwise) — the same radius
   * (117), the same weight (2 px), the same SELECTION token. With no battery
   * sample (the browser sends no LK_EV_POWER, so the level is UNKNOWN there)
   * a hollow quarter-arc placeholder used to be painted here, and on a
   * BROWSE/PLAYLIST/HISTORY/SETTINGS frame it read as the phantom arc
   * surviving the fix. IT IS GONE: an unknown level draws NOTHING. A gauge
   * that merely "occupies its place" is a shape asserting a reading nobody
   * has, and on the host — where there is never a battery — it reads as a
   * rendering bug rather than as an absence. THE CONSEQUENCE, stated rather
   * than discovered later: an unknown level is now pixel-identical to a KNOWN
   * 0%, because a 0% value arc has a zero span and paints nothing either.
   * That is the intended reading of both states — nothing to show — and it is
   * measured, not assumed (dev-host wasm: HOME, no LK_EV_POWER and pct=0 both
   * hash 0x700c1ef800c435f5).
   *
   * THE DECLARATION OWNS THE BAND. docs/SCREEN.md names the gap in as many
   * words ("the status band's volume and battery arcs on EVERY screen"): a row
   * that declares no parameter owns no part of the ring, so the battery — which
   * has nowhere else to live and shares this annulus — is skipped there. That
   * is a declared fact (lk_screen_declares_arc, src/screens/layout.h), not a
   * screen test.
   *
   * IT IS PAINTED FIRST, UNDER THE RING. The order here used to be
   * value-arc, bezel, battery, with the battery last "because the two overlap at
   * 12 o'clock". They only ever touched at 12 o'clock while the value arc was
   * capped at a half turn; now that the value arc spans the whole turn (below)
   * the two OVERLAP BY A QUARTER wherever the value is above 75%, and a status
   * overlay drawn on top would cut a dim 90-degree notch out of a full ring —
   * the ring looking broken at exactly the moment it is complete. The page's
   * declared parameter is the ring; the battery is furniture on it, so the
   * value paints over the battery and not the other way round. At volume or
   * seek 0 the battery is fully visible (the ring is empty), and it stays
   * visible under a mid-range ring because the two occupy opposite ends of the
   * same annulus. */
  known = lk_battery(c, &pct, &charging);
  if (lk_screen_declares_arc(c) == 0) {
    /* no arc on this row (LK_ARC_NONE): the band keeps its clock and its
     * play-state pip, and paints no value arc of any kind. */
  } else if (known != 0) {
    span = (int32_t)((int64_t)LK_TURN * (int64_t)pct) / (100 * 4);
    /* The arc is `lk_stroke` + `lk_arc` now: the pen's stroke carries BOTH the
     * ink and the 2 px weight, and op 83 puts the exact 8-bit token back over
     * `stroke`'s lossy 565 word, so the paint the executor builds is the one
     * lk_cpaint_solid used to build (leafos_sketch.h, lk_arc). `arc` SWEEPS
     * FORWARD from ang0 to ang1 (prims_ring.c: base is ang0 mod a turn, span is
     * (ang1 - ang0) mod a turn), so a "counter-clockwise" arc is expressed by
     * putting the SMALLER angle first, not by passing a descending pair.
     * Passing (SLOT, SLOT - span) draws (TURN - span), i.e. a 270 deg sweep for
     * a full battery instead of 90 — measured, then fixed. */
    (void)lk_stroke(c, tok(c, LK_TOKEN_SELECTION, LEAFOS_STYLE_ACCENT_ALPHA),
                    (uint8_t)ARC_T);
    (void)lk_arc(c, (int16_t)CX, (int16_t)CY, (uint16_t)R_ARC,
                 (uint16_t)(SLOT - span), (uint16_t)SLOT);
    if (charging != 0) {
      /* Charging: a second, INNER stub at 12 o'clock. Same token, same width —
       * a weight difference, not a fourth colour. It is the frame's ONE
       * `lk_line` (op 5), and that op is COLOUR-BEARING and has no alpha field:
       * the ink travels as the 565 word, so this stub is the one chrome pixel
       * that does not carry the pen's exact triple (leafos_sketch.h, lk_line).
       * An `arc` is not a substitute for it — this is a straight two-point run,
       * not a sweep on a ring — and the wire has no pen-fed line to pair with
       * `lk_stroke`. */
      (void)lk_line(c, (int16_t)(CX - 3), (int16_t)(CY - (R_ARC - 2)),
                    (int16_t)CX, (int16_t)(CY - (R_ARC + 1)), 1u,
                    tok(c, LK_TOKEN_SELECTION, LEAFOS_STYLE_ACCENT_ALPHA));
    }
  }

  /* ---- the CONTEXT PARAMETER: 12 o'clock clockwise, a FULL turn at full ----
   *
   * This arc is whatever the screen's own ROW declares (src/screens/pages.json
   * `arc`), which is the whole point of a context-dependent control: the same
   * gesture, the same place on the panel, a different number.
   *
   *     HOME     volume
   *     PLAYING  seek
   *     BROWSE   nothing — the grid already IS the position display, so a
   *              second progress arc there would be the same information
   *              twice, in a band that has no room for it.
   *
   * THE SPAN IS THE RING, NOT HALF OF IT. `param / 255` of ONE turn —
   * `LK_TURN * param / 255` — so 255 closes the ring and 128 fills exactly
   * half. It was `/(255 * 2)`, a half-turn gauge, and the visible result was a
   * ring that stopped at 6 o'clock at the top of the range and could never
   * close: HOME at volume 255 swept 32768 BAM = 180.0 deg and the other
   * 32768 BAM of range did not exist. NOTHING CLIPPED IT AND NOTHING PAINTED
   * OVER IT — the divisor computed the missing half away. Measured on the wasm
   * module (the artefact the browser and the device run), committed artefact
   * against the one this change builds, same log, 240x240 RGB222:
   *   volume 255  rim ink 12 o'clock -> 6 o'clock (90.0 deg),  0 B outside r 120
   *               -> 12 o'clock -> 12 o'clock (359.99 deg, all 24 buckets)
   *   volume 128  rim ink 12 o'clock -> 3 o'clock (90.35 deg)
   *               -> 12 o'clock -> 6 o'clock (180.71 deg)
   * The half turn had a reason — it kept the arc clear of the battery's quarter
   * turn on the other side of 12 o'clock — and the cost was HALF THE GAUGE. The
   * fix keeps both indicators and gives the range back: battery first, value
   * ring over it, one annulus, no notch. */
  {
    /* THE ARC FOLLOWS THE DECLARATION. It used to START at `c->volume` with
     * `param > 0` as the only guard, so BROWSE, PLAYLIST, HISTORY and SETTINGS
     * — every row whose `arc` is LK_ARC_NONE — painted a volume indicator none
     * of them owns, and PLAYING painted volume under a row that declares
     * LK_ARC_SEEK (docs/SCREEN.md, 'Where the declaration and today's paint
     * disagree'; queue.json leafos.phantom-volume-arc). The value now comes
     * from the page's `arc` field through lk_screen_arc_value
     * (src/screens/layout.h), so a screen paints a parameter only where its
     * row declares one, and the default is NONE instead of the volume. */
    int param = lk_screen_arc_value(c);
    if (param > 0) {
      span = (int32_t)((int64_t)LK_TURN * (int64_t)param) / 255;
      /* ONE BAM LESS THAN A WHOLE TURN, so "full" is a CLOSED RING and not an
       * empty one. `arc` takes (ang0, ang1) and sweeps (ang1 - ang0) MOD a
       * turn (gyrfalcon src/prims_ring.c), so SLOT + LK_TURN at param 255 would
       * wrap to a span of ZERO — a full-volume ring would silently disappear,
       * which is the worse half of this bug. 65535 lights all 360 degrees the
       * rasteriser can reach and leaves the seam sub-pixel. */
      if (span >= (int32_t)LK_TURN)
        span = (int32_t)LK_TURN - 1;
      (void)lk_stroke(c, tok(c, LK_TOKEN_SELECTION, LEAFOS_STYLE_ACCENT_ALPHA),
                      (uint8_t)ARC_T);
      (void)lk_arc(c, (int16_t)CX, (int16_t)CY, (uint16_t)R_ARC,
                   (uint16_t)SLOT, (uint16_t)(SLOT + span));
    }
  }

  /* ---- the BEZEL: hoisted (4/5), called where it was always drawn ----
   * LAST, above both arcs: it is the 13x3 back bar at 12 o'clock on every
   * non-HOME screen and it must stay legible where the value ring starts and
   * ends. Same verb, same place: no pixel of the bar moves. */
  lk_layout_bezel(c);

  /* ── THE BAND'S SEAM ────────────────────────────────────────────────────
   * The band is the LAST thing in either arm of lk_draw, and every shape above
   * is a sketch op, so closing the segment here executes them exactly where the
   * canvas calls they replaced were executed: after the status line, after the
   * face and the scrim, before the frame is quantised. That is why the six
   * screens' frames are byte-identical across this change (the committed hashes
   * are the proof), and why it is a seam and not housekeeping — the sketch
   * header says the flush is the caller's, and the band is the caller here.
   * A band with nothing to draw (no declared arc, an unknown battery, no
   * charging, no pip, HOME's absent bezel) closes and does not execute: the
   * empty-segment rule in src/sketch.c makes that free. */
  (void)lk_sketch_flush(c);
}
