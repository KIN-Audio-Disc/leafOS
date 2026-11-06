/* cd.c — the CD face adapter: lk_core <-> morpho's mg_cd_state.
 *
 * Nothing here decides anything about the effect. The phase lock, the preset
 * tuples, the phase advance, the gain/flags/seed clamps and the op call are
 * morpho's (kin-engines/morpho, docs/CD_EFFECT.md); this file translates the
 * core's opaque word storage into the library's context and supplies the two
 * numbers that belong to this device: the face geometry and the preset ids the
 * wasm host names.
 *
 * Integer-only, no heap, no globals, no clock — inherited from both sides.
 * The face advances once per logical tick, so (config, tick count) is the
 * frame on every host (D5). */
#include "cd.h"

#include "morpho/mg_cd_effect.h"

/* The state is stored as words because leafos_core.h must not include morpho
 * (see LK_CD_CTX_WORDS). These asserts turn a morpho layout change into a
 * build error instead of a silent truncation. */
_Static_assert(sizeof(mg_cd_state) == (size_t)LK_CD_CTX_WORDS * sizeof(int32_t),
               "LK_CD_CTX_WORDS no longer matches sizeof(mg_cd_state)");
_Static_assert(_Alignof(mg_cd_state) <= _Alignof(int32_t),
               "mg_cd_state needs stronger alignment than its word storage");

/* The host names a preset by a number carried in the pin's host contract
 * (docs/effects/cd-effect.json, "presets[].id"). A renumbering on either side
 * would silently draw a different face, so pin the agreement at build time. */
_Static_assert(LK_CD_HOVER == MG_CD_HOVER, "preset id 0 drifted from morpho");
_Static_assert(LK_CD_DRIFT == MG_CD_DRIFT, "preset id 1 drifted from morpho");
_Static_assert(LK_CD_REVERSE == MG_CD_REVERSE,
               "preset id 2 drifted from morpho");
_Static_assert(LK_CD_SHOWCASE == MG_CD_SHOWCASE,
               "preset id 3 drifted from morpho");

/* The overlay: identical address, the morpho type on top. */
static mg_cd_state *cd(lk_core *c) { return (mg_cd_state *)(void *)c->cd_ctx; }

static const mg_cd_state *cd_const(const lk_core *c) {
  return (const mg_cd_state *)(const void *)c->cd_ctx;
}

void lk_cd_reset(lk_core *c) {
  if (c == 0)
    return;
  mg_cd_init(cd(c));
  /* The core's documented parked defaults, applied through the same clamp
   * path a host uses so there is one config verb, not two. */
  mg_cd_config(cd(c), 0, 0, 8192, 128, 0x17, 0);
}

void lk_cd_config(lk_core *c, int enable, int32_t step_bam, int light_bam,
                  int gain, int flags, int seed) {
  if (c == 0)
    return;
  mg_cd_config(cd(c), enable, step_bam, light_bam, gain, flags, seed);
}

void lk_cd_apply_preset(lk_core *c, int preset_id, int gain, int flags,
                        int seed) {
  const mg_cd_motion *m;
  if (c == 0)
    return;
  m = mg_cd_preset(preset_id);
  if (m == 0)
    return; /* unknown id: the core is untouched, as the host expects */
  mg_cd_preset_apply(cd(c), m, gain, flags, seed);
}

int32_t lk_cd_lock_step(int rpm, int eye_hz, int32_t detune_q16) {
  return mg_cd_lock_step(rpm, eye_hz, detune_q16);
}

/* Field reader (contract in cd.h). The state is morpho's, so the field names
 * are read through the same overlay the setters write: one translation unit
 * owns the mapping, and a morpho layout change is still a build error here
 * (the _Static_assert above) rather than a silently different field. */
int32_t lk_cd_field(const lk_core *c, int32_t field) {
  const mg_cd_state *s;
  if (c == 0)
    return -1;
  s = cd_const(c);
  switch (field) {
  case 0:
    return (int32_t)s->enable;
  case 1:
    /* BAM16 is a modulo-2^16 angle: only the low 16 bits ever reach the
     * primitive (mg_cd_draw masks), so the readback reports the same angle
     * the draw uses rather than a 32-bit accumulator no renderer sees. */
    return (int32_t)(s->phase_bam & 0xFFFFu);
  case 2:
    return s->step_bam;
  case 3:
    return (int32_t)s->light_bam;
  case 4:
    return (int32_t)s->gain;
  case 5:
    return (int32_t)s->flags;
  case 6:
    return (int32_t)s->seed;
  default:
    return -1;
  }
}

void lk_cd_tick(lk_core *c) {
  if (c == 0)
    return;
  /* The scrub window IS this face's visibility clock (leafos_core.h
   * LK_PLAYING_SCRUB_TICKS): a rewind / fast-forward hold arms it in input.c
   * and the PLAYING face reads it every frame, so it counts down next to the
   * phase it gates rather than in lk_tick's own clock row. Expiry returns the
   * face to the cover on its own; leaving PLAYING clears it in input.c, so a
   * revisit always lands on the cover. */
  if (c->scrub_ticks > 0u)
    c->scrub_ticks--;
  mg_cd_tick(cd(c));
}

void lk_cd_draw(lk_core *c) {
  if (c == 0)
    return;
  /* Medallion scale, not panel scale: the only caller is PLAYING's scrub
   * moment (layers.c lk_playing_face), where the plate is the cover's flip
   * side and must stay inside the cover circle (LK_CD_SCRUB_R, cd.h). */
  mg_cd_draw(cd_const(c), &c->cc, LK_CD_CX, LK_CD_CY, LK_CD_SCRUB_R);
}
