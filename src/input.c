/* input.c — the event sink (LEAFOS S2): rotation, TAP and LONGPRESS are LIVE.
 *
 * ROTATE deltas AND absolute wheel samples accumulate into motion.pos_steps as
 * the HID odometer; on HOME with the radial menu armed, the same grid steps go
 * to lk_radial_input (LIBRARY crate walk), so the wheel moves selection there
 * and volume/seek elsewhere (docs/INTERACTION.md §2). TAP is the sector or the
 * pointer: with b == 0 it carries a legacy SECTOR index (HOME/LIBRARY); with
 * b != 0 — and always on PLAYING — it carries a POINTER (clock-frame angle
 * BAM16 in a's low 16 bits, radius px in b). LONGPRESS is the HOLD side of the
 * same pointer on PLAYING (angle in a, radius in b); elsewhere it is a no-op
 * that only clears the hold clock. Back is the 12 o'clock control
 * (lk_screen_back, screens.c), never a gesture. SWIPE is still a documented
 * stub. The seam still lives in the host shim (host/sim_input.h, O7), so a seam
 * crossing stays a plain integer addition for LK_EV_ROTATE. LK_EV_WHEEL_POS is
 * the deliberate exception: the IQS7222A reports an absolute slider position,
 * so the seam is circumnavigated by nautilus/nt_wheel (src/wheel.c), not by the
 * host.
 */
#include "leafos_core.h"

#include "radial.h"

/* Shared with src/wheel.c: the context-parameter switch, minus the odometer.
 * Not in the public header — it is not a host-facing verb; the two callers are
 * the event sink and the wheel sampler. */
void lk_apply_param(lk_core *c, int32_t steps);

/* The one rotation path: a signed step count reaching the odometer, and the
 * live polar reference mirroring nautilus/nt_polar_push. Both LK_EV_ROTATE and
 * the wheel's emitted steps go through THIS function, so a host can never get
 * two slightly different rotation behaviours depending on which input it used.
 */
/* ROTATION IS THE CONTEXT'S PARAMETER, NOT THE SELECTION (v0.12.0).
 *
 * Owner directive 2026-11-01: "I want to be able to tap the ring and rotating
 * it is just for actions like volume / seek etc." Two axes, split by KIND —
 * the ring is DISCRETE (tap a sector, absolute, immediate) and the wheel is
 * CONTINUOUS (the one number the current screen is about).
 *
 *     screen    the wheel drives
 *     HOME      volume
 *     LIBRARY   the crate — rotation walks the list, which IS selection, because
 *               a crate ring is a list with a window; nothing here invents a
 *               second cursor
 *     PLAYING   seek
 *
 * This reverses RADIAL_OS §4's "turning moves the selection highlight". The
 * fixed-sector decision (§2 / INTERACTION §2) is what made the reversal cheap:
 * because the picture never rotated, nothing visual depended on the wheel being
 * a selection device, and tap-to-activate was already absolute.
 *
 * Step gains are deliberately coarse: one grid step is 1/96 of a turn, so a full
 * turn is 96 steps. Volume and seek span 255, so `steps * 3` makes a turn about
 * 1.14x the range — an eager but not twitchy sweep, and it clamps rather than
 * wrapping (a volume that wraps from full to silent is a bug, not a feature).
 *
 * `motion.pos_steps` keeps its job as the verbatim HID odometer, so every step is
 * still audited no matter what it drove.
 *
 * T2 MOTION TOKENS: the lingers this file stamps live in leafos_core.h, where
 * the style table's motion tokens are adopted only where they are identical by
 * construction (scrim fade 180 → LK_SCRIM_IDLE_TICKS, stamped via scrim_touch;
 * scrub 60 stays its own home — it only coincides with COVER_ROTATE_TICKS).
 * The rest are REFUSALS, not adoptions: flash 6 vs style 12, param 30 vs
 * style 45, hold-recency 6 vs style hold 30 (different concepts, different
 * numbers — adopting would change frames). Repeat 15 and scrim-ramp 12 have
 * no core counterpart; the cover step's true consumer (draw.c) is out of
 * scope. tests/style-allowlist.json pins what remains. */
#define LK_ROT_GAIN 3 /* detent gain, not the style slot count it coincides with (3) */

static int clampi(int v, int lo, int hi) {
  if (v < lo)
    return lo;
  if (v > hi)
    return hi;
  return v;
}

/* The context switch itself, WITHOUT the odometer: both rotation entry points
 * need it (LK_EV_ROTATE, and the steps nautilus emits from the physical wheel),
 * and only one of them owns `motion.pos_steps`. Keeping the split here is what
 * lets a wheel sample drive the parameter without double-counting the odometer
 * the wheel path already updated (src/wheel.c:211). */
void lk_apply_param(lk_core *c, int32_t steps) {
  if (c == 0 || steps == 0)
    return;

  if (c->screen == (uint8_t)LK_SCREEN_HOME) {
    /* int64 on the product: steps is a signed grid count that a fast wheel can
     * make large, and the clamp must see the true sum. */
    int64_t v = (int64_t)c->volume + (int64_t)steps * LK_ROT_GAIN;
    c->volume = clampi((int)v, 0, 255);
    return;
  }

  if (c->screen == (uint8_t)LK_SCREEN_LIBRARY) {
    /* A crate ring IS a list, so walking it is selection. lk_radial_input routes
     * to the LIBRARY context and refuses when there is no ring. */
    if (c->menu_polar != 0)
      (void)lk_radial_input(c, steps);
    return;
  }

  if (c->screen == (uint8_t)LK_SCREEN_PLAYING) {
    int64_t v = (int64_t)c->seek + (int64_t)steps * LK_ROT_GAIN;
    /* Only a parameter that is NOT the default needs to borrow the arc; volume
     * owns it on every other screen, so grabbing it there would be a no-op that
     * still cost a frame. */
    c->param_ticks = LK_PARAM_TICKS;
    c->seek = (uint8_t)clampi((int)v, 0, LK_SEEK_MAX);
    return;
  }

  /* No screen claims the wheel. It used to be a silent no-op, which is a dead
   * control; now it says NOT HERE. (Every current screen claims the wheel, so
   * this is reachable only by a future screen — which is exactly when a silent
   * no-op would turn into a mystery.) */
  lk_refuse(c, (int)LK_REASON_NO_RING);
}

static void lk_apply_rotation(lk_core *c, int32_t steps) {
  /* Verbatim odometer: for ROTATE the host already unwrapped the seam; for
   * the wheel nautilus already did (and quantised to the same grid). */
  c->reg.motion.pos_steps += steps;
  lk_apply_param(c, steps);
}

/* ── PLAYING quadrants (2026-11-06) ───────────────────────────────────────
 *
 * Clock frame: 0 = 12 o'clock, increasing clockwise. panel_bam =
 * (clock + LK_RADIAL_SLOT_BAM) mod 65536, so clock 16384 is 3 o'clock. TAP
 * performs the tap action; LONGPRESS (hold) performs the hold action. The
 * event's int16 `a` carries the clock's low 16 bits (a host with the full
 * angle wraps it: (int16_t)clock); the core reinterprets the bits, so the full
 * 0..65535 range arrives despite the int16 wire. Direct callers
 * (lk_pointer_tap/hold) pass the full int32 clock instead. */
static int32_t wrap_clock(int32_t bam) {
  int32_t a = bam % 65536;
  if (a < 0)
    a += 65536;
  return a;
}

int lk_playing_quadrant(int32_t clock_bam, int radius) {
  int32_t a;
  if (radius < LK_PLAYING_DEAD_R)
    return (int)LK_PLAYING_NONE;
  a = wrap_clock(clock_bam);
  if (a >= 57344 || a < 8192)
    return (int)LK_PLAYING_BACK;
  if (a < 24576)
    return (int)LK_PLAYING_NEXT;
  if (a < 40960)
    return (int)LK_PLAYING_PLAY;
  return (int)LK_PLAYING_PREV;
}

int lk_back_hit(const lk_core *c, int32_t clock_bam, int radius) {
  int32_t a;
  int32_t d;
  if (c == 0)
    return 0;
  if (c->screen == (uint8_t)LK_SCREEN_HOME)
    return 0;
  if (radius < LK_BACK_R_IN || radius > LK_BACK_R_OUT)
    return 0;
  a = wrap_clock(clock_bam);
  d = a <= 32768 ? a : 65536 - a;
  return d <= (int32_t)LK_BACK_HALF_BAM ? 1 : 0;
}

int lk_playing_is_liked(const lk_core *c, int idx) {
  if (c == 0)
    return 0;
  if (idx < 0 || idx >= LK_CRATE_MAX)
    return 0;
  return ((c->playing_liked >> idx) & 1u) != 0u ? 1 : 0;
}

uint32_t lk_playing_liked_mask(const lk_core *c) {
  if (c == 0)
    return 0u;
  return c->playing_liked;
}

/* The scrub readback (leafos_core.h LK_PLAYING_SCRUB_TICKS): nonzero while the
 * rewind / fast-forward hold window owns the PLAYING centre. Pure read. */
int lk_playing_scrub(const lk_core *c) {
  if (c == 0)
    return 0;
  return c->scrub_ticks > 0u ? 1 : 0;
}

/* Clock angle -> crate sector for the LIBRARY pointer path. The ring's sector 0
 * is centred at 12 o'clock, so the index is the uniform partition shifted by
 * half a sector: idx = ((clock + half) mod 65536) * n / 65536. Integer-only,
 * no libm, no heap. */
static int lib_sector_at(int32_t clock_bam, int n) {
  int32_t half;
  int32_t t;
  int64_t prod;
  if (n <= 0)
    return -1;
  half = 32768 / n;
  t = wrap_clock(clock_bam) + half;
  if (t >= 65536)
    t -= 65536;
  prod = (int64_t)t * (int64_t)n;
  return (int)(prod / 65536);
}

/* Touch scrim (leafos_core.h: the medallion block): every landed control touch
 * stamps the tick; the layer alpha is derived from it (lk_scrim_alpha,
 * draw.c), never stored. Called wherever a touch sets the flash — a touch
 * that lands is a touch the scrim confirms. */
static void scrim_touch(lk_core *c) {
  if (c != 0)
    c->scrim_touch = c->tick + 1u;
}

static int playing_next_prev(lk_core *c, int dir) {
  int n = (int)c->reg.crate.count;
  int sel;
  if (n <= 0) {
    lk_refuse(c, (int)LK_REASON_EMPTY_CRATE);
    return -1;
  }
  if (n > LK_RADIAL_ITEM_MAX)
    n = LK_RADIAL_ITEM_MAX;
  sel = (int)c->reg.crate.selected;
  if (sel < 0 || sel >= n)
    sel = 0;
  sel = dir > 0 ? (sel + 1) % n : (sel - 1 + n) % n;
  c->reg.crate.selected = (uint8_t)sel;
  if (c->menu_polar != 0)
    (void)lk_radial_select(&c->radial_lib, sel);
  c->seek = 0;
  c->param_ticks = LK_PARAM_TICKS;
  c->flash_ticks = LK_FLASH_TICKS;
  scrim_touch(c);
  return 0;
}

int lk_pointer_tap(lk_core *c, int32_t clock_bam, int radius) {
  int q;
  if (c == 0)
    return -1;
  if (c->screen == (uint8_t)LK_SCREEN_PLAYING) {
    q = lk_playing_quadrant(clock_bam, radius);
    if (q == (int)LK_PLAYING_NONE)
      return -1; /* the cover owns it: no action, no refusal, no flash */
    /* Every landed tap names its quadrant for the face: the touched glyph
     * carries the SELECTION token while the flash lives (layers.c). A tap
     * never arms the scrub window — the CD plate is a HOLD moment, so a tap
     * that leaves PLAYING kills any live window on the way out. */
    c->play_touch = (uint8_t)q;
    if (q == (int)LK_PLAYING_BACK) {
      if (lk_screen_back(c) != 0) {
        lk_refuse(c, (int)LK_REASON_OUT_OF_RANGE);
        return -1;
      }
      c->scrub_ticks = 0u;
      c->flash_ticks = LK_FLASH_TICKS;
      scrim_touch(c);
      return 0;
    }
    if (q == (int)LK_PLAYING_NEXT)
      return playing_next_prev(c, 1);
    if (q == (int)LK_PLAYING_PREV)
      return playing_next_prev(c, -1);
    /* Bottom: a plain tap only toggles play/pause. It never touches liked. */
    c->playing = c->playing != 0 ? 0 : 1;
    c->flash_ticks = LK_FLASH_TICKS;
    scrim_touch(c);
    return 0;
  }
  if (c->screen == (uint8_t)LK_SCREEN_LIBRARY) {
    int n = (int)c->reg.crate.count;
    int sel;
    if (lk_back_hit(c, clock_bam, radius) != 0) {
      if (lk_screen_back(c) != 0) {
        lk_refuse(c, (int)LK_REASON_OUT_OF_RANGE);
        return -1;
      }
      c->flash_ticks = LK_FLASH_TICKS;
      scrim_touch(c);
      return 0;
    }
    if (n <= 0) {
      lk_refuse(c, (int)LK_REASON_EMPTY_CRATE);
      return -1;
    }
    if (n > LK_RADIAL_ITEM_MAX)
      n = LK_RADIAL_ITEM_MAX;
    if (radius < LK_RADIAL_RING_IN || radius > LK_RADIAL_RING_OUT)
      return -1; /* medallion/bezel dead area: no action */
    sel = lib_sector_at(clock_bam, n);
    if (sel < 0 || sel >= n) {
      lk_refuse(c, (int)LK_REASON_OUT_OF_RANGE);
      return -1;
    }
    if (c->menu_polar != 0)
      (void)lk_radial_select(&c->radial_lib, sel);
    c->reg.crate.selected = (uint8_t)sel;
    /* A record is entered the way a record is entered: press it. PLAYING is
     * where the CD face lives (RADIAL_OS §12 keeps it off HOME). A fresh
     * arrival always lands on the cover: any stale scrub window dies here. */
    c->scrub_ticks = 0u;
    lk_screen_request(c, (uint8_t)LK_SCREEN_PLAYING);
    c->flash_ticks = LK_FLASH_TICKS;
    scrim_touch(c);
    return 0;
  }
  /* HOME has no quadrants and no back: a pointer tap selects by angle. A
   * radius inside the medallion is the cover: no action (the medallion
   * swallows it on every screen). Radius 0 is the legacy sector tap, which
   * carries no radius. */
  if (c->screen == (uint8_t)LK_SCREEN_HOME && c->menu_polar != 0) {
    int sel;
    if (radius != 0 && radius < LK_MEDALLION_R)
      return -1;
    sel = lib_sector_at(clock_bam, LK_POLAR_ITEMS);
    if (sel < 0 || sel >= LK_POLAR_ITEMS) {
      lk_refuse(c, (int)LK_REASON_OUT_OF_RANGE);
      return -1;
    }
    (void)lk_radial_select(&c->radial, sel);
    if (sel == 0)
      c->playing = c->playing != 0 ? 0 : 1;
    else
      lk_screen_request(c, (uint8_t)LK_SCREEN_LIBRARY);
    c->flash_ticks = LK_FLASH_TICKS;
    scrim_touch(c);
    return 0;
  }
  return -1;
}

int lk_pointer_hold(lk_core *c, int32_t clock_bam, int radius) {
  int q;
  if (c == 0)
    return -1;
  if (c->screen != (uint8_t)LK_SCREEN_PLAYING)
    return -1; /* holds are PLAYING verbs; elsewhere a hold is a no-op */
  q = lk_playing_quadrant(clock_bam, radius);
  if (q == (int)LK_PLAYING_NONE)
    return -1;
  /* Like the tap path, every landed hold names its quadrant for the face. */
  c->play_touch = (uint8_t)q;
  if (q == (int)LK_PLAYING_BACK) {
    if (lk_screen_back(c) != 0) {
      lk_refuse(c, (int)LK_REASON_OUT_OF_RANGE);
      return -1;
    }
    c->scrub_ticks = 0u;
    c->flash_ticks = LK_FLASH_TICKS;
    scrim_touch(c);
    return 0;
  }
  if (q == (int)LK_PLAYING_NEXT) {
    int v = (int)c->seek + LK_PLAYING_FF_STEP;
    c->seek = (uint8_t)clampi(v, 0, LK_SEEK_MAX);
    /* THE FLIP: a fast-forward hold arms the scrub window, so the face shows
     * the CD plate instead of the cover until it expires (layers.c). */
    c->scrub_ticks = (uint16_t)LK_PLAYING_SCRUB_TICKS;
    c->param_ticks = LK_PARAM_TICKS;
    c->flash_ticks = LK_FLASH_TICKS;
    scrim_touch(c);
    return 0;
  }
  if (q == (int)LK_PLAYING_PREV) {
    int v = (int)c->seek - LK_PLAYING_RW_STEP;
    c->seek = (uint8_t)clampi(v, 0, LK_SEEK_MAX);
    /* THE FLIP, rewind side: same window as fast-forward. */
    c->scrub_ticks = (uint16_t)LK_PLAYING_SCRUB_TICKS;
    c->param_ticks = LK_PARAM_TICKS;
    c->flash_ticks = LK_FLASH_TICKS;
    scrim_touch(c);
    return 0;
  }
  /* Bottom hold likes exactly once per activation: toggle this crate row. */
  {
    int n = (int)c->reg.crate.count;
    int sel = (int)c->reg.crate.selected;
    if (n <= 0) {
      lk_refuse(c, (int)LK_REASON_EMPTY_CRATE);
      return -1;
    }
    if (sel < 0 || sel >= n || sel >= LK_CRATE_MAX) {
      lk_refuse(c, (int)LK_REASON_OUT_OF_RANGE);
      return -1;
    }
    c->playing_liked ^= (uint32_t)(1u << sel);
    c->flash_ticks = LK_FLASH_TICKS;
    scrim_touch(c);
    return 0;
  }
}

/* TAP: absolute, one gesture, immediate activation (owner directive
 * 2026-11-01, extended 2026-11-06 with the pointer).
 *
 * Two shapes share this event so the int16 wire needs no new type:
 *   b == 0 (and not on PLAYING)  legacy SECTOR tap: `a` is the sector index
 *                                 (or -1 for "whatever is selected").
 *   otherwise                     POINTER tap: `a`'s low 16 bits are the
 *                                 clock-frame angle (0 = 12 o'clock; a host
 *                                 with the full angle wraps it to int16) and
 *                                 `b` is the radius px from the centre.
 * On PLAYING every tap is a pointer tap (radius 0 is the cover dead zone).
 *
 * Every activation sets `flash_ticks`, so SOMETHING visible happens on the same
 * tick as the tap (INTERACTION §1, Doherty). A refusal — and the dead zone —
 * deliberately does NOT flash: a lit ring after a failed action is a lie
 * (D3: visibly refused). */
static void lk_apply_tap(lk_core *c, int32_t a, int32_t b) {
  int sel;

  if (c->menu_polar == 0) {
    /* The dev escape hatch: no ring, so tap keeps its pre-ring meaning. */
    c->playing = c->playing != 0 ? 0 : 1;
    scrim_touch(c);
    return;
  }

  /* POINTER taps route first: PLAYING always, elsewhere when b names a radius. */
  if (c->screen == (uint8_t)LK_SCREEN_PLAYING || b != 0) {
    int32_t clock = (int32_t)(uint16_t)(uint32_t)(a & 0xFFFF);
    (void)lk_pointer_tap(c, clock, (int)b);
    return;
  }

  if (c->screen == (uint8_t)LK_SCREEN_HOME) {
    sel = a >= 0 ? (int)a : lk_radial_selection(&c->radial);
    if (sel < 0 || sel >= LK_POLAR_ITEMS) {
      /* Refused: moves nothing, flashes nothing, and SAYS SO. */
      lk_refuse(c, (int)LK_REASON_OUT_OF_RANGE);
      return;
    }
    (void)lk_radial_select(&c->radial, sel);
    if (sel == 0)
      c->playing = c->playing != 0 ? 0 : 1;
    else
      lk_screen_request(c, (uint8_t)LK_SCREEN_LIBRARY);
    c->flash_ticks = LK_FLASH_TICKS;
    scrim_touch(c);
    return;
  }

  if (c->screen == (uint8_t)LK_SCREEN_LIBRARY) {
    int n = (int)c->reg.crate.count;
    if (n > (int)LK_RADIAL_ITEM_MAX)
      n = (int)LK_RADIAL_ITEM_MAX;
    sel = a >= 0 ? (int)a : lk_radial_selection(&c->radial_lib);
    if (n <= 0) {
      lk_refuse(c, (int)LK_REASON_EMPTY_CRATE);
      return; /* refused, not guessed */
    }
    if (sel < 0 || sel >= n) {
      lk_refuse(c, (int)LK_REASON_OUT_OF_RANGE);
      return;
    }
    (void)lk_radial_select(&c->radial_lib, sel);
    c->reg.crate.selected = (uint8_t)sel;
    /* A record is entered the way a record is entered: press it. PLAYING is
     * where the CD face lives (RADIAL_OS §12 keeps it off HOME). */
    lk_screen_request(c, (uint8_t)LK_SCREEN_PLAYING);
    c->flash_ticks = LK_FLASH_TICKS;
    scrim_touch(c);
    return;
  }

  /* Ringless screens: the transport is the only action. */
  c->playing = c->playing != 0 ? 0 : 1;
  c->flash_ticks = LK_FLASH_TICKS;
  scrim_touch(c);
}

void lk_apply_event(lk_core *c, const lk_event *e) {
  if (c == 0 || e == 0)
    return;
  switch (e->type) {
  case LK_EV_POWER:
    /* Clamped, not refused: a gauge reporting 105 is a bad sensor, and a
     * visible full battery beats a blank indicator. Any sample — even an
     * out-of-range one — makes the level KNOWN, because "the sensor answered"
     * is exactly what `battery_known` means. */
    {
      int pct = (int)e->a;
      if (pct < 0)
        pct = 0;
      if (pct > 100)
        pct = 100;
      c->battery_pct = (uint8_t)pct;
      c->battery_charging = e->b != 0 ? 1u : 0u;
      c->battery_known = 1u;
    }
    break;
  case LK_EV_ROTATE:
    lk_apply_rotation(c, (int32_t)e->a);
    break;
  case LK_EV_WHEEL_POS:
    /* Absolute Slider Position + touch flag. nt_wheel owns the unwrap, the
     * detent grid, the hysteresis and the velocity (src/wheel.c); the steps
     * it emits ride the ROTATE odometer. Out-of-range positions are rejected
     * there, so a saturated int16 wire value injects no motion. */
    (void)lk_wheel_sample(c, (int32_t)e->a, (int32_t)e->b);
    break;
  case LK_EV_TAP:
    lk_apply_tap(c, (int32_t)e->a, (int32_t)e->b);
    break;
  case LK_EV_LONGPRESS:
    /* Long-press is NOT back (2026-11-06). Back is the 12 o'clock control
     * (lk_screen_back); a hold only means something on PLAYING, where it is
     * the hold side of the quadrant (fast-forward / like / rewind). Anywhere
     * else the hold clock is simply cleared. */
    c->held_ticks = 0;
    if (c->screen == (uint8_t)LK_SCREEN_PLAYING) {
      int32_t clock = (int32_t)(uint16_t)(uint32_t)(e->a & 0xFFFF);
      (void)lk_pointer_hold(c, clock, (int32_t)e->b);
    }
    break;
  case LK_EV_SWIPE:
    /* STUB (was: screen step on x, volume trim on y). */
    break;
  case LK_EV_TICK_HOLD:
    /* Timing infrastructure, not UI: the held-tick counter still runs so
     * hold-derived gestures keep a clock when the mapping returns. */
    if (e->a > 0)
      c->held_ticks += (uint32_t)e->a;
    break;
  case LK_EV_NONE:
  default:
    break;
  }
}
