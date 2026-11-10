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

#endif /* LK_LAYOUT_H */
