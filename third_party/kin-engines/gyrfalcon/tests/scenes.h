/* scenes.h — the committed golden-frame scenes (S1_PLAN §6). Native only:
 * builds the exact framebuffer the Node wrapper compares against
 * tests/leafos-gfx-golden.json. Every scene zeroes its framebuffer first, so no
 * uninitialised byte can move the hash. */
#ifndef LEAFOS_GFX_SCENES_H
#define LEAFOS_GFX_SCENES_H

#include "leafos_gfx.h"

#define SCENE_W 128
#define SCENE_H 128
#define SCENE_STRIDE ((SCENE_W + 7) / 8) /* 16 */
#define SCENE_BYTES (SCENE_STRIDE * SCENE_H)

extern const char *const scene_names[];
extern const int scene_total;

/* Decode struct initialisers at file scope for the shared paint values. */
#define SCENE_ON ((lk_paint){LK_ON, 0})
#define SCENE_OFF ((lk_paint){LK_OFF, 0})
#define SCENE_PATTERN ((lk_paint){LK_PATTERN, 0})

/* Zero `fb` (SCENE_BYTES), init a canvas on it, draw scene `idx`, and fill
 * `stats` (may be NULL). */
void scene_render(int idx, uint8_t *fb, gfx_stats *stats);

/* Index of a scene by name, or -1. */
int scene_index(const char *name);

#endif /* LEAFOS_GFX_SCENES_H */
