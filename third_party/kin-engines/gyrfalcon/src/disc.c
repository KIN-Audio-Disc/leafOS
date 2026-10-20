/* disc.c — integer filled disc via the circle inequality x^2 + y^2 <= r^2
 * (the same boundary the midpoint algorithm traces). One plot per pixel, so
 * `touched_pixels` equals the disc's pixel count. No float (D2). */
#include "leafos_gfx_internal.h"

/* Defensive ceiling: r*r must stay in `int` (overflows past r ~ 46340) and
 * the loop is O(r^2), so absurd radii are rejected. Every realistic panel
 * (128x128 goldens use r <= 48) takes the identical path.
 *
 * NOT unified with the colour path's C_DISC_MAX_R (512, color.c): the mono
 * and colour rasterisers carry independent shipped ceilings, so a radius
 * above 512 no-ops on the colour path while the mono path still draws it up
 * to 4096. Both values are deliberate; do not converge them without a
 * behaviour review. The per-pixel action differs too (mono gfx_plot +
 * gfx_paint_bit vs colour c_plot + c_paint_at, plus the colour TEXEL skip),
 * so the two loops stay separate; see the twin note in color.c's c_disc. */
#define GFX_DISC_MAX_R 4096

void gfx_disc(lk_canvas *c, int cx, int cy, int r, lk_paint p) {
  if (c == NULL)
    return;
  gfx_op_begin(c);
  if (r < 0 || r > GFX_DISC_MAX_R)
    return;
  for (int dy = -r; dy <= r; dy++) {
    int rem = r * r - dy * dy;
    int dx = 0;
    while ((dx + 1) * (dx + 1) <= rem)
      dx++;
    int yy = cy + dy;
    for (int x = cx - dx; x <= cx + dx; x++)
      gfx_plot(c, x, yy, gfx_paint_bit(p, x, yy));
  }
}
