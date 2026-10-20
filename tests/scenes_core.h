/* scenes_core.h — the committed S2 golden scenes (native only).
 * Each scene inits nothing itself: the runner hands it a fresh core and
 * the scene runs a scripted (events, tick count) log, so the frame is a
 * pure function of the log (D5). The seam scene builds its ROTATE deltas
 * through the HOST shim (lk_host_unwrap) — the core under test only
 * ever sees pre-unwrapped integers. */
#ifndef LEAFOS_CORE_SCENES_H
#define LEAFOS_CORE_SCENES_H

#include "leafos_core.h"

extern const char *const core_scene_names[];
extern const int core_scene_total;

/* Run the scripted log for scene `idx` on an already-init'd core. */
void core_scene_run(int idx, lk_core *c);

/* Index of a scene by name, or -1. */
int core_scene_index(const char *name);

/* Polar menu-layer scenes (menu_polar mode: enable + rotate + settle +
 * disable round-trip). A SEPARATE registry from the 8 S2 scenes above:
 * coverage today is the native ctest checks in test_core.c (`pnpm core:test`)
 * — per-scene POLAR frame hashes + flag/API/input exact checks — plus the 4
 * scene names/order asserted in tests/leafos.test.mjs. Committed *pixel*
 * goldens for polar were dropped in fc90218 (GOLDEN_POLAR_* and
 * tests/leafos-golden.json are both gone). polar_sel has no state accessor by
 * design (flag + API only), so its selection behaviour rests on the
 * motion/selection exact checks in test_core.c. */
extern const char *const polar_scene_names[];
extern const int polar_scene_total;

/* Run the scripted log for polar scene `idx` on an already-init'd core. */
void polar_scene_run(int idx, lk_core *c);

/* Index of a polar scene by name, or -1. */
int polar_scene_index(const char *name);

#endif /* LEAFOS_CORE_SCENES_H */
