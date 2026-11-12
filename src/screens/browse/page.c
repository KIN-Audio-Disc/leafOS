/* screens/browse/page.c — BROWSE's page: the whole frame, in ONE draw().
 *
 * ── BROWSE IS ONE HOOK NOW, AND IT IS THE NARROWEST PORT OF THE THREE ─────
 *
 * The row in src/screens/table.h names `draw: lk_browse_page_draw` and nothing
 * else: the `menu` slot BROWSE used to fill is GONE from its row (the slot
 * stays in the struct for the two screens that have not moved), so `lk_draw`
 * runs this one function and closes the sketch's segment
 * (src/draw.c). What this file owns is the FRAME'S SEQUENCE, and only that:
 *
 *   wash -> cover -> the grid face -> the scrim -> the status band
 *
 * docs/SCREEN.md, 'the interface, one struct' (the BROWSE paragraph), carries
 * the argument for the sequence; this file carries the sequence.
 *
 * ── THE PAINTER IS NOT THIS FILE'S, AND THAT IS THE POINT ─────────────────
 *
 * `lk_browse_draw` — the cursor grid: the mounted catalog's 52 px tiles and
 * their captions, or the crate's placeholder tiles and their identity handles
 * — stays the EXPORTED body in src/browse.c, declared in
 * include/leafos/leafos_browse.h, BYTE-IDENTICAL and named by no row any more.
 * This page CALLS it. It does not re-spell it, move it, rename it or rewrite
 * one of its emission lines, so the grid cannot disagree with the painter the
 * host can still call and the published surface does not move. Everything the
 * grid draws is therefore what it drew before this change:
 *
 *   the 52 px placeholder tiles   c_rect, src/browse.c
 *   the pack tile art             lk_pack_draw_tile (src/pack.c), which is the
 *                                 blit dither behind the same canvas calls
 *   the cursor frame              c_rect_outline, src/browse.c
 *   the captions and the crate
 *   identity handles              lk_text_draw_styled — the MSDF façade
 *
 * NONE OF THAT MOVED ONTO THE WIRE IN THIS CHANGE. There is no new op, no
 * opcode and no export: the page runs the same canvas paint in the same order
 * under the same gates, and the only thing that changed is WHICH FUNCTION
 * sequences the frame around it. The parity row
 * (tests/test_browse_parity.c) is what holds that to a measurement instead of
 * a sentence: the old sequence and this one are run over the same core in
 * every grid state and the RGB888 work buffer, the RGB222 panel bytes,
 * gfx_ops, touched_pixels, cycles_est and the frame hash are diffed.
 *
 * ── THE TWO GATES ARE THE TWO lk_layer_menu APPLIED ───────────────────────
 *
 * The face was drawn by src/layers.c lk_layer_menu, which refused twice: the
 * menu layer's visibility flag (`reg.layers[2].visible`) and the polar-menu
 * switch (`c->menu_polar`). Both live HERE now, in one place and in the same
 * order, because `lk_draw` no longer calls that layer for this screen. Off
 * either, BROWSE is the wash, the scrim and the status band — the same frame
 * the layer switches pinned before the port (tests/test_browse_parity.c runs
 * both states, with the face off, and gets zero differing pixels).
 *
 * The other three passes are NOT gates this page forgot: BROWSE's row names no
 * `gfx`, no `ctrl` and no `text`, and never did, so there is nothing for them
 * to draw. `lk_layer_ind` is not a row hook at all — the status band belongs
 * to the layout and is called directly by every page and by the legacy arm
 * alike (src/screens/layout.c).
 *
 * Integer only, allocation-free, no clock in the draw path (AGENTS.md §2).
 */
#include "leafos_core.h"

/* The grid's face — the exported painter this page calls and does not own.
 * src/browse.c keeps the body and include/leafos/leafos_browse.h keeps the
 * declaration, both unchanged by this change. */
#include "leafos_browse.h"

/* The chrome this page CALLS in its own order: the backdrop wash, the 1:1 art
 * site and the touch scrim (src/screens/layout.c). This file lives one
 * directory deeper than the header, so the include names the hop — the same
 * reason src/screens/playing/page.c writes "../layout.h". The status band is
 * NOT declared here: `lk_layer_ind` is published surface (leafos_core.h) and
 * its body is the layout's. */
#include "../layout.h"

/* ── BROWSE's ONE draw: the whole picture, top to bottom ─────────────────
 *
 *   wash     the layout's backdrop (theme BASE, one rect) — every screen
 *   cover    the layout's 1:1 art site, CALLED rather than omitted so this
 *            page's sequence is the frame's and not a subset of it chosen
 *            here. It is a no-op on this row by the layout's own capability
 *            table (k_screen_cover is all zeroes: BROWSE's art reaches the
 *            panel as the grid's tiles, never as a full-frame blit)
 *   face     the cursor grid, under the two gates below
 *   scrim    the layout's touch scrim, OVER the face and UNDER the status
 *            band (docs/INTERACTION.md §4c); alpha 0 paints nothing
 *   band     lk_layer_ind: the clock/refusal, the battery arc, and this row
 *            declares LK_ARC_NONE so it owns no value arc there — the shapes
 *            as sketch ops, closed by the band's own flush
 *
 * No flush is taken between the face and the scrim, and that is a fact about
 * THIS page rather than an omission: the grid is immediate canvas paint
 * (c_rect / lk_pack_draw_tile / lk_text_draw_styled), so it opens no segment
 * that could land out of order. The one segment in this frame is the band's,
 * and it closes itself inside lk_layer_ind.
 *
 * ORDER IS THE INTERACTION CONTRACT. The scrim composites OVER the face —
 * a touch dims what it is about to change — and the status band is last
 * because status outranks content. The parity row proves the order holds by
 * diffing pixels, which is the only way z-order can be checked: a sequence
 * that painted the same shapes in another order would differ. */
void lk_browse_page_draw(lk_core *c) {
  int face_on;
  if (c == 0)
    return;
  /* The two gates lk_layer_menu applied, in its order: the menu layer's
   * visibility, then the polar-menu switch. One expression, so the face is
   * either drawn once or not at all. */
  face_on = c->reg.layers[2].visible != 0 && c->menu_polar != 0;

  lk_layout_wash(c);
  lk_layout_cover(c);

  if (face_on)
    lk_browse_draw(c);

  lk_layout_scrim(c);

  lk_layer_ind(c);
}
