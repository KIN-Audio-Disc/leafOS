/* cd_effect.c — the CD face driver (op cd_disc consumer, leafos side).
 *
 * Per-frame work only: the phase-lock step (integer k-capture), the
 * preset tuples, and the single op emission. The pixel path (Stam
 * projection, Bruton bands, tent envelope, dome Fresnel, groove hash)
 * lives in gyrfalcon c_cd_disc and is called here by its op-table
 * engine name — this file holds no pixel loop, so the two backends the
 * ADR admits (software reference now, fixed-function later) stay one
 * implementation. Integer-only, no heap, no time source (D1-D3); the
 * tick index is the only clock, so (config, tick count) is the frame. */
#include "cd_effect.h"

/* Coherent presets: cruise RPM, eye rate, detune. HOVER is the k=1
 * capture (3600 = 60*60*1: exactly one rev/tick on the 60 Hz eye, so
 * the displayed disc freezes). DRIFT adds +0.2 detune (slow forward
 * creep); REVERSE -0.4 (backward time-lapse); SHOWCASE parks the face
 * (strobe off, op not emitted — the idle turntable needs no pixels). */
const lk_cd_motion LK_CD_PRESET_HOVER = {3600, 60, 0};
const lk_cd_motion LK_CD_PRESET_DRIFT = {3600, 60, 13107};
const lk_cd_motion LK_CD_PRESET_REVERSE = {3600, 60, -26214};
const lk_cd_motion LK_CD_PRESET_SHOWCASE = {0, 60, 0};

const lk_cd_motion *lk_cd_preset(int id) {
  switch (id) {
  case LK_CD_HOVER:
    return &LK_CD_PRESET_HOVER;
  case LK_CD_DRIFT:
    return &LK_CD_PRESET_DRIFT;
  case LK_CD_REVERSE:
    return &LK_CD_PRESET_REVERSE;
  case LK_CD_SHOWCASE:
    return &LK_CD_PRESET_SHOWCASE;
  default:
    return 0;
  }
}

int32_t lk_cd_lock_step(int rpm, int eye_hz, int32_t detune_q16) {
  int32_t rev_q16, k, locked_step, diff;
  int64_t d, d3;
  if (eye_hz <= 0 || rpm <= 0)
    return 0;
  /* Revs per eye-tick in Q16: rpm/(60*eye_hz) turns. rpm <= 28800 keeps
   * rpm*65536 inside int32 (28800*65536 = 1887436800 < 2^31). */
  if (rpm > 28800)
    rpm = 28800;
  rev_q16 = (int32_t)(((int32_t)rpm * 65536) / (60 * eye_hz));
  k = (rev_q16 + 32768) >> 16;
  if (k >= 1) {
    locked_step = k * 65536;
    diff = rev_q16 - locked_step;
    if (diff < 0)
      diff = -diff;
    /* Capture: within +/-3% of the multiple (integer percent, no FP). */
    if (diff * 100 <= LK_CD_LOCK_PCT * locked_step) {
      /* Cubic detune: dense steps near hover, wild at the ends. */
      if (detune_q16 < -65536)
        detune_q16 = -65536;
      if (detune_q16 > 65536)
        detune_q16 = 65536;
      d = (int64_t)detune_q16;
      d3 = (((d * d) >> 16) * d) >> 16;
      locked_step += (int32_t)((d3 * LK_CD_DETUNE_Q16) >> 16);
      return locked_step;
    }
  }
  return rev_q16;
}

void lk_cd_config(lk_core *c, int enable, int32_t step_bam, int light_bam,
                  int gain, int flags, int seed) {
  if (c == 0)
    return;
  c->cd_enable = enable != 0 ? (uint8_t)1 : (uint8_t)0;
  c->cd_step_bam = step_bam;
  if (light_bam < 0)
    light_bam = 0;
  c->cd_light_bam = (uint16_t)((uint32_t)light_bam & 0xFFFFu);
  if (gain < 0)
    gain = 0;
  if (gain > 255)
    gain = 255;
  c->cd_gain = (uint8_t)gain;
  c->cd_flags = (uint8_t)((uint32_t)flags & 0xFFu);
  c->cd_seed = (uint8_t)((uint32_t)seed & 0xFFu);
}

void lk_cd_preset_apply(lk_core *c, const lk_cd_motion *m, int gain, int flags,
                        int seed) {
  int32_t step;
  if (c == 0 || m == 0)
    return;
  if (m->rpm <= 0) {
    /* SHOWCASE: strobe off, face parked (layer draws nothing). */
    lk_cd_config(c, 0, 0, 0, gain, flags, seed);
    return;
  }
  step = lk_cd_lock_step(m->rpm, m->eye_hz, m->detune_q16);
  lk_cd_config(c, 1, step, 8192, gain, flags, seed);
}

void lk_cd_tick(lk_core *c) {
  if (c == 0)
    return;
  if (c->cd_enable == 0)
    return;
  /* BAM16 wraps by construction; the draw masks to 16 bits. */
  c->cd_phase_bam += c->cd_step_bam;
}

void lk_cd_draw(lk_core *c) {
  if (c == 0)
    return;
  if (c->cd_enable == 0)
    return;
  c_cd_disc(&c->cc, LK_CD_CX, LK_CD_CY, LK_CD_R,
            c->cd_phase_bam & 0xFFFF, c->cd_light_bam, c->cd_gain,
            c->cd_flags, c->cd_seed);
}
