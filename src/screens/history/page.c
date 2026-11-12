/* screens/history/page.c — HISTORY's page: the whole frame, in ONE draw().
 *
 * ── HISTORY IS ONE HOOK NOW, AND IT IS THE FIFTH PORT ─────────────────────
 *
 * The row in src/screens/table.h names `draw: lk_history_page_draw` and nothing
 * else: the `menu` slot HISTORY used to fill is GONE from its row, so `lk_draw`
 * runs this one function and closes the sketch's segment (src/draw.c). What
 * this file owns is the FRAME'S SEQUENCE, and only that:
 *
 *   wash -> cover -> the timeline face -> the scrim -> the status band
 *
 * docs/SCREEN.md, 'the interface, one struct' (the HISTORY paragraph), carries
 * the argument for the sequence; this file carries the sequence.
 *
 * ── THE FACE IS NOT THIS FILE'S, AND THAT IS THE POINT ────────────────────
 *
 * `lk_history_draw` — the title, the four session rows, each row's 1 px rule,
 * its stamp ("YYYY-MM-DD HH:MM" or exactly "UNTIMED"), its entry handle pair,
 * and the 3 px accent bar on the cursor row — stays the EXPORTED body in
 * src/screens_history.c, declared in include/leafos/leafos_core.h, and this
 * change does not touch one byte of it. This page CALLS it. It does not
 * re-spell it, move it, rename it or rewrite one of its emission lines, so the
 * timeline cannot disagree with the face the host can still call and the
 * published surface does not move. Everything the timeline draws is therefore
 * what it drew before this change:
 *
 *   the four 1 px separator rules  c_line, src/screens_history.c
 *   the 3 px SELECTION cursor bar  c_line, src/screens_history.c
 *   the title and the row stamps   lk_text_draw_styled — the MSDF façade
 *   the "R<id>T<n>" entry handles  lk_text_draw_styled, right-aligned
 *   the UNTIMED stamp              lk_history_stamp's refusal to invent 00:00,
 *                                  drawn through the same façade
 *
 * The HISTORY hook is `lk_history_page_draw` and not `lk_history_draw` for
 * exactly BROWSE's and PLAYLIST's reason: one name is the picture, the other is
 * the frame the picture sits in. A row that named the painter would make the
 * exported body a row hook and the published signature a thing that can drift.
 *
 * NONE OF THAT MOVED ONTO THE WIRE IN THIS CHANGE. There is no new op, no
 * opcode and no export: the page runs the same canvas paint in the same order
 * under the same gates, and the only thing that changed is WHICH FUNCTION
 * sequences the frame around it. The parity row (tests/test_history_parity.c)
 * is what holds that to a measurement instead of a sentence: the old sequence
 * and this one are run over the same core in every timeline state — including
 * the committed seven-session fixture loaded through lk_user_load — and the
 * RGB888 work buffer, the RGB222 panel bytes, gfx_ops, touched_pixels,
 * cycles_est and the frame hash are diffed.
 *
 * THE SEPARATOR RULES AND THE CURSOR BAR ARE STILL c_line, AND THE REASON IS
 * MEASURED ELSEWHERE. The wire's only line verb (`line`, op 5) carries a frozen
 * RGB565 colour word and no alpha, so the SELECTION token (80,140,255) would
 * land as its round trip (82,142,255) — the PLAYING-divider argument, whose
 * teeth arm (tests/test_playing_parity.c) measures the exact drift (252
 * work-buffer positions and 22 panel bytes on every PLAYING frame). Both the
 * rules and the bar are 1..3 px hairlines repainted in another ink would be a
 * pixel change, which is the one thing this port does not do. The title, the
 * stamps and the entry handles are the same MSDF façade for the same reason:
 * `leafos.text-blit-on-wire` owns that fork, not this change.
 *
 * ── THE TWO GATES ARE THE TWO lk_layer_menu APPLIED ───────────────────────
 *
 * The face was drawn by src/layers.c lk_layer_menu, which refused twice: the
 * menu layer's visibility flag (`reg.layers[2].visible`) and the polar-menu
 * switch (`c->menu_polar`). Both live HERE now, in one place and in the same
 * order, because `lk_draw` no longer calls that layer for this screen. Off
 * either, HISTORY is the wash, the scrim and the status band — the same frame
 * the layer switches pinned before the port (tests/test_history_parity.c runs
 * both states, with the face off, and gets zero differing pixels).
 *
 * The other three passes are NOT gates this page forgot: HISTORY's row names no
 * `gfx`, no `ctrl` and no `text`, and never did, so there is nothing for them
 * to draw. `lk_layer_ind` is not a row hook at all — the status band belongs to
 * the layout and is called directly by every page and by the legacy arm alike
 * (src/screens/layout.c).
 *
 * THE CURSOR ENCODING DOES NOT MOVE. `c->selection` still carries the plain row
 * index (the third of its three encodings), the page neither reads nor writes
 * it, and `lk_history_cursor_readback` answers exactly what it answered before
 * (src/screens_history.c). This file draws; it does not decode.
 *
 * Integer only, allocation-free, no clock in the draw path (AGENTS.md §2).
 */
#include "leafos_core.h"

/* The chrome this page CALLS in its own order: the backdrop wash, the 1:1 art
 * site and the touch scrim (src/screens/layout.c). This file lives one
 * directory deeper than the header, so the include names the hop — the same
 * reason src/screens/browse/page.c and src/screens/playlist/page.c write
 * "../layout.h". The status band is NOT declared here: `lk_layer_ind` is
 * published surface (leafos_core.h) and its body is the layout's.
 * `lk_history_draw` is published surface too, so it needs no local
 * declaration: a second spelling of a signature is a thing that can drift. */
#include "../layout.h"

/* ── HISTORY's ONE draw: the whole picture, top to bottom ────────────────
 *
 *   wash     the layout's backdrop (theme BASE, one rect) — every screen
 *   cover    the layout's 1:1 art site, CALLED rather than omitted so this
 *            page's sequence is the frame's and not a subset of it chosen
 *            here. It is a no-op on this row by the layout's own capability
 *            table (k_screen_cover is all zeroes, and this row declares no
 *            LK_CAP_COVER: HISTORY's art is not a full-frame blit)
 *   face     the session timeline (lk_history_draw, src/screens_history.c),
 *            under the two gates below
 *   scrim    the layout's touch scrim, OVER the face and UNDER the status
 *            band (docs/INTERACTION.md §4c); alpha 0 paints nothing
 *   band     lk_layer_ind: the clock/refusal, the battery arc, and this row
 *            declares LK_ARC_NONE so it owns no value arc there — the shapes
 *            as sketch ops, closed by the band's own flush
 *
 * No flush is taken between the face and the scrim, and that is a fact about
 * THIS page rather than an omission: the timeline is immediate canvas paint
 * (c_line for the rules and the cursor bar, lk_text_draw_styled for every glyph
 * run), so it opens no segment that could land out of order. The one segment in
 * this frame is the band's, and it closes itself inside lk_layer_ind — the same
 * shape BROWSE's and PLAYLIST's pages have.
 *
 * ORDER IS THE INTERACTION CONTRACT. The scrim composites OVER the face — a
 * touch dims what it is about to change — and the status band is last because
 * status outranks content. The parity row proves the order holds by diffing
 * pixels, which is the only way z-order can be checked: a sequence that painted
 * the same shapes in another order would differ. */
void lk_history_page_draw(lk_core *c) {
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
    lk_history_draw(c);

  lk_layout_scrim(c);

  lk_layer_ind(c);
}
