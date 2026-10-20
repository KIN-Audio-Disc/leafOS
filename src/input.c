/* input.c — the event sink (LEAFOS S2): STUBBED for the UX redesign.
 *
 * What stays live: the queue stores PRE-UNWRAPPED deltas verbatim and the
 * tick drains them (see tick.c); ROTATE deltas accumulate into
 * motion.pos_steps as the HID odometer. Everything else below is a
 * documented no-op: detents, selection, screens, taps, swipes, holds and
 * the polar command angle are the designer's interaction logic to program
 * from the p5.js prototype (algorithm reference: nautilus/nt_polar.*).
 * The seam still lives in the host shim (host/sim_input.h, O7), so a seam
 * crossing stays a plain integer addition whatever the mapping becomes.
 */
#include "leafos_core.h"

void lk_apply_event(lk_core *c, const lk_event *e) {
  if (c == 0 || e == 0)
    return;
  switch (e->type) {
  case LK_EV_ROTATE:
    /* Verbatim odometer: the host already unwrapped the seam. */
    c->reg.motion.pos_steps += (int32_t)e->a;
    /* LIVE reference (mirrors nautilus/nt_polar_push): on polar+HOME the
     * wheel drives the finger/command angle + wrap-aware reselect. The
     * OLD detent counter + selection clamp below it are stubbed — that
     * mapping is redesigned in p5.js. */
    if (c->menu_polar != 0 && c->screen == (uint8_t)LK_SCREEN_HOME) {
      lk_polar_rotate(c, (int32_t)e->a);
      break;
    }
    /* STUB (was: detent counter + selection clamp 0..7). The new mapping
     * — how steps become selection/menu motion — is designed in p5.js
     * first, then lands here. motion.pos_steps above still audits every
     * step, so lk_motion_pos keeps working. */
    break;
  case LK_EV_TAP:
    /* STUB (was: play/pause on target 0, screen step on 1/2). Tap
     * meanings belong to the new interaction design. */
    break;
  case LK_EV_LONGPRESS:
    /* STUB (was: stop + park on HOME). Hold thresholds stay host-derived
     * (lk_iqs_hold shape); what a long press DOES is redesigned. */
    c->held_ticks = 0;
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
