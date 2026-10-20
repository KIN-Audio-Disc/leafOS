/* draw.c — the frame writer (LEAFOS S2).
 *
 * The core calls Gyrfalcon directly (LEAFOS §2): colour primary via
 * the c_* working-buffer path, mono debug via the 1-bit path. Colour
 * order: backdrop wash into work, then the four layers source-over,
 * then the single frame writer c_quantize_frame (Bayer dither; exact
 * levels still snap). Alpha never survives quantise — it is resolved
 * in work by construction (KIN_SPEC §8).
 *
 * Mono debug mirrors state, not pixels: screen id, play flag and the
 * tick row, so a 2 KB frame stays readable next to the 57.6 KB one. */
#include "leafos_core.h"

void lk_draw(lk_core *c) {
  lk_rgba bgwash;
  lk_paint off;
  char state[16];
  int si;
  if (c == 0)
    return;

  /* Per-frame counters: the cost report describes THIS tick, so the
   * stats never accumulate across ticks (the buffers keep their
   * bytes — only the dirty mask and counters reset). */
  c_dirty_reset(&c->cc);
  gfx_dirty_reset(&c->mono);

  /* Colour primary: backdrop wash, then layers, then quantise. */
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

  /* Mono debug: state mirror on the 128x128 low-power tier idiom. */
  off.kind = LK_OFF;
  off.level = 0;
  gfx_clear(&c->mono, off);
  gfx_ring(&c->mono, 64, 56, 44, 2, 0, (3 * LK_TURN) / 4, (lk_paint){LK_ON, 0});
  state[0] = (char)('0' + (c->screen % 10));
  state[1] = c->playing != 0 ? 'P' : '-';
  state[2] = (char)('0' + (c->selection % 10 + 10) % 10);
  state[3] = '\0';
  gfx_text(&c->mono, 8, 108, LK_FONT_6X8, state, (lk_paint){LK_ON, 0});
  /* Tick row: one marker pixel per 64 ticks, wrapping the top line. */
  si = (int)((c->tick / 64u) % 128u);
  gfx_line(&c->mono, si, 0, si, 0, (lk_paint){LK_ON, 0});
}
