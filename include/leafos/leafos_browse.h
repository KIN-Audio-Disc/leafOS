/* leafos_browse.h — BROWSE: the cursor grid (leafos navigation, kestrel era).
 *
 * BROWSE is the crate as a grid, not a ring: a row-major cursor over
 * LK_BROWSE_COLS columns with wrap at the row end, virtual (unbounded)
 * rows, and a liked-only filter mode. The model is pure arithmetic over
 * the cursor cell index — no pixels, no angles, no second navigation
 * table: pointer resolution on this screen is cell geometry
 * (lk_browse_cell_at), sector/wedge resolution everywhere else is
 * kestrel's (kestrel_resolve, input.c).
 *
 * THE GRID GEOMETRY (render contract, browse.c lk_browse_draw): 52 px
 * tiles in the inscribed square of the r120 aperture — 3 columns x 3
 * visible rows = 156 px, centred at (120,120), so tile (col,row) covers
 * [42 + 52*col, 42 + 52*col + 52) x [42 + 52*row, ...). The cursor tile
 * carries the SELECTION token at full alpha; every other visible tile
 * carries it dimmed. A viewport of LK_BROWSE_ROWS_SHOWN rows follows the
 * cursor (lk_browse_view_row); rows past the item count draw empty.
 *
 * Integer only, no heap, no float, no RNG, no clock: the cursor is one
 * int32, the filter one int32, and every entry point no-ops on a NULL
 * context.
 */
#ifndef LEAFOS_BROWSE_H
#define LEAFOS_BROWSE_H

#include <stdint.h>

/* The grid is 3 columns of 52 px tiles: 156 px in a 240 px panel, centred
 * so the square sits inside the r120 aperture with room for the bezel
 * chrome (status arcs, back bar) around it. */
#define LK_BROWSE_COLS 3
#define LK_BROWSE_TILE_PX 52
#define LK_BROWSE_X0 42
#define LK_BROWSE_Y0 42
#define LK_BROWSE_ROWS_SHOWN 3

typedef struct {
  int32_t cursor; /* linear cell index, row-major; row >= 0, unbounded above */
  int32_t filter; /* 0 = every row; nonzero = liked rows only */
} lk_browse_t;

/* Park the cursor on cell 0 with the filter off. */
void lk_browse_init(lk_browse_t *b);

/* Move the cursor: dx steps across columns (wraps at the row end, both
 * directions — cell (2,r) + 1 is (0,r)), dy steps down rows (row 0 is the
 * floor: moving up from row 0 stays). Rows above 0 are unbounded — the grid
 * is virtual, so a move never refuses, it only relocates. */
void lk_browse_move(lk_browse_t *b, int32_t dx, int32_t dy);

/* Set the cursor absolutely (negative clamps to 0); read it back. A NULL
 * context reads 0. */
void lk_browse_set(lk_browse_t *b, int32_t cursor);
int32_t lk_browse_cursor(const lk_browse_t *b);
int32_t lk_browse_col(const lk_browse_t *b);
int32_t lk_browse_row(const lk_browse_t *b);

/* The liked-only filter: nonzero shows liked rows, 0 shows every row. */
void lk_browse_filter_set(lk_browse_t *b, int32_t on);
int32_t lk_browse_filter(const lk_browse_t *b);

/* Visibility of item idx: 1 when 0 <= idx < count and (filter off or the
 * liked bit for idx is set in liked_mask, one bit per crate row), else 0.
 * A NULL context reports nothing visible. */
int lk_browse_visible(const lk_browse_t *b, int32_t idx, int32_t count,
                      uint32_t liked_mask);

/* The viewport: the first of the LK_BROWSE_ROWS_SHOWN rows the render
 * draws. Rows 0..2 while the cursor lives in them; once it leaves, the
 * window follows with one row of context above
 * (view = row - 1, never negative). */
int32_t lk_browse_view_row(const lk_browse_t *b);

/* The cell under a panel pixel, or -1 outside the drawn square. view_row
 * is the viewport lk_browse_view_row reported; a cell past any item count
 * is still a cell (empty tiles draw hollow) — the caller decides what an
 * empty cell means. */
int32_t lk_browse_cell_at(int px, int py, int32_t view_row);

/* The grid render (browse.c): LK_BROWSE_ROWS_SHOWN rows of tiles from the
 * viewport, labelled with the crate's identity handles, cursor accented.
 * Forward-declared on the core to keep this header free of the core's own
 * include (browse.c includes both). */
struct lk_core;
void lk_browse_draw(struct lk_core *c);

#endif /* LEAFOS_BROWSE_H */
