/* wheel.c — the IQS7222A absolute slider, wired into the core (LEAFOS S3).
 *
 * WHAT THIS FILE IS. glue, and only glue. The ring is a 4-fang capacitive
 * slider that reports an ABSOLUTE position (0..Slider Resolution); the whole
 * model — circular seam unwrap, detent quantisation, direction-reversal
 * hysteresis, velocity — lives in nautilus/nt_wheel.c (the pin, read-only,
 * shared with the device firmware). Three things are genuinely this file's
 * job and nothing else is:
 *
 *   1. the CONTEXT lives in the caller's arena (lk_core), not in a
 *      file-scope static, so two cores in one process cannot share a wheel
 *      and two runs of the same sample sequence are identical (AGENTS.md §2);
 *   2. the ODOMETER: the steps nt_wheel emits feed the same
 *      reg.motion.pos_steps counter LK_EV_ROTATE feeds, so every consumer of
 *      the rotation odometer works unchanged;
 *   3. the CLICK EDGES: nautilus reports grid steps, the page wants "a
 *      detent was crossed, this way". Edge counting is a division away, but
 *      it is the kind of division that drifts if it is done twice in two
 *      places, so it is done once, here, against the same grid nautilus
 *      quantised to.
 *
 * NO SMOOTHING, NO RADIUS, NO CLICK. The IQS7222A filters the position
 * on-chip by movement speed (datasheet 6.1), so a second low-pass here would
 * fight it and add lag; a slider has one dimension, so there is no annulus
 * hit test to invent (nt_wheel.h, decisions 16-17); and whether a click is
 * audible is a platform concern, so this file reports the edge and plays
 * nothing.
 *
 * STORAGE. lk_core holds the nt_wheel_t as LK_WHEEL_CTX_WORDS int32_t words,
 * because include/leafos/leafos_core.h must stay compilable without the
 * nautilus include path (the wasm parity gate syntax-checks a TU that
 * includes it with only the gfx include dir). The overlay below is therefore
 * a type pun; the two _Static_asserts are the tripwire that makes a nautilus
 * layout change a build error instead of silent corruption, and CMakeLists
 * builds THIS file with -fno-strict-aliasing so the pun is not an
 * optimisation gamble. nt_wheel_t has no pointer members and no float, so the
 * bytes are plain integers on every ABI.
 *
 * Integer-only, no heap, no libm, no RNG, no wall clock: position in, steps
 * out, ticks in. That is what lets the module link under -nostdlib with no
 * math symbols in it at all.
 */
#include "leafos_core.h"

#include <stddef.h>

#include "nautilus/nt_wheel.h"

/* The storage contract (see "STORAGE" above). Size catches a context that
 * grows; alignment catches a context that would need more than the int32_t
 * words give it. */
_Static_assert(sizeof(nt_wheel_t) == (size_t)LK_WHEEL_CTX_WORDS * sizeof(int32_t),
               "LK_WHEEL_CTX_WORDS no longer matches sizeof(nt_wheel_t)");
_Static_assert(_Alignof(nt_wheel_t) <= _Alignof(int32_t),
               "nt_wheel_t needs stronger alignment than its word storage");

/* The overlay: identical address, the nautilus type on top. */
static nt_wheel_t *wheel(lk_core *c) {
  return (nt_wheel_t *)(void *)c->wheel_ctx;
}

static const nt_wheel_t *wheel_const(const lk_core *c) {
  return (const nt_wheel_t *)(const void *)c->wheel_ctx;
}

/* Detent index for the grid odometer: floor(odometer * detents / grid), with
 * FLOOR division so travelling backwards counts one click at a time instead
 * of rounding towards zero and stalling a click short (the same convention
 * nt_wheel's own detent_index uses, which is what keeps the two agreeing).
 *
 * This is the inverse of the mapping nt_wheel used to quantise: it emits
 * floor(detent_index * RANGE / detents) grid steps, so re-deriving the index
 * from an accumulated grid position gives back the click that was crossed,
 * for a dividing count exactly and for a non-dividing count (7, 10, 20 …)
 * at the same 13-or-14-step schedule the library documents.
 *
 * Overflow: the odometer is a signed grid position (96 per turn), so an
 * int32 overflow needs ~22 million turns of continuous rotation in one
 * session; not a reachable state, and it wraps rather than corrupts memory. */
static int32_t detent_index_of(int32_t odometer, int32_t detents) {
  int32_t num = odometer * detents;
  int32_t q = num / LK_WHEEL_RANGE;

  if (num % LK_WHEEL_RANGE < 0)
    q -= 1; /* floor, not truncation */
  return q;
}

void lk_wheel_config(lk_core *c, int32_t period, int32_t detents,
                     int32_t reversal) {
  int32_t d;
  if (c == 0)
    return;
  /* nautilus clamps instead of failing (init cannot report), so the mirror
   * has to clamp on the same boundaries or the edge counter would divide by
   * a number the library never accepted. */
  d = detents;
  if (d < 1)
    d = 1;
  else if (d > LK_WHEEL_RANGE)
    d = LK_WHEEL_RANGE;

  /* REPLACES the context: the accumulated position, the velocity window and
   * the carry are all in old units (or meaningless), so a reconfiguration is
   * a clean arm rather than a live retune. A page configures from the sensor
   * configuration it just read, before the first sample. */
  nt_wheel_init(wheel(c), period, (int)d, reversal);
  c->wheel_detents = d;
  c->wheel_detent_pos = 0;
  c->wheel_detent_last = 0;
  c->wheel_detent_pending = 0;
}

int32_t lk_wheel_sample(lk_core *c, int32_t pos, int32_t touching) {
  int32_t steps;
  if (c == 0)
    return 0;
  /* Reject, do not clamp: a position outside the register's range is a
   * transport error or a saturated wire value, not a reading. nautilus would
   * clamp it to the slider's end-points and turn the difference into travel
   * the finger never made (up to half a turn, via the shortest-arc unwrap),
   * which is a phantom click. Rejecting costs one sample; clamping invents
   * motion. (In-range-but-past-period values are nautilus's business and it
   * clamps those itself, by contract.) */
  if (pos < 0 || pos > LK_WHEEL_POS_MAX)
    return 0;

  /* One tick per sample: the core's fixed logical rate (LK_TICK_HZ) is the
   * only clock the model has, and the wheel path is sampled once per tick by
   * both hosts. */
  steps = nt_wheel_push(wheel(c), pos, touching != 0, 1u);
  if (steps == 0)
    return 0;

  /* The odometer: the very counter LK_EV_ROTATE feeds, so selection, menus
   * and lk_motion_pos keep working with no wheel-specific branch. */
  c->reg.motion.pos_steps += steps;

  /* Detent edges: the difference of the detent index over the accumulated
   * grid position. Read-and-clear at the bridge (lk_wheel_take_detents), so a
   * page that never reads it simply accumulates edges instead of losing them
   * mid-frame. */
  c->wheel_detent_pos += steps;
  {
    const int32_t idx =
        detent_index_of(c->wheel_detent_pos, c->wheel_detents);
    c->wheel_detent_pending += idx - c->wheel_detent_last;
    c->wheel_detent_last = idx;
  }
  return steps;
}

int32_t lk_wheel_velocity(const lk_core *c) {
  if (c == 0)
    return 0;
  return nt_wheel_velocity(wheel_const(c));
}

int32_t lk_wheel_take_detents(lk_core *c) {
  int32_t n;
  if (c == 0)
    return 0;
  n = c->wheel_detent_pending;
  c->wheel_detent_pending = 0;
  return n;
}
