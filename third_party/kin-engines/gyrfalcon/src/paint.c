/* paint.c — the `lk_paint` vocabulary (LEAFOS §2) and its deterministic
 * resolution to a 1-bit value. This *is* the KIN_SPEC §8 RGBA/alpha -> 1-bit
 * translation: LK_ON/LK_OFF are ink/no-ink, LK_PATTERN is a stable 1-px
 * checkerboard, LK_DITHER is an ordered Bayer 4x4 threshold. No float, no RNG
 * (D2/D4) — identical inputs hash identically (D5). */
#include "leafos_gfx_internal.h"

/* Standard ordered-dither matrix, values 0..15 (level L in 0..16). */
const uint8_t gfx_bayer4[4][4] = {
    {0, 8, 2, 10},
    {12, 4, 14, 6},
    {3, 11, 1, 9},
    {15, 7, 13, 5},
};

uint8_t gfx_bit_mask(int x) { return (uint8_t)(0x80u >> ((unsigned)x & 7u)); }

uint8_t gfx_paint_bit(lk_paint p, int x, int y) {
  switch (p.kind) {
  case LK_ON:
    return 1u;
  case LK_OFF:
    return 0u;
  case LK_PATTERN:
    return (uint8_t)(((unsigned)x ^ (unsigned)y) & 1u);
  case LK_DITHER: {
    /* Clamp: level > 16 saturates fully ON (Bayer max is 15 < 16), so
     * pinning to 16 keeps the identical result while stating it. */
    unsigned lvl = p.level > 16u ? 16u : (unsigned)p.level;
    return (uint8_t)(gfx_bayer4[(unsigned)y & 3u][(unsigned)x & 3u] < lvl);
  }
  default:
    /* Unknown kind: renders OFF (documented in leafos_gfx.h). */
    return 0u;
  }
}
