/* input.c — the event sink (LEAFOS S2): rotation, TAP and LONGPRESS are LIVE.
 *
 * ROTATE deltas AND absolute wheel samples accumulate into motion.pos_steps as
 * the HID odometer; on HOME with the radial menu armed, the same grid steps go
 * to lk_radial_input, so the wheel moves the selection highlight (the sectors
 * are fixed; docs/INTERACTION.md §2). TAP activates the selected HOME sector (or toggles the transport on another screen); LONGPRESS
 * returns to HOME. SWIPE is still a documented stub. The seam still lives in
 * the host shim (host/sim_input.h, O7), so a seam crossing stays a plain
 * integer addition for LK_EV_ROTATE. LK_EV_WHEEL_POS is the deliberate
 * exception: the IQS7222A reports an absolute slider position, so the seam is
 * circumnavigated by nautilus/nt_wheel (src/wheel.c), not by the host.
 */
#include "leafos_core.h"

#include "radial.h"

/* The one rotation path: a signed step count reaching the odometer, and the
 * live polar reference mirroring nautilus/nt_polar_push. Both LK_EV_ROTATE and
 * the wheel's emitted steps go through THIS function, so a host can never get
 * two slightly different rotation behaviours depending on which input it used.
 */
static void lk_apply_rotation(lk_core *c, int32_t steps) {
  /* Verbatim odometer: for ROTATE the host already unwrapped the seam; for
   * the wheel nautilus already did (and quantised to the same grid). */
  c->reg.motion.pos_steps += steps;
  /* LIVE radial HOME: the same 96-grid steps the odometer saw move the
   * selection (radial.c's lk_radial_input). The sectors are fixed; the OLD
   * detent counter + selection clamp below it are stubbed. */
  if (c->menu_polar != 0 && c->screen == (uint8_t)LK_SCREEN_HOME)
    (void)lk_radial_input(c, steps);
  /* STUB (was: detent counter + selection clamp 0..7). The pie owns the
   * selection now; motion.pos_steps above still audits every step. */
}

void lk_apply_event(lk_core *c, const lk_event *e) {
  if (c == 0 || e == 0)
    return;
  switch (e->type) {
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
    /* a = 1/2 are the legacy/dev SCREEN STEP shortcut (1 next, 2 previous)
     * and keep working on every screen. a = 0 is the product gesture:
     * activate the HOME pie's selected sector (PLAY toggles transport;
     * LIBRARY/NOW PLAY request their screen), or toggle the transport on a
     * screen that is not the menu. */
    if (e->a == 1 || e->a == 2) {
      const int n = (int)c->reg.n_screens;
      if (n > 0) {
        int s = (int)c->screen + (e->a == 1 ? 1 : n - 1);
        lk_screen_request(c, (uint8_t)(s % n));
      }
      break;
    }
    if (c->menu_polar != 0 && c->screen == (uint8_t)LK_SCREEN_HOME) {
      const int sel = lk_radial_selection(&c->radial);
      if (sel == 0) {
        c->playing = c->playing != 0 ? 0 : 1;
      } else if (sel > 0 && sel < (int)c->reg.n_screens) {
        lk_screen_request(c, (uint8_t)sel);
      }
      break;
    }
    c->playing = c->playing != 0 ? 0 : 1;
    break;
  case LK_EV_LONGPRESS:
    /* Long-press is the way OUT of a screen in a circular OS (RADIAL_OS §4):
     * from anywhere but HOME it returns to the pie. On HOME it has nothing
     * to undo, so the hold clock is simply cleared. */
    c->held_ticks = 0;
    if (c->screen != (uint8_t)LK_SCREEN_HOME)
      lk_screen_request(c, (uint8_t)LK_SCREEN_HOME);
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
