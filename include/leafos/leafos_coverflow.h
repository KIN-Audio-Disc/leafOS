/* leafos_coverflow.h — BROWSE's carousel: the iPod CoverFlow, integer-only.
 *
 * BROWSE no longer draws the 3x3 grid (52 px tiles at (42,42)); it draws a
 * horizontal carousel modelled on the iPod CoverFlow (CoverFlow.swift gist,
 * aheze/2244ba744ec486bc936c0dbc97da8edc): one cover centred and large, the
 * others flanking it behind it, smaller and horizontally foreshortened with
 * distance, all snapping so the cursor cover is the centred one.
 *
 * THE MAPPING. The model did not move (leafos_browse.h): the cursor is one
 * linear int, wheel detents clamp it into [0, count-1] (lk_browse_step). The
 * carousel is a VIEW over it:
 *
 *   centred index    = lk_coverflow_wrap(cursor, count) — the gist's
 *                      snappedToIndex: rawIndex % count. The cursor is
 *                      already in [0, count) on every wheel path, so the
 *                      wrap is the identity there; it exists for a cursor
 *                      parked past the end (an unmount under it) and for the
 *                      SIDE covers, whose indices wrap around the catalogue
 *                      exactly the way the gist's duplicated collection view
 *                      does (items[n % count] for n past the end).
 *   side cover at d  = lk_coverflow_wrap(cursor + d, count), d in -3..3.
 *
 * The wrap is a pure function, so "infinite" costs nothing: there is no
 * duplicated array and no scroll offset — offsets are computed from the
 * cursor at draw time and every index is reduced mod count.
 *
 * THE CENTRE. The centred cover is the 176x176 MEDALLION
 * (LK_MEDALLION_D, the r88 circle at (120,120)) painted by
 * lk_pack_draw_medallion — the rotated snapshot, circle-clipped, dithered
 * at the destination pixel. When there is no medallion (no pack mounted, or
 * the centred release carries none, so the snapshot is not ready) the
 * centre is the 52 px TILE instead: placeholder ink, the tile art over it
 * when the release has one, the SELECTION frame, the folded-title caption —
 * the grid tile, alone, in the middle.
 *
 * THE SIDES. Side covers are TILE art (peeked via lk_pack_art and drawn
 * scaled through lk_image_draw) at per-distance integer geometry:
 * (lk_coverflow_cover_geom, dist 1..3). Scale, tilt and the vertical rise
 * are one table, no float, no log: the gist's continuous tilt/scale/offset
 * curve is QUANTIZED into three rows, because the panel has room for three
 * peeks behind a 176 px centre and a step table is the same lie a float
 * curve tells at that size, only cheaper. Tilt is HORIZONTAL
 * foreshortening — a cover rotated about the vertical axis projects
 * narrower, not skewed (the iPod look) — so width shrinks faster than
 * height with distance (w/h goes 0.85 -> 0.76 -> 0.69); the x offset follows
 * the gist's diminishing curve (right edges 228 -> 236 -> 240, so the
 * visible sliver past the nearer cover's edge shrinks 20 -> 8 -> 4 px) and
 * the far covers rise toward the horizon by 4 px a step. Alpha falls with
 * distance. Draw order is far -> near, centre last: nearer covers (and the
 * centre) paint over the ones behind them, the gist's zIndex rule.
 *
 * REFLECTION / SHADOW. One ellipse under the centre (c_ellipse, in the
 * dim accent ink) stands for both: the gist's shadow, here below the 176
 * circle's bottom edge, inside the aperture. It is drawn BEFORE the
 * centre, so the centre covers its top.
 *
 * Integer only, no heap, no float, no RNG, no clock. The only buffer is
 * the module art scratch below it — a static 52x52 RGB444 buffer reused
 * per cover, filled by lk_pack_art immediately before the draw that reads
 * it, exactly pack.c's tile scratch discipline: a buffer, not state.
 */
#ifndef LEAFOS_COVERFLOW_H
#define LEAFOS_COVERFLOW_H

#include <stdint.h>

struct lk_core;

/* Panel geometry, in px. The panel is 240x240; the centre cover is the
 * medallion circle, diameter 176 (LK_MEDALLION_D, LK_MEDALLION_R = 88)
 * centred on the aperture centre (120,120). */
#define LK_COVERFLOW_CX 120
#define LK_COVERFLOW_CY 120
#define LK_COVERFLOW_CENTER_D 176
#define LK_COVERFLOW_CENTER_R 88
/* Side covers drawn each way: the table has three rows (one per distance). */
#define LK_COVERFLOW_SIDE_MAX 3

/* The gist's infinite wrap, reduced to one int: index mod count, always in
 * [0, count). count <= 0 means "no items": nothing to wrap into, so -1 (the
 * one value that is never a valid cover). A negative index wraps up, as
 * (cursor - 1) at cursor 0 must name the last cover, not -1. */
int32_t lk_coverflow_wrap(int32_t index, int32_t count);

/* The cover shown at `offset` from the cursor: wrap(cursor + offset).
 * offset 0 is the centred cover (the gist's snapped index). */
int32_t lk_coverflow_index_at(int32_t cursor, int32_t offset, int32_t count);

/* One side cover's integer geometry. `dist` is signed: -3..-1 the left
 * covers, +1..+3 the right ones (0 and |dist| > 3 are "no cover": the
 * function returns 0 and writes nothing). `w`/`h` are the drawn size in px
 * (the tilt is w < h, foreshortened), `xoff` the offset of the cover's
 * centre from the panel centre in px (signed: negative left, positive
 * right), `yoff` the vertical offset of the cover's centre from the panel
 * centre (<= 0: far covers rise), `alpha` the draw opacity (255 at the
 * centre, falling with distance). All out params are plain int so the
 * falloff table is one switch-free array read; NULL out params are
 * skipped. Integer only, no heap. */
int lk_coverflow_cover_geom(int32_t dist, int32_t *w, int32_t *h,
                            int32_t *xoff, int32_t *yoff, int32_t *alpha);

/* The cover slot under a panel pixel: *offset_out = 0 at the centre
 * medallion circle, +-1..+-3 on the side cover rects, and the function
 * returns 1. Off the carousel entirely (wash, shadow, bezel) it returns 0
 * and writes nothing. The returned offset is relative to the CENTRED
 * index: the caller adds it to the cursor (browse.c lk_browse_cell_at).
 * Y is checked against the rects, so a pixel in the shadow ellipse below
 * the centre is not a cover. */
int lk_coverflow_offset_at(int px, int py, int32_t *offset_out);

/* The carousel paint (coverflow.c): the whole BROWSE face — sides far to
 * near, shadow, centre — in the page's order (wash and scrim are the
 * layout's). Reads the crate / release list and the browse cursor; writes
 * no model state. lk_browse_draw delegates here, so the page and the
 * table keep naming lk_browse_draw. */
void lk_coverflow_draw(struct lk_core *c);

#endif /* LEAFOS_COVERFLOW_H */
