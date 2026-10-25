/* draw.c — the frame writer (LEAFOS S2).
 *
 * The core calls Gyrfalcon directly (LEAFOS §2): one colour canvas, primary.
 * Order: backdrop wash into work, then the four layers source-over, then the
 * single frame writer c_quantize_frame (Bayer dither; exact levels still
 * snap). Alpha never survives quantise — it is resolved in work by
 * construction (KIN_SPEC §8).
 *
 * The 128x128 1-bpp mono debug frame that used to be drawn here is GONE with
 * gyrfalcon's 1-bit rasteriser (kin-engines CHANGELOG, "gyrfalcon: colour-only
 * merge — the 1-bit rasteriser is retired"): gfx_init/gfx_clear/gfx_ring/
 * gfx_text/gfx_line/gfx_dirty_reset/gfx_stats_get and the lk_canvas/lk_paint
 * vocabulary have no counterpart in the current renderer. Its verbs were
 * PORTED upstream (c_line, c_rect_outline, c_ring, c_arc, c_point/c_get), not
 * lost, so a state mirror can be redrawn on the colour canvas if the owner
 * wants one back; re-adding it as a second 2 KB framebuffer would resurrect
 * the tier the renderer just deleted. */
#include "leafos_core.h"

void lk_draw(lk_core *c) {
  lk_rgba bgwash;
  if (c == 0)
    return;

  /* Per-frame counters: the cost report describes THIS tick, so the
   * stats never accumulate across ticks (the buffers keep their
   * bytes — only the dirty mask and counters reset). */
  c_dirty_reset(&c->cc);

  /* Backdrop wash, then layers, then quantise. */
  bgwash.r = c->reg.tokens.bg_r;
  bgwash.g = c->reg.tokens.bg_g;
  bgwash.b = c->reg.tokens.bg_b;
  bgwash.a = 255;
  c_rect(&c->cc, 0, 0, 240, 240,
         lk_cpaint_gradient(bgwash, (lk_rgba){24, 32, 72, 255}, 1));
  lk_layer_gfx(c);
  lk_layer_text(c);
  lk_layer_menu(c);
  lk_layer_ind(c);
  c_quantize_frame(&c->cc, c->reg.tokens.dither != 0 ? 1 : 0);
}
