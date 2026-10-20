/* text.c — 6x8 bitmap text (LK_FONT_6X8). Each glyph is 6 column bytes; bit
 * (byte >> row) & 1 is the pixel at that row (row 0 = top). Every set bit goes
 * through gfx_plot, so text participates in dirty tracking and cost counting.
 */
#include "leafos_gfx_internal.h"

void gfx_text(lk_canvas *c, int x, int y, lk_font_id f, const char *s,
              lk_paint p) {
  if (c == NULL)
    return;
  gfx_op_begin(c);
  if (s == NULL)
    return;
  if (f != LK_FONT_6X8)
    return;

  int cx = x;
  for (; *s != '\0'; s++) {
    unsigned int ch = (unsigned char)*s;
    if (ch < 32u || ch > 127u)
      ch = 63u; /* '?' */
    const uint8_t *g = font_6x8[ch - 32u];
    for (int col = 0; col < 6; col++) {
      uint8_t bits = g[col];
      for (int row = 0; row < 8; row++) {
        if (((bits >> (unsigned)row) & 1u) != 0u) {
          int px = cx + col, py = y + row;
          gfx_plot(c, px, py, gfx_paint_bit(p, px, py));
        }
      }
    }
    cx += 6;
  }
}
