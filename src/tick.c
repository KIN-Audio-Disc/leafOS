/* tick.c — init + the fixed 60 Hz tick (LEAFOS §2 / §3 D1-D6).
 *
 * One call is exactly one logical tick: drain at most LK_EV_MAX events
 * (excess sets the sticky overflow flag — the remainder is dropped, and
 * the flag stays until the host clears it), advance the tick index (D1:
 * the tick IS the clock), step the PRNG (D4), ease channels, advance
 * the transition, redraw, re-cost. No heap after init (D3). */
#include "leafos_core.h"
#include "cd.h"

/* The wheel's three owner numbers live in nautilus (one place, not restated
 * here): the grid's detent count, hysteresis OFF and Slider Resolution
 * UNCONFIGURED. */
#include "nautilus/nt_wheel.h"

/* The polar model (wrap, tie-break, Q16 damp, snap) is nautilus's integer
 * twin; this core owns the grid numbers and the hold window. See the polar
 * block below. */
#include "nautilus/nt_polar_i.h"

/* Overlay for the arena-held polar context (defined with the polar block). */
static nt_polar_i_t *polar(lk_core *c);

const lk_profile LK_PROFILE_KIN_BASE = {
    "kin-base", 60, 240, 240, 240, 48,
};

const lk_profile LK_PROFILE_KIN_PRO = {
    "kin-pro", 60, 240, 240, 250, 192,
};

/* Bytes the core needs: struct + work + fb, 8-byte aligned. (The 2048 B
 * 128x128 mono debug canvas left this budget with gyrfalcon's 1-bit
 * rasteriser — the colour frame is the only frame now.) */
static size_t core_need(void) {
  size_t n = sizeof(lk_core);
  n = (n + 7u) & ~(size_t)7u;
  n += (size_t)LK_COLOR_WORK_BYTES;
  n += (size_t)LK_COLOR_FB_BYTES;
  return n;
}

static void zero_mem(uint8_t *p, size_t n) {
  size_t i;
  for (i = 0; i < n; i++)
    p[i] = 0;
}

lk_core *lk_init(void *arena, size_t bytes, const lk_profile *prof) {
  lk_core *c;
  uint8_t *base;
  size_t off;
  if (arena == 0)
    return 0;
  if (bytes < core_need())
    return 0;
  if (prof == 0)
    prof = &LK_PROFILE_KIN_BASE;
  zero_mem((uint8_t *)arena, core_need());
  c = (lk_core *)arena;
  base = (uint8_t *)arena;
  off = (sizeof(lk_core) + 7u) & ~(size_t)7u;
  c->work = base + off;
  off += (size_t)LK_COLOR_WORK_BYTES;
  c->fb = base + off;
  off += (size_t)LK_COLOR_FB_BYTES;
  c->prof = prof;
  c->tick = 0;
  c->prng = 0x243F6A88u;
  c->overflow = 0;
  c->held_ticks = 0;
  c->detent_rem = 0;
  c->playing = 1;
  c->volume = 128;
  c->selection = 0;
  c->screen = 0;
  c->prev_screen = 0;
  /* Polar menu-layer mode defaults OFF; the parked rest state has item 0
   * ("play") in the slot, so enabling never opens mid-glide. */
  c->menu_polar = 0;
  /* CD face defaults: parked (disabled), unit gain, full orders +
   * groove + wear 1, key light at +y. Drawn only when armed. */
  /* CD face: parked, unit gain, full orders + groove + wear 1, key light at
   * +y, no phase. Drawn only when armed, so a scene that never configures it
   * stays byte-identical to one that never could. The context is morpho's;
   * lk_cd_reset is the adapter's (src/cd.c), so this file knows no pin type. */
  lk_cd_reset(c);
  c->polar_last = 0;
  /* Polar: nautilus's model on the product grid (3 items, 12 deg). Parks
   * item 0 in the slot with no motion, so enabling never opens mid-glide. */
  nt_polar_i_init(polar(c), LK_POLAR_ITEMS, LK_POLAR_SPACING);
  c->tr.kind = (uint8_t)LK_TR_VISIBLE;
  c->tr.from = 0;
  c->tr.to = 0;
  c->tr.active = 0;
  c->tr.prog_q16 = LK_Q16_ONE;
  c->tr.step_q16 = 0;
  /* Wheel: UNCONFIGURED, hysteresis off, detents at the grid's own count —
   * i.e. inert until a host supplies the sensor's Slider Resolution
   * (lk_wheel_config / lk_wasm_wheel_cfg). Parked ON PURPOSE: period is a
   * number this core does not own (nt_wheel.h, NT_WHEEL_PERIOD_DEFAULT). */
  lk_wheel_config(c, NT_WHEEL_PERIOD_DEFAULT, NT_WHEEL_DETENTS_DEFAULT,
                  NT_WHEEL_REVERSAL_DEFAULT);
  lk_registry_init(&c->reg);
  c_init(&c->cc, c->work, c->fb, LK_COLOR_W, LK_COLOR_H);
  lk_draw(c);
  lk_cost_fill(c);
  return c;
}

void lk_tick(lk_core *c, const lk_event *ev, int nev) {
  int n, i;
  if (c == 0)
    return;
  if (nev < 0)
    nev = 0;
  n = nev;
  if (n > LK_EV_MAX) {
    c->overflow = 1;
    n = LK_EV_MAX;
  }
  if (ev != 0) {
    for (i = 0; i < n; i++)
      lk_apply_event(c, &ev[i]);
  } else if (nev > 0) {
    c->overflow = 1;
  }
  c->tick++;
  (void)lk_prng_next(&c->prng);
  lk_screen_tick(c);
  lk_cd_tick(c);
  lk_polar_tick(c);
  lk_draw(c);
  lk_cost_fill(c);
}

/* Polar menu-layer mode. The MODEL lives in the pin: nautilus/nt_polar_i.h
 * owns the wrap, the nearest-item tie-break, the Q16 damp and the snap-exact
 * settle (it is the integer twin of nt_polar, lifted from the four lk_polar_*
 * functions that used to sit here — the four polar scenes in
 * tests/scenes_core.c still pin the same frame hashes).
 *
 * What stays in this core is the product policy: the grid geometry (3 items,
 * 12-degree spacing, so phi == +SPACING parks item 0 "play"), the 100 ms
 * finger-recency window, and the tick that chooses a target. The context is
 * held as words in the caller's arena (LK_POLAR_CTX_WORDS), never in a
 * file-scope static: two cores in one process must not share a grid. */

_Static_assert(sizeof(nt_polar_i_t) ==
                   (size_t)LK_POLAR_CTX_WORDS * sizeof(int32_t),
               "LK_POLAR_CTX_WORDS no longer matches sizeof(nt_polar_i_t)");
_Static_assert(_Alignof(nt_polar_i_t) <= _Alignof(int32_t),
               "nt_polar_i_t needs stronger alignment than its word storage");

/* The overlay: identical address, the nautilus type on top. */
static nt_polar_i_t *polar(lk_core *c) {
  return (nt_polar_i_t *)(void *)c->polar_ctx;
}

void lk_menu_polar_set(lk_core *c, int on) {
  if (c == 0)
    return;
  c->menu_polar = on != 0 ? (uint8_t)1 : (uint8_t)0;
}

int lk_menu_polar(const lk_core *c) {
  if (c == 0)
    return 0;
  return c->menu_polar != 0 ? 1 : 0;
}

/* Fold any BAM16 value into one item-set window. Kept as a public verb (the
 * header promised it); the grid is fixed geometry, so a stack context is
 * enough and nothing is retained. */
int32_t lk_polar_wrap(int32_t a) {
  nt_polar_i_t g;
  nt_polar_i_init(&g, LK_POLAR_ITEMS, LK_POLAR_SPACING);
  return nt_polar_i_wrap(&g, a);
}

/* ROTATE while polar && HOME: advance the finger/command angle by
 * steps*(65536/96) — the wheel-following rate — then reselect the nearest of
 * the 3 items, wrap-aware. Replaces the detent counter/clamp path (selection
 * and detent_rem are untouched); the verbatim motion.pos_steps add stays in
 * lk_apply_event, so lk_motion_pos still audits every step. */
void lk_polar_rotate(lk_core *c, int32_t steps) {
  if (c == 0)
    return;
  nt_polar_i_push_steps(polar(c), steps);
  /* Finger recency: this event batch belongs to the tick now closing. */
  c->polar_last = c->tick + 1u;
}

/* Per-tick damp: the rendered angle chases ONE target — the finger angle while
 * input arrived within LK_POLAR_HOLD_TICKS, the parked slot for the current
 * selection otherwise. No magnets, no debounce, no velocity tracker. The model
 * settles exact (inside 0.1 deg phi snaps onto the target). */
void lk_polar_tick(lk_core *c) {
  nt_polar_i_t *p;
  if (c == 0)
    return;
  if (c->menu_polar == 0)
    return;
  p = polar(c);
  if ((c->tick - c->polar_last) < (uint32_t)LK_POLAR_HOLD_TICKS)
    (void)nt_polar_i_tick(p, p->phi_cmd); /* the finger owns the grid */
  else
    (void)nt_polar_i_tick(p, nt_polar_i_park_target(p)); /* release: park */
}

const uint8_t *lk_frame(const lk_core *c) {
  if (c == 0)
    return 0;
  return c->fb;
}

uint64_t lk_frame_hash(const lk_core *c) {
  if (c == 0)
    return 0;
  return gfx_hash_frame(c->fb, (size_t)LK_COLOR_FB_BYTES);
}

gfx_stats lk_frame_stats(const lk_core *c) {
  gfx_stats z;
  if (c == 0) {
    z.dirty_lines = 0;
    z.panel_bytes = 0;
    z.gfx_ops = 0;
    z.touched_pixels = 0;
    return z;
  }
  return c->last_cstats;
}

int lk_overflow(const lk_core *c) {
  if (c == 0)
    return 0;
  return c->overflow;
}

void lk_overflow_clear(lk_core *c) {
  if (c == 0)
    return;
  c->overflow = 0;
}

int32_t lk_motion_pos(const lk_core *c) {
  if (c == 0)
    return 0;
  return c->reg.motion.pos_steps;
}

int lk_playing(const lk_core *c) {
  if (c == 0)
    return 0;
  return c->playing;
}

int lk_selection(const lk_core *c) {
  if (c == 0)
    return 0;
  return c->selection;
}

int lk_screen(const lk_core *c) {
  if (c == 0)
    return 0;
  return (int)c->screen;
}

uint32_t lk_tick_index(const lk_core *c) {
  if (c == 0)
    return 0;
  return c->tick;
}
