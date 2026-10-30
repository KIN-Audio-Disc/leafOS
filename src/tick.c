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

/* The HOME pie menu (renderer + input verbs). The polar model itself
 * (wrap, tie-break, Q16 damp, snap) is nautilus's; radial.c overlays it and
 * this file owns the product policy: item count, hold window, init/tick. */
#include "radial.h"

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
  /* The HOME pie menu IS the landing screen: armed on init, parked on item 0
   * (PLAY) with phi already settled, so the first frame is the menu and a
   * host that never touches the wheel still sees it. */
  c->menu_polar = 1;
  lk_radial_init(&c->radial, LK_POLAR_ITEMS);
  lk_radial_em(&c->radial, LK_RADIAL_EM_DEFAULT);
  lk_radial_label_mode(&c->radial, LK_RADIAL_LABEL_TANGENT);
  lk_radial_arm(&c->radial, 1);
  c->radial_last = 0;
  /* CD face: parked, unit gain, full orders + groove + wear 1, key light at
   * +y, no phase. Drawn only when armed, so a scene that never configures it
   * stays byte-identical to one that never could. The context is morpho's;
   * lk_cd_reset is the adapter's (src/cd.c), so this file knows no pin type. */
  lk_cd_reset(c);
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
  lk_radial_home_tick(c);
  lk_draw(c);
  lk_cost_fill(c);
}

/* The radial HOME menu flag. The MODEL lives in the pin: nautilus/nt_polar_i.h
 * owns the wrap, the nearest-item tie-break, the Q16 damp and the snap-exact
 * settle. What stays in this core is the product policy: the item count, the
 * 100 ms finger-recency window (LK_POLAR_HOLD_TICKS), and the tick that
 * chooses a target — all implemented in radial.c, not restated here. */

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
  /* The HOME pie menu's live selection is the one a host wants to show; on
   * any other screen (or with the menu switched off) the legacy field is the
   * answer, exactly as before. */
  if (c->menu_polar != 0 && c->screen == (uint8_t)LK_SCREEN_HOME)
    return lk_radial_selection(&c->radial);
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
