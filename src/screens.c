/* screens.c — data-driven screens (LEAFOS S2 rule: a new screen is
 * data, not render code) + the one-level nav stack (2026-11-06).
 *
 * The screen table lives in the registry (screens[3], see registry.c).
 * request() PUSHES the current screen and arms the entry transition named by
 * the target row; back() POPS exactly one screen (the 12 o'clock control).
 * What each screen SHOWS is decided by the layer draws reading c->screen.
 *
 * The stack lives in the struct padding (leafos_core.h: nav_sp/lo/hi), so
 * sizeof does not move: 1 B depth + 8 B stack. prev_screen is kept for the
 * 46-byte save-blob shape (save.c) and mirrors the top of the stack. */
#include "leafos_core.h"

static uint8_t nav_get(const lk_core *c, int i) {
  if (i < 0 || i >= LK_NAV_DEPTH)
    return 0u;
  if (i < 4)
    return c->nav_lo[i];
  return c->nav_hi[i - 4];
}

static void nav_set(lk_core *c, int i, uint8_t v) {
  if (i < 0 || i >= LK_NAV_DEPTH)
    return;
  if (i < 4)
    c->nav_lo[i] = v;
  else
    c->nav_hi[i - 4] = v;
}

int lk_nav_depth(const lk_core *c) {
  if (c == 0)
    return 0;
  return (int)c->nav_sp;
}

int lk_screen_back(lk_core *c) {
  uint8_t to;
  uint8_t from;
  if (c == 0)
    return -1;
  if (c->nav_sp == 0u)
    return -1; /* at root: pop refused, screen does not move */
  c->nav_sp--;
  to = nav_get(c, (int)c->nav_sp);
  from = c->screen;
  if (to >= c->reg.n_screens)
    to = (uint8_t)LK_SCREEN_HOME;
  c->prev_screen = from;
  c->screen = to;
  c->hint_ticks = to == (uint8_t)LK_SCREEN_HOME ? 0u : (uint16_t)LK_HINT_TICKS;
  lk_transition_start(c, from, to, c->reg.screens[to].tr);
  return 0;
}

void lk_screen_request(lk_core *c, uint8_t id) {
  uint8_t kind;
  if (c == 0)
    return;
  if (id >= c->reg.n_screens) {
    /* Was a bare return: a host asking for a screen that does not exist got the
     * old screen and no explanation. */
    lk_refuse(c, (int)LK_REASON_OUT_OF_RANGE);
    return;
  }
  if (id == c->screen)
    return;
  /* PUSH the departure: back() pops exactly this one screen. At depth
   * LK_NAV_DEPTH the oldest entry is dropped (shift left) rather than
   * refusing the push — a full stack is a long session, not an error. */
  if (c->nav_sp < (uint8_t)LK_NAV_DEPTH) {
    nav_set(c, (int)c->nav_sp, c->screen);
    c->nav_sp++;
  } else {
    int i;
    for (i = 1; i < LK_NAV_DEPTH; i++)
      nav_set(c, i - 1, nav_get(c, i));
    nav_set(c, LK_NAV_DEPTH - 1, c->screen);
  }
  kind = c->reg.screens[id].tr;
  c->prev_screen = c->screen;
  c->screen = id;
  /* ARM THE WAY OUT. Every arrival on a screen that is not HOME shows the
   * 12 o'clock back control for LK_HINT_TICKS; HOME needs no hint because it
   * is the root. This lives in the screen router because that is the only
   * place that knows an arrival happened. */
  c->hint_ticks = id == (uint8_t)LK_SCREEN_HOME ? 0u : (uint16_t)LK_HINT_TICKS;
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
