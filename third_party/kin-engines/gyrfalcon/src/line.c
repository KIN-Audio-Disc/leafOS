/* line.c — integer Bresenham line (int arithmetic only, no float). Steps
 * sx/sy are always +1/-1; off-canvas endpoints are safe (gfx_plot
 * clip-rejects every plotted pixel). */
#include "leafos_gfx_internal.h"

static int gfxi_abs(int v) { return v < 0 ? -v : v; }

void gfx_line(lk_canvas *c, int x0, int y0, int x1, int y1, lk_paint p) {
  if (c == NULL)
    return;
  gfx_op_begin(c);

  int dx = gfxi_abs(x1 - x0);
  int dy = -gfxi_abs(y1 - y0);
  int sx = x0 < x1 ? 1 : -1;
  int sy = y0 < y1 ? 1 : -1;
  int err = dx + dy;

  for (;;) {
    gfx_plot(c, x0, y0, gfx_paint_bit(p, x0, y0));
    if (x0 == x1 && y0 == y1)
      break;
    int e2 = 2 * err; /* Bresenham's doubled-error decision term */
    if (e2 >= dy) {
      err += dy;
      x0 += sx;
    }
    if (e2 <= dx) {
      err += dx;
      y0 += sy;
    }
  }
}
