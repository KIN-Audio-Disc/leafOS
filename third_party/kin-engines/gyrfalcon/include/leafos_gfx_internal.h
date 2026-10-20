/* leafos_gfx_internal.h — private surface shared between leafos-gfx translation
 * units. Not installed, not part of the public contract. */
#ifndef LEAFOS_GFX_INTERNAL_H
#define LEAFOS_GFX_INTERNAL_H

#include "leafos_gfx.h"

/* canvas.c — the single pixel writer. Clip-tests, packs the bit (MSB = left),
 * sets the line dirty bit + unions dirty_rect, bumps touched_pixels. */
void gfx_plot(lk_canvas *c, int x, int y, int on);

/* Bump the per-frame draw-call counter (LEAFOS §5 `gfx_ops`). */
void gfx_op_begin(lk_canvas *c);

/* paint.c (KIN_SPEC §8) — committed Bayer 4x4 matrix, values 0..15. */
extern const uint8_t gfx_bayer4[4][4];

/* font_6x8.c — ASCII 32..127, column-major, bit row = (byte >> row) & 1. */
extern const uint8_t font_6x8[96][6];

/* paint.c — MSB-first bit mask for column x (0x80 >> (x & 7)). */
uint8_t gfx_bit_mask(int x);

#endif /* LEAFOS_GFX_INTERNAL_H */
