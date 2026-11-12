/* screens/playlist/page.c — PLAYLIST's page: the whole frame, in ONE draw().
 *
 * ── PLAYLIST IS ONE HOOK NOW, AND IT IS THE FOURTH PORT ───────────────────
 *
 * The row in src/screens/table.h names `draw: lk_playlist_page_draw` and
 * nothing else: the `menu` slot PLAYLIST used to fill is GONE from its row (the
 * slot stays in the struct for the one screen that has not moved), so `lk_draw`
 * runs this one function and closes the sketch's segment (src/draw.c). What
 * this file owns is the FRAME'S SEQUENCE, and only that:
 *
 *   wash -> cover -> the list face -> the scrim -> the status band
 *
 * docs/SCREEN.md, 'the interface, one struct' (the PLAYLIST paragraph), carries
 * the argument for the sequence; this file carries the sequence.
 *
 * ── THE FACE IS NOT THIS FILE'S, AND THAT IS THE POINT ────────────────────
 *
 * `lk_playlist_draw` — the title, the six-row window, the accent mark on the
 * cursor row, the right-aligned counts, the EDIT pane's rows — stays the
 * EXPORTED body in src/screens_playlist.c, declared in
 * include/leafos/leafos_core.h, BYTE-IDENTICAL and named by no row any more.
 * This page CALLS it. It does not re-spell it, move it, rename it or rewrite one
 * of its emission lines, so the list cannot disagree with the face the host can
 * still call and the published surface does not move. Everything the list draws
 * is therefore what it drew before this change:
 *
 *   the title and the row labels      lk_text_draw_styled — the MSDF façade
 *   the counts, right-aligned         lk_text_draw_styled, the small step
 *   the 3 px SELECTION cursor bar     c_line, src/screens_playlist.c
 *
 * NONE OF THAT MOVED ONTO THE WIRE IN THIS CHANGE. There is no new op, no
 * opcode and no export: the page runs the same canvas paint in the same order
 * under the same gates, and the only thing that changed is WHICH FUNCTION
 * sequences the frame around it. The parity row (tests/test_playlist_parity.c)
 * is what holds that to a measurement instead of a sentence: the old sequence
 * and this one are run over the same core in every list state and the RGB888
 * work buffer, the RGB222 panel bytes, gfx_ops, touched_pixels, cycles_est and
 * the frame hash are diffed.
 *
 * THE CURSOR BAR IS STILL c_line, AND THE REASON IS MEASURED ELSEWHERE. The
 * wire's only line verb (`line`, op 5) carries a frozen RGB565 colour word and
 * no alpha, so the SELECTION token (80,140,255) would land as its round trip
 * (82,142,255) — the PLAYING-divider argument, whose teeth arm
 * (tests/test_playing_parity.c) measures the exact drift. A 3 px bar repainted
 * in another ink is a pixel change, which is the one thing this port does not
 * do. The row names, the counts and the entry handles are the same façade for
 * the same reason: `leafos.text-blit-on-wire` owns that fork, not this change.
 *
 * ── THE TWO GATES ARE THE TWO lk_layer_menu APPLIED ───────────────────────
 *
 * The face was drawn by src/layers.c lk_layer_menu, which refused twice: the
 * menu layer's visibility flag (`reg.layers[2].visible`) and the polar-menu
 * switch (`c->menu_polar`). Both live HERE now, in one place and in the same
 * order, because `lk_draw` no longer calls that layer for this screen. Off
 * either, PLAYLIST is the wash, the scrim and the status band — the same frame
 * the layer switches pinned before the port (tests/test_playlist_parity.c runs
 * both states, with the face off, and gets zero differing pixels).
 *
 * The other three passes are NOT gates this page forgot: PLAYLIST's row names
 * no `gfx`, no `ctrl` and no `text`, and never did, so there is nothing for them
 * to draw. `lk_layer_ind` is not a row hook at all — the status band belongs to
 * the layout and is called directly by every page and by the legacy arm alike
 * (src/screens/layout.c).
 *
 * THE CURSOR ENCODING DOES NOT MOVE. `c->selection` still carries the two panes
 * packed (below LK_PLAYLIST_EDIT_BASE a LIST row, at or above it slot/row), the
 * page neither reads nor writes it, and `lk_playlist_cursor_readback` answers
 * exactly what it answered before (src/screens_playlist.c). This file draws; it
 * does not decode.
 *
 * Integer only, allocation-free, no clock in the draw path (AGENTS.md §2).
 */
#include "leafos_core.h"

/* The chrome this page CALLS in its own order: the backdrop wash, the 1:1 art
 * site and the touch scrim (src/screens/layout.c). This file lives one
 * directory deeper than the header, so the include names the hop — the same
 * reason src/screens/browse/page.c writes "../layout.h". The status band is
 * NOT declared here: `lk_layer_ind` is published surface (leafos_core.h) and
 * its body is the layout's. `lk_playlist_draw` is published surface too, so it
 * needs no local declaration: a second spelling of a signature is a thing that
 * can drift. */
#include "../layout.h"

/* ── PLAYLIST's ONE draw: the whole picture, top to bottom ───────────────
 *
 *   wash     the layout's backdrop (theme BASE, one rect) — every screen
 *   cover    the layout's 1:1 art site, CALLED rather than omitted so this
 *            page's sequence is the frame's and not a subset of it chosen
 *            here. It is a no-op on this row by the layout's own capability
 *            table (k_screen_cover is all zeroes: PLAYLIST's art is not a
 *            full-frame blit — this row declares no LK_CAP_COVER)
 *   face     the list + its edit pane (lk_playlist_draw, src/screens_playlist.c),
 *            under the two gates below
 *   scrim    the layout's touch scrim, OVER the face and UNDER the status
 *            band (docs/INTERACTION.md §4c); alpha 0 paints nothing
 *   band     lk_layer_ind: the clock/refusal, the battery arc, and this row
 *            declares LK_ARC_NONE so it owns no value arc there — the shapes
 *            as sketch ops, closed by the band's own flush
 *
 * No flush is taken between the face and the scrim, and that is a fact about
 * THIS page rather than an omission: the list is immediate canvas paint (c_line
 * for the cursor bar, lk_text_draw_styled for every glyph run), so it opens no
 * segment that could land out of order. The one segment in this frame is the
 * band's, and it closes itself inside lk_layer_ind — the same shape BROWSE's
 * page has.
 *
 * ORDER IS THE INTERACTION CONTRACT. The scrim composites OVER the face — a
 * touch dims what it is about to change — and the status band is last because
 * status outranks content. The parity row proves the order holds by diffing
 * pixels, which is the only way z-order can be checked: a sequence that painted
 * the same shapes in another order would differ. */
void lk_playlist_page_draw(lk_core *c) {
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
    lk_playlist_draw(c);

  lk_layout_scrim(c);

  lk_layer_ind(c);
}
