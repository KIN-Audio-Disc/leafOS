/* layers.c — the four draw layers and the ONE centre composer.
 *
 * WHAT IS HERE NOW. The routing (lk_layer_gfx/menu/ctrl/text), the page
 * table's fact readers and lk_medallion_draw, the composer every screen's
 * centre goes through. THE PAGE BODIES ARE NOT HERE ANY MORE: docs/SCREEN.md,
 * 'Move one page at a time' moved them into src/screens/<dir>/page.c, one page
 * per change — HOME (home/page.c), BROWSE (browse/page.c), PLAYING
 * (playing/page.c), PLAYLIST (playlist/page.c), HISTORY (history/page.c) and
 * SETTINGS (settings/page.c). NO ROW NAMES ONE OF THE FOUR lk_layer_* PASSES
 * ANY MORE: every page draws its whole frame through its row's `draw` hook, so
 * the routing functions below have no takers left. They are still here because
 * removing them (and the legacy columns in src/screens/table.h) is its own
 * commit, `leafos.screens-last-legacy-pass` — not because a row reaches them.
 * PLAYLIST's and HISTORY's faces were never this file's: they are exported
 * bodies in src/screens_playlist.c and src/screens_history.c, called by those
 * two pages.
 *
 * The OS keeps ticking underneath (clock, events, motion, transitions,
 * save). Every body here keeps its signature + layer-visibility check.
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
 *
 * THE INDICATOR LAYER (lk_layer_ind) IS NOT IN THIS FILE ANY MORE. Step 2 of
 * the SCREEN.md migration hoisted it — together with the backdrop wash, the
 * cover site and the touch scrim — into src/screens/layout.c, because it is
 * chrome every screen gets rather than a page body. The symbol and its
 * declaration (include/leafos/leafos_core.h) are unchanged, so every caller
 * links as before; only the bezel's `c_rect` and the band's paint sites moved.
 * The palette reader `tok` stays here and a copy of it lives there, which is
 * the pattern its own comment argues for (no export for a four-line struct
 * fill).
 */
#include "leafos_core.h"
#include "leafos_user.h" /* the LIKED store the PLAYING pip reads (v0.16.1) */
#include "cd.h"
#include "radial.h"
#include "layout.h" /* the bezel + status band, hoisted to screens/layout.c */
#include "screens/table.h" /* the row type + `lk_page`, the table's one reader */

#include "kestrel/kestrel.h"
#include "views.h"

#include "leafos_math.h" /* lk_q16_mul: the kit, not a local copy */
/* The medallion's three solid shapes are sketch ops now (lk_fill + lk_circle,
   the rim's ground FIRST, then the disc and the pip) — the p5 verbs a page
   draws with, so the composer stops being the one place in the frame that
   walks pixels by hand. See include/leafos/leafos_sketch.h, lk_circle. */
#include "leafos_sketch.h"

/* ── THE SCREEN PAGE TABLE ────────────────────────────────────────────────
 * What a screen IS — its name, which layer draws its face, which page bodies
 * draw it — is the row of src/screens/table.h's table (docs/SCREEN.md, 'Why
 * the table is C and not generated'). Nothing below names a screen: every
 * layer asks `lk_page` which page it is looking at and calls that page's hook,
 * so a seventh screen is a row in that file and NO edit to this file. That was
 * the whole of step 1: the decisions moved, the bodies did not, and no pixel
 * moved. The bodies follow now, one page per change (see 'A PAGE THAT HAS
 * MOVED' below).
 *
 * THE PAGE BODIES ARE NOT DECLARED HERE ANY MORE. A row's initialiser needs a
 * declaration before it, and the rows live in src/screens/table.h now, so the
 * declarations moved with them. This file reads the table through `lk_page`
 * (the same struct every consumer compiles against) and calls what a row names.
 *
 * A PAGE THAT HAS MOVED IS NO LONGER THIS UNIT'S. docs/SCREEN.md, 'Move one
 * page at a time': a page body that has moved into src/screens/<dir>/page.c
 * is an EXTERNAL symbol named `lk_<dir>_<hook>`, and the row in
 * src/screens/table.h names it.
 *
 * THE MOVED PAGES (one page per change, and each row names its own file).
 * Nothing below is a page body any more: what is left in this file is the
 * routing (lk_layer_*), the table's fact readers and the ONE centre composer
 * (lk_medallion_draw) that three pages call:
 *   HOME     src/screens/home/page.c      lk_home_draw (the whole frame:
 *                                        the row's `draw` slot, not the
 *                                        legacy five)
 *   BROWSE   src/screens/browse/page.c    lk_browse_page_draw (the whole
 *                                        frame: wash, cover, the grid face
 *                                        under lk_layer_menu's two gates,
 *                                        the scrim, the band — and the grid
 *                                        it calls is still lk_browse_draw in
 *                                        src/browse.c, which this change did
 *                                        not touch)
 *   PLAYING  src/screens/playing/page.c   lk_playing_draw (the whole frame)
 *   PLAYLIST src/screens/playlist/page.c  lk_playlist_page_draw (the whole
 *                                        frame: wash, cover, the list face
 *                                        under lk_layer_menu's two gates,
 *                                        the scrim, the band — and the list
 *                                        it calls is still lk_playlist_draw
 *                                        in src/screens_playlist.c, which
 *                                        this change did not touch)
 *   SETTINGS src/screens/settings/page.c  lk_settings_page_draw (the whole
 *                                        frame: wash, cover, the centre
 *                                        composer lk_settings_menu BELOW the
 *                                        scrim, the scrim, the name line
 *                                        lk_settings_ctrl ABOVE it under the
 *                                        same two gates, the band — and the
 *                                        composer it calls is still
 *                                        lk_medallion_draw below, which this
 *                                        change did not touch)
 *
 * THAT LIST IS COMPLETE, and the sentence it replaces is worth keeping: SETTINGS
 * WAS the last row on the legacy passes. It carried `menu` + `ctrl` and no
 * `draw`; the row names `draw` now, so every row in src/screens/table.h draws
 * its whole frame in one function and lk_draw's five-pass arm draws no screen
 * that exists. */

/* ── THE PAGE TABLE'S FACTS, READ BY NAME (declared in src/screens/layout.h) ─
 *
 * The table lives in src/screens/table.h and `lk_page` is its only reader, so
 * these functions are where a declared fact is turned into an answer. Every
 * other unit reads them instead of a row's fields, which is what keeps a
 * capability question from becoming a screen test (docs/SCREEN.md, 'the screen
 * test each capability replaces').
 *
 * THE ARC'S VALUE IS RESOLVED HERE, not in the painter, because the row's
 * `arc`/`param` vocabulary is read in this file. src/screens/layout.c paints
 * whatever this returns and chooses no parameter of its own — which is the
 * whole fix for the phantom volume arc: lk_layer_ind used to START at
 * `c->volume` and guard only `param > 0`, so BROWSE, PLAYLIST, HISTORY and
 * SETTINGS (every row that declares LK_ARC_NONE) painted a 90.35-degree volume
 * indicator nobody asked for, and PLAYING painted volume under a row that
 * declares SEEK. */
static const lk_screen_page *page_of(const lk_core *c) {
  if (c == 0)
    return 0;
  return lk_page(c->screen);
}

int lk_screen_arc_value(const lk_core *c) {
  const lk_screen_page *p = page_of(c);
  if (p == 0)
    return 0;
  if (p->arc == (uint8_t)LK_ARC_VOLUME)
    return (int)c->volume;
  if (p->arc == (uint8_t)LK_ARC_SEEK)
    return (int)c->seek;
  return 0; /* LK_ARC_NONE: this screen owns no continuous parameter */
}

/* DOES THIS SCREEN OWN THE STATUS BAND'S RING AT ALL? `arc` != LK_ARC_NONE.
 *
 * A SEPARATE QUESTION FROM lk_screen_arc_value, which answers 0 both for
 * "declares none" and for "declares one and it is at zero" — a volume of 0 is
 * not a missing capability. The band needs the ownership question because it
 * paints TWO arcs in one annulus (the parameter clockwise, the battery
 * counter-clockwise) and only the parameter is a declaration: a row that
 * declares none owns no part of the ring, so the battery does not borrow it
 * there (src/screens/layout.c, the battery block). */
int lk_screen_declares_arc(const lk_core *c) {
  const lk_screen_page *p = page_of(c);
  return p != 0 && p->arc != (uint8_t)LK_ARC_NONE;
}

int lk_screen_wheel_volume(const lk_core *c) {
  const lk_screen_page *p = page_of(c);
  return p != 0 && p->param == (uint8_t)LK_PARAM_VOLUME;
}

int lk_screen_wheel_seek(const lk_core *c) {
  const lk_screen_page *p = page_of(c);
  return p != 0 && p->param == (uint8_t)LK_PARAM_SEEK;
}

int lk_screen_wheel_cursor(const lk_core *c) {
  const lk_screen_page *p = page_of(c);
  return p != 0 && p->param == (uint8_t)LK_PARAM_CURSOR;
}

int lk_screen_steps_rows(const lk_core *c) {
  const lk_screen_page *p = page_of(c);
  return p != 0 && (p->caps & (uint16_t)LK_CAP_LIST) != 0u;
}

int lk_screen_draws_wedges(const lk_core *c) {
  const lk_screen_page *p = page_of(c);
  return p != 0 && (p->caps & (uint16_t)LK_CAP_WEDGES) != 0u;
}

/* THE CURSOR READBACK'S SEAM (docs/SCREEN.md, 'The cursor'; declared in
 * src/screens/layout.h). The reader (src/tick.c lk_selection, and through it
 * the wasm export lk_wasm_selection) asks the page that owns the encoding,
 * instead of decoding all three encodings itself with a screen test and two
 * capability tests in the middle. The answer is what lk_selection already
 * returned for every screen: the three encodings are untouched, and this
 * function resolves a slot and calls it — it chooses no value of its own.
 *
 * THE FALLBACK IS THE OLD FALL-THROUGH, not a new default. A row with no
 * readback (no row has one today: `cursor` is filled on all six, and
 * tests/test_screen_table.c fails the gate on a row that omits it), an id the
 * table has no row for (`lk_page` answers NULL) and a NULL core all answer what
 * the switch used to: 0 for a NULL core, the legacy field otherwise. The last
 * one keeps an unknown screen from drawing a cursor the old build did not have. */
int32_t lk_screen_cursor(const lk_core *c) {
  const lk_screen_page *p;
  if (c == 0)
    return 0;
  p = page_of(c);
  if (p != 0 && p->cursor != 0)
    return p->cursor(c);
  return c->selection;
}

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
/* THE MEDALLION'S GROUND: THE RIM, AS ONE OP, DRAWN FIRST.
 *
 * This used to be a 180x180 per-pixel walk (c_point for every pixel with
 * LK_MEDALLION_R^2 < dx^2 + dy^2 <= (LK_MEDALLION_R+2)^2 — ~1,118 draw calls a
 * frame for a 2 px ring). It is now ONE sketch op: `lk_fill` + `lk_circle`
 * (pen_disc, 82) at LK_MEDALLION_R + 2, the SELECTION token at the accent
 * alpha, emitted BEFORE the art.
 *
 * WHY A FILLED DISC AND NOT A STROKED CIRCLE, and why "first". The annulus is
 * disc(90) minus disc(88); art then paints disc(88) over it (lk_radial_blit_
 * medallion's clip is exactly dx^2 + dy^2 <= 88^2, and the placeholder's own
 * disc is r 88), so the ground disc's interior is covered and only the annulus
 * survives. That is the draw order the composer already had — the rim edges the
 * art — reached from the other side, and it is EXACT: the resulting pixels are
 * the old ring's, pixel for pixel, which is why no frame moved when this landed
 * (the cover-hub gate holds the annulus byte for byte in tests/test_radial.c).
 *
 * The wire has no other circle to reach for. `pen_disc` (82) is the FILL half:
 * with the pen's fill off it draws NOTHING — counted and named, "no fill pen is
 * set: a fill-driven op draws nothing" (gyrfalcon src/ops_exec.c) — so p5's
 * `no_fill(); stroke(ink, 2); circle(...)` is a rim that does not exist, which
 * was measured before this shape was chosen. The wire's stroked circle is
 * `ring` (75), and a stroked circle CANNOT express this annulus: its spokes
 * round to the nearest pixel, so at r 90/t 3 it misses 40 of the 1,132 annulus
 * pixels and paints 567 outside it (measured, every (r,t) 88..92 x 1..4),
 * which is exactly the ``past the composed edge'' spill the old comment here
 * warned about. One op, exact, and the pixels are the ring's.
 *
 * The ink is `tok()`, this file's one palette reader, not a second struct fill
 * pulled off the registry row: the rim is SELECTION at the accent alpha by the
 * same path as every other paint here, so the day the accessor changes (a
 * fourth token, a Look remap) this site cannot be the one that disagrees. */
static void medallion_rim(lk_core *c) {
  const lk_rgba sel = tok(c, LK_TOKEN_SELECTION, LEAFOS_STYLE_ACCENT_ALPHA);
  (void)lk_fill(c, sel);
  (void)lk_circle(c, (int16_t)LK_RADIAL_CX, (int16_t)LK_RADIAL_CY,
                  (uint16_t)(LK_MEDALLION_R + 2));
  /* The art below is IMMEDIATE (c_point/c_disc in the engine), so the ground
   * has to become pixels before it: this flush is the z-order seam the sketch
   * header describes, not housekeeping. */
  (void)lk_sketch_flush(c);
}

/* The placeholder's disc, one op: BASE at the ground alpha. Same rule as the
 * rim — `lk_fill` + `lk_circle` — and it covers the ground's interior, which is
 * what leaves the annulus in the rim's ink. */
static void medallion_disc(lk_core *c, int which, int alpha, uint16_t r) {
  (void)lk_fill(c, tok(c, which, alpha));
  (void)lk_circle(c, (int16_t)LK_RADIAL_CX, (int16_t)LK_RADIAL_CY, r);
}

int lk_medallion_draw(lk_core *c) {
  int scrub;
  if (c == 0)
    return 0;
  scrub = (c->screen == (uint8_t)LK_SCREEN_PLAYING) && lk_playing_scrub(c);
  /* The rim FIRST: it is the ground the art is painted onto (see above). */
  medallion_rim(c);
  if (scrub != 0) {
    /* The plate is radius 32; the hub between it and the rim is the wash, so the
     * BASE disc restores exactly what the ground disc covered. */
    medallion_disc(c, LK_TOKEN_BASE, LEAFOS_STYLE_GROUND_ALPHA,
                   (uint16_t)LK_MEDALLION_R);
    (void)lk_sketch_flush(c);
    lk_cd_draw(c);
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
    return 1;
  }
  if (c->cover_src != 0 &&
      lk_cover_blit_medallion(c, LK_RADIAL_CX, LK_RADIAL_CY,
                              (int)LK_MEDALLION_R) > 0) {
    /* Default content: the playing cover, rotating one step a second. */
    return 1;
  }
  /* Unbound: the intentional placeholder — dark disc, rim, pip. Never
   * garbage, never an undithered copy. BASE, the same ink as the unselected
   * sectors — no blend (the 2026-11-01 rule the ring already keeps).
   *
   * Both discs are the same ONE op each as the rim (`lk_fill` + `lk_circle`,
   * pen_disc 82): the BASE disc repaints the ground's interior — the art's job
   * in the two branches above — and the pip is the same verb at r 4. THREE ops
   * instead of 1,120 draw calls, and the same pixels: pen_disc is c_disc behind
   * the pen, so the lattice is the engine's one rule in both spellings. */
  medallion_disc(c, LK_TOKEN_BASE, LEAFOS_STYLE_GROUND_ALPHA,
                 (uint16_t)LK_MEDALLION_R);
  medallion_disc(c, LK_TOKEN_TEXT, LEAFOS_STYLE_INK_ALPHA, 4u);
  (void)lk_sketch_flush(c);
  return 0;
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

void lk_layer_menu(lk_core *c) {
  const lk_screen_page *page;
  /* The menu's FACE (below the scrim), whichever page the core is on. The
   * screen-to-body mapping that used to be a five-branch chain HERE is now
   * the `menu` field of the row in src/screens/table.h:
   *   HOME     the kestrel ring — medallion + six sectors (lk_home_draw,
   *            src/screens/home/page.c; its row names `draw`, so this layer
   *            is not the one that calls it — see src/draw.c)
   *   BROWSE   no `menu` hook any more: the cursor grid's frame is the page's
   *            own draw (src/screens/browse/page.c lk_browse_page_draw),
   *            which applies THIS layer's two gates itself and calls the grid
   *            painter lk_browse_draw in src/browse.c
   *   PLAYLIST no `menu` hook any more: the list's frame is the page's own draw
   *            (src/screens/playlist/page.c lk_playlist_page_draw), which
   *            applies THIS layer's two gates itself and calls the list face
   *            lk_playlist_draw in src/screens_playlist.c
   *   HISTORY  no `menu` hook any more: the timeline's frame is the page's own
   *            draw (src/screens/history/page.c lk_history_page_draw), which
   *            applies THIS layer's two gates itself and calls the timeline
   *            face lk_history_draw in src/screens_history.c
   *   SETTINGS no `menu` hook any more: the centre composer's frame is the
   *            page's own draw (src/screens/settings/page.c
   *            lk_settings_page_draw), which applies THIS layer's two gates
   *            itself and calls the composer lk_medallion_draw through
   *            lk_settings_menu — the frozen body, which this layer no longer
   *            routes
   * PLAYING's row carries no menu hook: its face is the CD face
   * (lk_layer_gfx). That absence is why the list screens never draw the centre
   * medallion under their rows — a list of rows IS the content, so the album
   * surface would be a second picture behind the text. Each screen module owns
   * its face; this layer only routes — and since SETTINGS took the last `menu`
   * hook, it routes NOTHING: the two gates below and the `page->menu` call are
   * kept for the rows that could name one, and the deletion of this function is
   * `leafos.screens-last-legacy-pass`. Input has already moved the model by the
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
   * controls too.
   *
   * NO ROW NAMES `ctrl` ANY MORE. SETTINGS was the last one (its name line,
   * above the scrim), and that line is drawn by the page's own draw hook now,
   * which applies these same two gates in the same order. The function stays
   * for the rows that could name one and is deleted in
   * `leafos.screens-last-legacy-pass`; the gates below are what that page's
   * hook reproduces, which is why the parity row reads them here and there. */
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

/* ── THE WHOLE-FRAME HOOK'S SEAM (docs/SCREEN.md, 'the interface, one struct') ─
 *
 * `draw` is the sixth slot of lk_screen_page and the only one that REPLACES
 * the other five: a page whose row names it draws its entire picture in one
 * function and calls the layout's chrome verbs itself, in the order that
 * picture needs. src/draw.c is the authority for the frame's ORDER and lk_draw
 * is where that decision is written down, but the table is read through ONE
 * accessor (`lk_page`, src/screens/table.h), so lk_draw
 * cannot read `page->draw` for itself without a second copy of the table and a
 * second list of declarations.
 *
 * THIS is the seam instead, and it answers the one question lk_draw's branch
 * asks: run this page's whole frame, and tell me whether the row had one. 1 =
 * the hook ran (it may have drawn nothing — a page with its content switched
 * off is a page that did its job); 0 = the row names no `draw`, so the five
 * legacy passes are the frame and lk_draw draws them. Nothing here chooses an
 * order, paints a pixel or flushes a segment: the flush is lk_draw's, in the
 * same branch, so a page cannot leave ops unexecuted and a screen without a
 * `draw` never opens one.
 *
 * A NULL core, an id the table has no row for and a row with no `draw` all
 * answer 0 — the same "nothing" the five-pass path is, which is why an unknown
 * screen keeps the frame it always had. */
int lk_screen_draw_whole(lk_core *c) {
  const lk_screen_page *page;
  if (c == 0)
    return 0;
  page = lk_page(c->screen);
  if (page == 0 || page->draw == 0)
    return 0;
  page->draw(c);
  return 1;
}
