/* screens.c — data-driven screens (LEAFOS S2 rule: a new screen is
 * data, not render code).
 *
 * The screen table lives in the registry (screens[3], see registry.c).
 * This unit only routes: request() arms the entry transition named by
 * the target row, tick() advances channels + the transition. What each
 * screen SHOWS is decided by the layer draws reading c->screen. */
#include "leafos_core.h"

void lk_screen_request(lk_core *c, uint8_t id) {
  uint8_t kind;
  if (c == 0)
    return;
  if (id >= c->reg.n_screens)
    return;
  if (id == c->screen)
    return;
  kind = c->reg.screens[id].tr;
  c->prev_screen = c->screen;
  c->screen = id;
  lk_transition_start(c, c->prev_screen, id, kind);
}

void lk_screen_tick(lk_core *c) {
  lk_q16 want;
  if (c == 0)
    return;
  /* Motion smoothing chases the verbatim step count (LEAFOS §2.2).
   * 64-bit intermediate with saturation: pos_steps is an unbounded
   * odometer, so the plain multiply wraps past 32767 steps (~341
   * turns). Same shape as lk_radial_input in radial.c. */
  {
    int64_t w = (int64_t)c->reg.motion.pos_steps * (int64_t)LK_Q16_ONE;
    if (w > (int64_t)INT32_MAX)
      w = (int64_t)INT32_MAX;
    else if (w < (int64_t)INT32_MIN)
      w = (int64_t)INT32_MIN;
    want = (lk_q16)w;
  }
  lk_ease_step(&c->reg.motion.smooth_q16, want, c->reg.motion.alpha_q16);
  /* Channel 0 mirrors motion for layer modulation; channel 1 volume. */
  if (c->reg.n_channels > 0)
    lk_ease_step(&c->reg.channels[0].v, want, c->reg.channels[0].alpha_q16);
  if (c->reg.n_channels > 1)
    lk_ease_step(&c->reg.channels[1].v, c->volume * LK_Q16_ONE,
                 c->reg.channels[1].alpha_q16);
  lk_transition_tick(c);
}
