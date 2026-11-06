/* browse.c — BROWSE: the cursor grid (model + render).
 *
 * The model is pure cursor arithmetic (leafos_browse.h): row-major index,
 * wrap at the row end, unbounded rows, liked-only filter. The render draws
 * LK_BROWSE_ROWS_SHOWN rows of LK_BROWSE_COLS 52 px tiles in the inscribed
 * square (x0 = y0 = 42), labelled with the crate's identity handles, the
 * cursor tile at full SELECTION and the rest dimmed — the same two-ink
 * discipline the kestrel ring keeps (layers.c): geometry separates the
 * tiles, one accent marks the cursor, there is no fourth colour.
 *
 * Integer only, no heap, no float, no RNG, no clock. The render reads the
 * crate (count, ids) and the liked mask for the filter; it writes no model
 * state.
 */
#include "leafos_browse.h"

#include "leafos_core.h"

#include "radial.h" /* tile ornament constants only (no angle table) */

void lk_browse_init(lk_browse_t *b) {
  if (b == 0)
    return;
  b->cursor = 0;
  b->filter = 0;
}

void lk_browse_move(lk_browse_t *b, int32_t dx, int32_t dy) {
  int32_t row, col;
  if (b == 0)
    return;
  if (b->cursor < 0)
    b->cursor = 0;
  row = b->cursor / (int32_t)LK_BROWSE_COLS;
  col = b->cursor % (int32_t)LK_BROWSE_COLS;
  /* Wrap at the row end, both directions: the row is a ring of
   * LK_BROWSE_COLS cells, so (2,r)+1 is (0,r) and (0,r)-1 is (2,r). */
  col = (col + dx) % (int32_t)LK_BROWSE_COLS;
  if (col < 0)
    col += (int32_t)LK_BROWSE_COLS;
  /* Rows are virtual: down is unbounded, up floors at row 0. */
  row += dy;
  if (row < 0)
    row = 0;
  b->cursor = row * (int32_t)LK_BROWSE_COLS + col;
}

void lk_browse_set(lk_browse_t *b, int32_t cursor) {
  if (b == 0)
    return;
  b->cursor = cursor < 0 ? 0 : cursor;
}

int32_t lk_browse_cursor(const lk_browse_t *b) {
  if (b == 0)
    return 0;
  return b->cursor < 0 ? 0 : b->cursor;
}

int32_t lk_browse_col(const lk_browse_t *b) {
  int32_t c;
  if (b == 0)
    return 0;
  c = lk_browse_cursor(b) % (int32_t)LK_BROWSE_COLS;
  return c < 0 ? c + (int32_t)LK_BROWSE_COLS : c;
}

int32_t lk_browse_row(const lk_browse_t *b) {
  if (b == 0)
    return 0;
  return lk_browse_cursor(b) / (int32_t)LK_BROWSE_COLS;
}

void lk_browse_filter_set(lk_browse_t *b, int32_t on) {
  if (b == 0)
    return;
  b->filter = on != 0 ? 1 : 0;
}

int32_t lk_browse_filter(const lk_browse_t *b) {
  if (b == 0)
    return 0;
  return b->filter != 0 ? 1 : 0;
}

int lk_browse_visible(const lk_browse_t *b, int32_t idx, int32_t count,
                      uint32_t liked_mask) {
  if (b == 0)
    return 0;
  if (idx < 0 || idx >= count)
    return 0;
  if (b->filter == 0)
    return 1;
  if (idx >= 32)
    return 0;
  return ((liked_mask >> idx) & 1u) != 0u ? 1 : 0;
}

int32_t lk_browse_view_row(const lk_browse_t *b) {
  int32_t row = lk_browse_row(b);
  if (row <= (int32_t)(LK_BROWSE_ROWS_SHOWN - 1))
    return 0;
  return row - 1;
}

int32_t lk_browse_cell_at(int px, int py, int32_t view_row) {
  int32_t col, row;
  if (view_row < 0)
    view_row = 0;
  col = (int32_t)((px - LK_BROWSE_X0) / LK_BROWSE_TILE_PX);
  row = (int32_t)((py - LK_BROWSE_Y0) / LK_BROWSE_TILE_PX);
  if (px < LK_BROWSE_X0 || py < LK_BROWSE_Y0)
    return -1;
  if (col < 0 || col >= (int32_t)LK_BROWSE_COLS)
    return -1;
  if (row < 0 || row >= (int32_t)LK_BROWSE_ROWS_SHOWN)
    return -1;
  return (view_row + row) * (int32_t)LK_BROWSE_COLS + col;
}

/* One tile's ink: the cursor tile is the SELECTION token at full alpha,
 * every other VISIBLE tile the same token at the accent-dim role. The
 * ring's slice dim (44) is NOT reused here: measured, 44/255 of the accent
 * over the black wash lands at work (14,24,44), which quantises to the wash
 * byte — an invisible tile is a missing tile. The dim role (96) lands at
 * (30,52,96), one step up on two channels: dark, not black, and provably
 * not the cursor (the render gate asserts the order). An empty cell (past
 * the crate count, or filtered out) draws nothing: a hole is honest, a
 * labelled tile for no record would be a lie. */
static lk_rgba tile_ink(const lk_core *c, int is_cursor) {
  lk_rgba o;
  if (is_cursor) {
    o.a = LEAFOS_STYLE_ACCENT_ALPHA;
  } else {
    o.a = (uint8_t)LEAFOS_STYLE_ACCENT_DIM_ALPHA;
  }
  o.r = c->reg.tokens.ac_r;
  o.g = c->reg.tokens.ac_g;
  o.b = c->reg.tokens.ac_b;
  return o;
}

void lk_browse_draw(lk_core *c) {
  int32_t view;
  int32_t cursor;
  int r, col;
  if (c == 0)
    return;
  view = lk_browse_view_row(&c->browse);
  cursor = lk_browse_cursor(&c->browse);
  for (r = 0; r < (int)LK_BROWSE_ROWS_SHOWN; r++) {
    for (col = 0; col < (int)LK_BROWSE_COLS; col++) {
      int32_t cell = (view + (int32_t)r) * (int32_t)LK_BROWSE_COLS + (int32_t)col;
      int x = LK_BROWSE_X0 + col * (int)LK_BROWSE_TILE_PX;
      int y = LK_BROWSE_Y0 + r * (int)LK_BROWSE_TILE_PX;
      int n = (int)c->reg.crate.count;
      if (cell < 0 || cell >= (int32_t)n)
        continue; /* past the items: an honest hole, not a tile */
      if (lk_browse_visible(&c->browse, cell, n, c->playing_liked) == 0)
        continue; /* filtered out: the same honest hole */
      c_rect(&c->cc, x + 1, y + 1, (int)LK_BROWSE_TILE_PX - 2,
             (int)LK_BROWSE_TILE_PX - 2,
             lk_cpaint_solid(tile_ink(c, cell == cursor ? 1 : 0)));
      /* The identity handle, TEXT ink at the label-small step: 6 glyphs at
       * em 9 sit ~30 px wide in a 52 px tile with a 6 px left margin and a
       * mid-tile baseline. */
      {
        const char *id = c->reg.crate.ids[cell];
        int len = 0;
        lk_text_style_t st;
        while (len < LK_ARTID_LEN && id[len] != '\0')
          len += 1;
        st.tracking_q8 = 0;
        st.word_q8 = 0;
        st.align = LK_TEXT_ALIGN_LEFT;
        st.flags = 0;
        (void)lk_text_draw_styled(c, x + 6, y + 32, id, len,
                                  LEAFOS_STYLE_TYPE_LABEL_SMALL_EM_PX, 0,
                                  (uint8_t)LK_TOKEN_TEXT, &st);
      }
    }
  }
}
