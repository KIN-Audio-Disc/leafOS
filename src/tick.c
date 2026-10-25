/* tick.c — init + the fixed 60 Hz tick (LEAFOS §2 / §3 D1-D6).
 *
 * One call is exactly one logical tick: drain at most LK_EV_MAX events
 * (excess sets the sticky overflow flag — the remainder is dropped, and
 * the flag stays until the host clears it), advance the tick index (D1:
 * the tick IS the clock), step the PRNG (D4), ease channels, advance
 * the transition, redraw, re-cost. No heap after init (D3). */
#include "leafos_core.h"
#include "vfx/cd_effect.h"

/* The wheel's three owner numbers live in nautilus (one place, not restated
 * here): the grid's detent count, hysteresis OFF and Slider Resolution
 * UNCONFIGURED. */
#include "nautilus/nt_wheel.h"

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
  c->cd_enable = 0;
  c->cd_gain = 128;
  c->cd_flags = 0x17;
  c->cd_seed = 0;
  c->cd_phase_bam = 0;
  c->cd_step_bam = 0;
  c->cd_light_bam = 8192;
  c->cd_pad[0] = 0;
  c->cd_pad[1] = 0;
  c->polar_cmd = LK_POLAR_SPACING;
  c->polar_phi = LK_POLAR_SPACING;
  c->polar_sel = 0;
  c->polar_last = 0;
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

/* Polar menu-layer mode (ported from the /kin-ring web lab polar section;
 * that lab was deleted 2026-10-13 — the four polar scenes in
 * tests/scenes_core.c pin the port).
 *
 * Angles are BAM16 inside ONE item-set window (LK_POLAR_WINDOW = 3 x 12
 * deg). Item i sits at screen offset (i-1)*SPACING + phi from the fixed
 * reading slot, so phi == +SPACING parks item 0 ("play"). The wrap jump
 * is invisible because the 1-2-3 labels repeat every cycle: the grid never
 * spins a full turn, it just re-enters. Integer-only, no heap, no time
 * calls (D1-D3); same event log renders byte-identical frames (D5). */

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

/* Fold any BAM16 value into [-HALF, +HALF): the lab's wrapCycle. */
int32_t lk_polar_wrap(int32_t a) {
  int32_t m = (a + LK_POLAR_HALF) % LK_POLAR_WINDOW;
  if (m < 0)
    m += LK_POLAR_WINDOW;
  return m - LK_POLAR_HALF;
}

/* ROTATE while polar && HOME: advance the finger/command angle by
 * steps*(LK_TURN/96) — the wheel-following rate, 64-bit intermediate so
 * large host deltas cannot overflow — then reselect the nearest of the 3
 * items, wrap-aware. Replaces the detent counter/clamp path (selection
 * and detent_rem are untouched); the verbatim motion.pos_steps add stays
 * in lk_apply_event, so lk_motion_pos still audits every step. */
void lk_polar_rotate(lk_core *c, int32_t steps) {
  int32_t d;
  int32_t best;
  int i;
  if (c == 0)
    return;
  d = (int32_t)(((int64_t)steps * (int64_t)LK_TURN) / 96);
  c->polar_cmd = lk_polar_wrap(c->polar_cmd + d);
  /* Finger recency: this event batch belongs to the tick now closing. */
  c->polar_last = c->tick + 1u;
  best = 0;
  {
    int32_t bd = lk_polar_wrap((int32_t)(0 - LK_POLAR_SPACING) + c->polar_cmd);
    int32_t ad = bd < 0 ? (int32_t)(0 - bd) : bd;
    for (i = 1; i < 3; i++) {
      int32_t off = (int32_t)(i - 1) * LK_POLAR_SPACING + c->polar_cmd;
      int32_t w = lk_polar_wrap(off);
      int32_t aw = w < 0 ? (int32_t)(0 - w) : w;
      if (aw < ad) {
        ad = aw;
        best = i;
      }
    }
  }
  c->polar_sel = best;
}

/* Per-tick exponential damp (fixed dt = 1/60, stiffness 22/s): the rendered
 * angle chases ONE target — the finger angle while input arrived within
 * LK_POLAR_HOLD_TICKS, the parked slot for polar_sel otherwise — via the
 * same alpha both ways. No magnets, no debounce, no velocity tracker.
 * Settles exact: inside 0.1 deg (LK_POLAR_SNAP) phi snaps onto the target. */
void lk_polar_tick(lk_core *c) {
  int32_t target;
  int32_t delta;
  if (c == 0)
    return;
  if (c->menu_polar == 0)
    return;
  if ((c->tick - c->polar_last) < (uint32_t)LK_POLAR_HOLD_TICKS) {
    target = c->polar_cmd;
  } else {
    target = (int32_t)(1 - c->polar_sel) * LK_POLAR_SPACING;
  }
  delta = lk_polar_wrap(target - c->polar_phi);
  if (delta > (int32_t)(0 - LK_POLAR_SNAP) && delta < (int32_t)LK_POLAR_SNAP) {
    c->polar_phi = lk_polar_wrap(target);
    return;
  }
  c->polar_phi =
      lk_polar_wrap(c->polar_phi +
                    (int32_t)(((int64_t)delta * (int64_t)LK_POLAR_ALPHA) >> 16));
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
