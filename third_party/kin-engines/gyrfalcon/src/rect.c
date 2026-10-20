/* rect.c — filled rectangle + outline (4 bars). Integer only. */
#include "leafos_gfx_internal.h"

/* Defensive ceiling: the fill loop is O(w*h) and `y + h` must not wrap
 * `int`, so absurd extents are rejected. Every realistic panel (goldens use
 * w,h <= 128) takes the identical path; `long` ends only de-wrap the
 * overflow case. */
#define GFX_RECT_MAX_SIDE 4096

static void rect_fill_raw(lk_canvas *c, int x, int y, int w, int h,
                          lk_paint p) {
  if (w <= 0 || h <= 0)
    return;
  if (w > GFX_RECT_MAX_SIDE || h > GFX_RECT_MAX_SIDE)
    return;
  long x1 = (long)x + (long)w;
  long y1 = (long)y + (long)h;
  for (long yy = y; yy < y1; yy++) {
    for (long xx = x; xx < x1; xx++)
      gfx_plot(c, (int)xx, (int)yy, gfx_paint_bit(p, (int)xx, (int)yy));
  }
}

void gfx_rect(lk_canvas *c, int x, int y, int w, int h, lk_paint p) {
  if (c == NULL)
    return;
  gfx_op_begin(c);
  rect_fill_raw(c, x, y, w, h, p);
}

void gfx_rect_outline(lk_canvas *c, int x, int y, int w, int h, int t,
                      lk_paint p) {
  if (c == NULL)
    return;
  gfx_op_begin(c);
  if (w <= 0 || h <= 0 || t <= 0)
    return;
  /* `long` intermediates only de-wrap absurd `t` (int overflow past ~2^30);
   * realistic outlines take the identical branch. */
  if ((long)t * 2L >= (long)w || (long)t * 2L >= (long)h) {
    rect_fill_raw(c, x, y, w, h, p);
    return;
  }
  rect_fill_raw(c, x, y, w, t, p);                     /* top bar */
  rect_fill_raw(c, x, y + h - t, w, t, p);             /* bottom bar */
  rect_fill_raw(c, x, y + t, t, h - 2 * t, p);         /* left bar */
  rect_fill_raw(c, x + w - t, y + t, t, h - 2 * t, p); /* right bar */
}
