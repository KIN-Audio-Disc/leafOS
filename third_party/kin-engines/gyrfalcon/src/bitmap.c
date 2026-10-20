/* bitmap.c — 1-bpp stencil blit. Source stride = (w + 7) / 8, MSB = left.
 * Where the source bit is 1, plot gfx_paint_bit(p,x,y); where it is 0, leave
 * the target untouched, so an LK_OFF paint acts as an eraser mask. */
#include "leafos_gfx_internal.h"

void gfx_bitmap_1bpp(lk_canvas *c, int x, int y, int w, int h,
                     const uint8_t *bits, lk_paint p) {
  if (c == NULL)
    return;
  gfx_op_begin(c);
  if (w <= 0 || h <= 0 || bits == NULL)
    return;
  int src_stride = (w + 7) / 8; /* 8 source pixels per byte, MSB first */
  for (int yy = 0; yy < h; yy++) {
    for (int xx = 0; xx < w; xx++) {
      /* Source indexing is size_t-promoted; off-canvas (tx,ty) targets are
       * safe (gfx_plot clip-rejects them). */
      uint8_t byte = bits[(size_t)yy * (size_t)src_stride + (size_t)(xx >> 3)];
      if ((byte & gfx_bit_mask(xx)) != 0u) {
        int tx = x + xx, ty = y + yy;
        gfx_plot(c, tx, ty, gfx_paint_bit(p, tx, ty));
      }
    }
  }
}
