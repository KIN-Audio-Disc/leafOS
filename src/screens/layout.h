/* layout.h — the chrome every screen gets, drawn once (docs/SCREEN.md).
 *
 * WHAT THIS IS. The layout's five pieces, hoisted out of `lk_draw` (src/draw.c)
 * and `lk_layer_ind` (src/layers.c) so that "what every screen gets" is a file
 * with one answer in it instead of an ordering inside two functions that also
 * do other work. The bodies are in src/screens/layout.c, each one a
 * cut-and-paste of the block it came from, with the file:line recorded in that
 * file's header comment.
 *
 * WHAT IS NOT HERE. The ORDER. The scrim sits between the page's face and its
 * controls (docs/INTERACTION.md §4c) and the page hooks run in between, so
 * `lk_draw` still sequences the passes and calls these verbs in the frame's one
 * order. A layout verb is a WHAT; `lk_draw` owns the WHEN.
 *
 * THE ONE EXCEPTION, and it is a page's, not a verb's: a row that names the
 * `draw` slot of `lk_screen_page` (docs/SCREEN.md, 'the interface, one struct';
 * today HOME alone) draws its WHOLE frame in one function and calls these verbs
 * in ITS OWN order — wash, face, scrim, labels, lk_layer_ind — because a
 * picture read top to bottom is a page's own sequence, not a layout pass list.
 * `lk_draw` still owns the WHEN of that page too: it runs the one hook and
 * closes the sketch's segment (src/draw.c), so the frame cannot end with ops
 * unexecuted. The verbs below are unchanged by that: a page CALLS them, it does
 * not reshape them, and the five-pass path still exists verbatim for every row
 * that names no `draw`.
 *
 * The status band is NOT declared here: `lk_layer_ind` is part of the published
 * surface (include/leafos/leafos_core.h) and step 2 of the migration is a move,
 * so its declaration stays where every other caller already reads it. Its body
 * lives in src/screens/layout.c. */
#ifndef LK_LAYOUT_H
#define LK_LAYOUT_H

#include "leafos_core.h"

/* 1/5 — the backdrop wash: one flat BASE rect, every screen, every frame.
 * was src/draw.c:459-463 (inside lk_draw) */
void lk_layout_wash(lk_core *c);

/* 2/5 — release art, 1:1, on a screen whose capability row says it shows one.
 * The row is the layout's now too (src/screens/layout.c, k_screen_cover).
 * was src/draw.c:464-472 (inside lk_draw), row at src/draw.c:56-101 */
void lk_layout_cover(lk_core *c);

/* 3/5 — the touch scrim. Drawn by lk_draw BETWEEN the face and the controls;
 * this verb only paints it (alpha 0 paints nothing).
 * was src/draw.c:473-490 (inside lk_draw) */
void lk_layout_scrim(lk_core *c);

/* 4/5 — the bezel: the 13x3 back bar at 12 o'clock on every non-HOME screen.
 * Called from lk_layer_ind, at the point it has always been drawn (above the
 * context arc, below the battery arc).
 * was src/layers.c:1109-1121 (inside lk_layer_ind) */
void lk_layout_bezel(lk_core *c);

/* ── THE PAGE TABLE'S FACTS, READ BY NAME ─────────────────────────────────
 *
 * docs/SCREEN.md, 'the interface, one struct': `caps`, `arc` and `param` are
 * declared per screen in src/screens/pages.json and materialised into
 * src/screens/generated/pages.h. That header's rows are the addresses of
 * src/layers.c's STATIC page bodies, so it is included by exactly one TU
 * (src/layers.c) and no other unit can read the fields directly. These
 * readers are the seam: every unit that must ask what a screen DECLARES asks
 * here, and nothing outside src/layers.c switches on c->screen to answer a
 * capability question any more (docs/SCREEN.md, 'the screen test each
 * capability replaces').
 *
 * NONE OF THESE IS A SCREEN TEST, and the proof is in the table: PLAYLIST and
 * HISTORY carry an identical (caps, arc, param) triple and are two different
 * screens, so a reader can answer 'the wheel steps rows here' without
 * answering 'which screen is this'.
 *
 * A NULL core, or an id the table has no row for, declares NOTHING: every
 * reader returns 0. That is the same 'nothing' the switch chain's default
 * branch was, and it is why 0 is the safe answer rather than a guess.
 *
 * THE ONE FACT THE TABLE CANNOT DECLARE, so it is named here instead of being
 * discovered later: there is no RING capability, so HOME's item ring (the one
 * a legacy addressless tap indexes by sector) stays keyed by screen id in
 * src/input.c and src/tick.c. That is a gap in the declaration, not in this
 * header — adding the bit is a change to pages.json. */

/* The status band's context arc, as a VALUE: the parameter this screen
 * declares (LK_ARC_VOLUME -> c->volume, LK_ARC_SEEK -> c->seek) or 0 for
 * LK_ARC_NONE. The table's vocabulary is visible only in src/layers.c, so the
 * arc's value is resolved there; the painter paints what it is given and
 * chooses no parameter of its own. */
int lk_screen_arc_value(const lk_core *c);

/* Does this screen own the status band's RING at all (`arc` != LK_ARC_NONE)?
 *
 * NOT THE SAME QUESTION as lk_screen_arc_value above, which is 0 both for a
 * row that declares no arc and for one whose declared value happens to be 0
 * (volume 0 is a value, not an absence). The band paints two arcs in one
 * annulus — the page's parameter clockwise and the battery counter-clockwise —
 * and the battery is not a declaration, so it is drawn only where the row owns
 * the band. A row that declares LK_ARC_NONE paints no arc there at all, which
 * is what "arc = none" says and what docs/SCREEN.md's 'Where the declaration
 * and today's paint disagree' asks for. */
int lk_screen_declares_arc(const lk_core *c);

/* What the wheel drives here (LK_PARAM_*), one predicate per parameter. A
 * screen that declares LK_PARAM_NONE answers 0 to all three, which is what
 * makes 'no screen claims the wheel' a declaration instead of a fall-through. */
int lk_screen_wheel_volume(const lk_core *c);
int lk_screen_wheel_seek(const lk_core *c);
int lk_screen_wheel_cursor(const lk_core *c);

/* Capability predicates (LK_CAP_*). `steps_rows` is LK_CAP_LIST: the wheel's
 * cursor is a ROW here, one detent per row, not a cell in a grid. `draws_wedges`
 * is LK_CAP_WEDGES: the spoke band is a DRAWN control, so a tap in it is a
 * wedge verb and the transport state has a place to be shown. */
int lk_screen_steps_rows(const lk_core *c);
int lk_screen_draws_wedges(const lk_core *c);

/* THE PAGE'S CURSOR READBACK, read by name (docs/SCREEN.md, 'The cursor').
 *
 * `c->selection` is ONE int carrying THREE encodings — HOME's ring sector
 * (home_sel, while the ring is armed), BROWSE's row-major grid index
 * (row * LK_BROWSE_COLS + col, in c->browse.cursor) and the legacy field the
 * list screens and the two ringless/seek screens store as it is, with
 * PLAYLIST's two panes PACKED into it. This reader asks the page that owns the
 * encoding, so the decode lives in the unit that writes it and no unit outside
 * src/layers.c answers a cursor question with a screen test.
 *
 * The ENCODINGS DO NOT MOVE: each page's readback returns what the shared
 * readback (src/tick.c lk_selection) already returned for that screen, so the
 * wasm export lk_wasm_selection, every frame hash, the save blob and
 * sizeof(lk_core) are byte-identical across this seam. It returns the value as
 * stored, which is why a PLAYLIST answer is still one packed int and not two
 * fields: the packing exists so neither pane needs a store. */
int32_t lk_screen_cursor(const lk_core *c);

/* THE WHOLE-FRAME HOOK, read by name. Runs the page's `draw` slot and answers 1
 * when the row has one (the hook ran, whether or not it painted), 0 when it
 * does not (a NULL core, an unknown screen id, or a row that names no `draw`).
 *
 * It is a SEAM and not a second dispatch: `lk_draw` owns the frame's order and
 * its one branch — `if (lk_screen_draw_whole(c)) { ...close the sketch... }
 * else { the five legacy passes }` — and the page table itself stays in the one
 * TU that includes it (src/layers.c, screens/generated/pages.h). Nothing here
 * chooses an order, paints a pixel or touches the sketch's buffer. */
int lk_screen_draw_whole(lk_core *c);

#endif /* LK_LAYOUT_H */
