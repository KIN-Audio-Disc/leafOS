/* screens/settings/page.c — SETTINGS' page: the whole frame, in ONE draw(),
 * the centre composer below the scrim and the screen's own name line ABOVE it.
 *
 * ── SETTINGS IS THE SIXTH AND LAST ROW ON `draw` ──────────────────────────
 *
 * The row in src/screens/table.h names `draw: lk_settings_page_draw` and
 * nothing else: the `menu` and `ctrl` slots SETTINGS used to fill are GONE
 * from its row, so `lk_draw` runs this one function and no row in the table
 * names a legacy hook any more (src/draw.c lk_draw; the five-pass arm is still
 * there and still reachable — it is now the frame of a SEVENTH screen's row,
 * not of any row that exists). What this file owns is the FRAME'S SEQUENCE,
 * and only that.
 *
 * ── THE SCRIM IS THE MIDDLE OF THE PICTURE, AND THAT IS THE NEW PART ─────
 *
 * Five ports came before this one and every one of them drew its face BELOW
 * the scrim and its labels ABOVE it, or had nothing above the scrim at all
 * (BROWSE, PLAYLIST, HISTORY: no `ctrl` hook). SETTINGS is the first page whose
 * whole frame must express the SPLIT itself, because its two halves really do
 * sit on opposite sides of the z-order seam:
 *
 *   wash          the layout's backdrop (theme BASE, one rect)
 *   cover         the layout's 1:1 art site, CALLED rather than omitted. It is
 *                 a no-op on this row by the layout's own capability table
 *                 (k_screen_cover is all zeroes), and the album surface
 *                 SETTINGS shows is the composer's medallion, below
 *   menu          lk_settings_menu — the centre composer — under
 *                 (layers[2].visible && menu_polar): BELOW the scrim, because a
 *                 touch dims what it is about to change
 *   scrim         the layout's touch scrim, BETWEEN the two halves
 *                 (docs/INTERACTION.md §4c); alpha 0 paints nothing
 *   ctrl          lk_settings_ctrl — the name line — under THE SAME two gates
 *                 and ABOVE the scrim, because a label names the thing the
 *                 scrim is dimming and must never be dimmed with it
 *   band          lk_layer_ind: the clock/refusal, the back bar, and this row
 *                 declares LK_ARC_NONE so it owns no value arc there
 *
 * Draw that name line under the scrim and a touched frame is a different
 * picture: the scrim's ink lands over the glyph run instead of under it.
 * tests/test_settings_parity.c has a state for exactly that (a touched frame
 * with no art bound, so the name line is drawn AT ALL — `lk_settings_ctrl`
 * returns early when a 1:1 cover is bound) and diffs it pixel by pixel, which
 * is the only way a z-order claim can be checked.
 *
 * ── THE TWO BODIES ARE FROZEN, AND SO IS THE PUBLISHED SURFACE ───────────
 *
 * `lk_settings_menu` and `lk_settings_ctrl` keep their BODIES and their
 * declarations (src/screens/table.h): this change CALLS them, it does not
 * re-spell one emission of them. include/leafos/leafos_core.h does not change,
 * `lk_medallion_draw` does not move (three pages call it, so it stays in
 * src/layers.c), and `lk_settings_cursor_readback` answers exactly what it
 * answered before: the legacy screen-selection int, AS STORED, the third of
 * `c->selection`'s three encodings, which this file neither reads nor writes.
 *
 * ── WHAT STILL RIDES THE CANVAS AND THE FAÇADE, STATED RATHER THAN IMPLIED ─
 *
 * This is NOT a complete port, and the three things left behind each have a
 * named owner:
 *
 *   THE CENTRE COMPOSER'S COVER / MEDALLION ART is canvas paint inside
 *   lk_medallion_draw (src/layers.c): `lk_pack_draw_medallion`'s dithered
 *   blit, `lk_cover_blit_medallion`'s area-averaged 176x176 snapshot, and the
 *   unbound placeholder's two `pen_disc` ops. The resource store cannot hold a
 *   61,952 B medallion against its 2,048 B LOD window
 *   (`gyrfalcon.res-store-budget`), so the art cannot move onto the wire
 *   without that budget changing first — it is not this row's to spend.
 *
 *   THE NAME LINE is `lk_text_draw_styled`, the MSDF façade: text goes on the
 *   wire in its own change (`leafos.text-blit-on-wire` — op 6 needs the font
 *   resource machine), and a glyph run plus its placement is one drawing.
 *
 *   NOTHING MOVED ONTO THE WIRE HERE. There is no new op and no opcode, no
 *   export and no wire change of any kind: the page runs the same canvas calls
 *   in the same order under the same gates, and the only thing that changed is
 *   WHICH FUNCTION sequences the frame around them.
 *
 * The parity row (tests/test_settings_parity.c) is what holds that to a
 * measurement: the old sequence and this one are run over the same core in six
 * states — settled unbound, settled with a bound cover, the menu layer off, the
 * polar switch off, a touched frame (the scrim at a non-zero alpha BETWEEN the
 * two halves) and a bound cover with a touch — and the RGB888 work buffer, the
 * RGB222 panel bytes, gfx_ops, touched_pixels, cycles_est and the frame hash
 * are diffed. Zero differ.
 *
 * THE DELETION OF lk_layer_gfx/menu/ctrl/text AND THE LEGACY COLUMNS IN
 * table.h IS THE NEXT COMMIT (`leafos.screens-last-legacy-pass`), not this
 * one: no row names them any more, so they are unreachable from the frame, but
 * removing the columns and the four routing functions is a separate change with
 * its own gate.
 *
 * Integer only, allocation-free, no clock in the draw path (AGENTS.md §2).
 */
#include "leafos_core.h"

/* The polar geometry the name line is placed with (LK_RADIAL_CX/CY,
 * LK_RADIAL_LABEL_CAP_Q8). Two directories up: this file lives in
 * src/screens/settings/ and radial.h is src/, and `src/` is deliberately NOT
 * on the include path of every target (a quoted include is resolved beside
 * the including file, the same reason src/screens/layout.c writes
 * "../radial.h"). */
#include "../../radial.h"

/* The chrome this page CALLS in its own order: the backdrop wash, the 1:1 art
 * site and the touch scrim (src/screens/layout.c). This file lives one
 * directory deeper than the header, so the include names the hop — the same
 * reason src/screens/browse/page.c, playlist/page.c and history/page.c write
 * "../layout.h". The status band is NOT declared here: `lk_layer_ind` is
 * published surface (leafos_core.h) and its body is the layout's, and
 * `lk_medallion_draw` is published surface too (three pages call it), so
 * neither needs a local declaration: a second spelling of a signature is a
 * thing that can drift. */
#include "../layout.h"

/* ── THE PAGE'S OWN CURSOR READBACK (docs/SCREEN.md, 'The cursor') ─────────
 *
 * SETTINGS declares LK_PARAM_NONE (no wheel, no ring, no grid), so the shared
 * readback's answer for this row was always the fall-through `c->selection` —
 * the legacy screen-selection int, which is the third of the three encodings
 * and the one this page keeps untouched. The answer does not change, and no
 * encoding moves: the function returns the field exactly as it is stored, so
 * the save blob (src/save.c, i16 in place) and every frame hash are unmoved. */
int32_t lk_settings_cursor_readback(const lk_core *c) {
  return c == 0 ? 0 : c->selection;
}

/* ── THE COMPOSER — FROZEN, AND CALLED, NOT REWRITTEN ─────────────────────
 *
 * A stub screen's face: the one centre composer (the medallion), nothing
 * else. The medallion IS the album art surface, so a stub with a bound cover
 * still shows the record — the screen chrome (back bar, status, hint) lives
 * in screens/layout.c lk_layer_ind. No glyphs, no ring, no grid: the stub must
 * not invent affordances the router does not dispatch.
 *
 * Its BODY does not move in this change. It is no longer a row hook (the row
 * names `draw`), but the symbol, the signature and the declaration in
 * src/screens/table.h stay, because this page's whole-frame hook calls it and
 * tests/test_settings_parity.c calls it to build the OLD sequence. */
void lk_settings_menu(lk_core *c) { (void)lk_medallion_draw(c); }

/* ── THE NAME LINE — FROZEN TOO ──────────────────────────────────────────
 *
 * The stub's name line: the registry row's own name, uppercased into a
 * stack buffer (the table is lowercase vocabulary; case is presentation),
 * centred in the hub at the label step capped at 14 — the same cap the HOME
 * hub keeps. Drawn only when the art is not showing: the composer owns
 * those pixels.
 *
 * The early return is why the parity row needs a state with NO art bound at
 * all: with a cover bound this body paints nothing, so a touched frame in that
 * state would not test the scrim's position against an ink line. */
void lk_settings_ctrl(lk_core *c) {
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

/* ── SETTINGS' ONE draw: the whole picture, top to bottom ────────────────
 *
 * The sequence is the one the file header reads out: wash, cover, composer
 * under the two gates, scrim, name line under the SAME two gates, band. The
 * two gates are src/layers.c lk_layer_menu's and lk_layer_ctrl's —
 * `reg.layers[2].visible` AND `c->menu_polar`, both required, for a row whose
 * `face` is LK_PAGE_FACE_MENU — kept here in the same order and applied as one
 * expression, so each half is either drawn once or not at all.
 *
 * NO FLUSH IS TAKEN BETWEEN THE HALVES, and that is a fact about THIS page
 * rather than an omission: the composer is `lk_medallion_draw`, which flushes
 * its own ground before the immediate art and its own disc before the pip
 * (src/layers.c), and the name line is `lk_text_draw_styled`, immediate canvas
 * paint. So neither half can leave a sketch segment open across the scrim, and
 * the only segment in this frame is the band's, which closes itself inside
 * lk_layer_ind — the same shape every other ported page has. `lk_draw` closes
 * anything left over anyway (src/draw.c).
 *
 * ORDER IS THE INTERACTION CONTRACT: the scrim composites OVER the composer and
 * UNDER the name line, and the status band is last because status outranks
 * content. tests/test_settings_parity.c proves the order by diffing pixels,
 * which is the only way z-order can be checked: a sequence that painted the
 * same shapes in another order would differ. */
void lk_settings_page_draw(lk_core *c) {
  int halves_on;
  if (c == 0)
    return;
  /* The two gates lk_layer_menu applied and lk_layer_ctrl applied, in their
   * order: the menu layer's visibility, then the polar-menu switch. ONE
   * expression, read once, so the composer and the name line cannot disagree
   * about whether this frame has a face. */
  halves_on = c->reg.layers[2].visible != 0 && c->menu_polar != 0;

  lk_layout_wash(c);
  lk_layout_cover(c);

  if (halves_on)
    lk_settings_menu(c); /* the composer: BELOW the scrim */

  lk_layout_scrim(c);

  if (halves_on)
    lk_settings_ctrl(c); /* the name line: ABOVE the scrim */

  lk_layer_ind(c);
}
