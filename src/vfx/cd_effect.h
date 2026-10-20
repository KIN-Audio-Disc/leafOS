/* cd_effect.h — the CD face driver (op cd_disc consumer, leafos side).
 *
 * The driver owns per-FRAME state only (phase advance, preset tuples,
 * phase-lock capture): every per-PIXEL decision lives in the reference
 * implementation (gyrfalcon c_cd_disc), reached through the op table's
 * engine entry — never a second declaration of the pixel path. Integer-
 * only, no heap, deterministic (D5): the same (config, tick count) draws
 * the same bytes on every host.
 *
 * Fixed-point contract (mirrors docs/effects/cd-effect.json):
 * phase/step are BAM16 (65536 = one turn, wrap by mask), light is BAM16
 * azimuth, gain is u8 with 128 = 1.0, flags packs maxOrder[1:0] (1..3),
 * wear[3:2] (0..3), groove[4], lod[6:5], seed is the per-disc wear seed.
 * Face geometry is fixed pressing geometry (centre 120,120, radius 119),
 * not a parameter. */
#ifndef LK_CD_EFFECT_H
#define LK_CD_EFFECT_H

#include <stdint.h>

#include "leafos_core.h"

/* Face geometry: full-aperture data side (the layer contract: face 119). */
#define LK_CD_CX 120
#define LK_CD_CY 120
#define LK_CD_R 119

/* Preset ids (coherent motion tuples; knobs stay coupled by construction). */
#define LK_CD_HOVER 0
#define LK_CD_DRIFT 1
#define LK_CD_REVERSE 2
#define LK_CD_SHOWCASE 3

/* Phase-lock capture window: +/-3% around whole-rev multiples (the k=1
 * hover capture: 3600 RPM lands exactly one rev/tick on the 60 Hz eye). */
#define LK_CD_LOCK_PCT 3
/* Detune throw: +/-0.25 rev/tick at full deflection (cubic response). */
#define LK_CD_DETUNE_Q16 16384

/* Coherent motion tuple: the four axes the phase-lock ratio couples
 * (cruise RPM, eye rate, detune Q16 in [-65536, 65536]). */
typedef struct {
  int rpm;
  int eye_hz;
  int32_t detune_q16;
} lk_cd_motion;

/* The four one-click states (shared with the retired studio presets). */
extern const lk_cd_motion LK_CD_PRESET_HOVER;
extern const lk_cd_motion LK_CD_PRESET_DRIFT;
extern const lk_cd_motion LK_CD_PRESET_REVERSE;
extern const lk_cd_motion LK_CD_PRESET_SHOWCASE;

/* The preset tuple for an id (LK_CD_HOVER..LK_CD_SHOWCASE), or NULL for an
 * unknown id. The host asks for the tuple BY ID: the phase lock that turns a
 * tuple into a per-tick step lives here, so a host that recomputed the step
 * would be a SECOND implementation of the lock (the ADR's "one contract,
 * several implementations" defect). */
const lk_cd_motion *lk_cd_preset(int id);

/* Phase-lock step: per-tick BAM16 advance for (rpm, eye_hz, detune).
 * Snaps to k whole turns inside +/-3% (k >= 1 only) plus the cubic
 * detune term; outside capture the raw advance passes through. */
int32_t lk_cd_lock_step(int rpm, int eye_hz, int32_t detune_q16);

/* Host setters (state only, never rendering): fill the core CD fields. */
void lk_cd_config(lk_core *c, int enable, int32_t step_bam, int light_bam,
                  int gain, int flags, int seed);
void lk_cd_preset_apply(lk_core *c, const lk_cd_motion *m, int gain, int flags,
                        int seed);

/* Per-tick advance (called from lk_tick): phase += step while enabled. */
void lk_cd_tick(lk_core *c);

/* Frame draw (called from lk_layer_gfx): emits op cd_disc while enabled. */
void lk_cd_draw(lk_core *c);

#endif /* LK_CD_EFFECT_H */
