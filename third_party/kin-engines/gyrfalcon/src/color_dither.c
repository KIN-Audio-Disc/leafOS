/* color_dither.c — the S1b quantisation math (KIN_SPEC §8 + O14).
 *
 * Working RGB888 (0..255/channel) -> RGB222 (0..3/channel, packed `rrggbb`).
 * Ordered Bayer 4x4 only: no temporal dither, no error diffusion (the
 * kin-emu colour dump maps channels back with ch*85 for the same reason).
 * Integer-only, allocation-free, deterministic (D2/D3/D5).
 *
 * Exact path: q = (v*3 + 127)/255 maps {0,85,170,255} -> {0,1,2,3} exactly.
 *
 * Dithered path: exact RGB222 levels still snap (remainder of v*3 / 255 is
 * zero => no spread, so solid 64-chip fills stay solid under dither); any
 * in-between value spreads with threshold t = bayer*17 (0..255 across the
 * 16 cells), rounding up iff rem + t >= 255. Round-up density is rem/255,
 * i.e. the working value's position between the two neighbour levels. */
#include "leafos_gfx_color.h"

#include "leafos_gfx_internal.h"

/* Bayer threshold for (x, y) spread across the full 0..255 range. */
static uint32_t c_bayer_t(int x, int y) {
  uint32_t b = gfx_bayer4[(unsigned)y & 3u][(unsigned)x & 3u];
  return b * 17u; /* 0, 17, ..., 255 */
}

/* One channel 0..255 -> 0..3. `dither` mirrors c_quantize_frame's flag. */
static uint32_t c_quant_ch(uint32_t v, int x, int y, int dither) {
  uint32_t q3 = v * 3u;
  uint32_t base = q3 / 255u;
  if (dither == 0)
    return (q3 + 127u) / 255u;
  if (q3 % 255u == 0u)
    return base; /* exact level: snap, never spread */
  if ((q3 % 255u) + c_bayer_t(x, y) >= 255u)
    base++;
  return base > 3u ? 3u : base;
}

/* One working pixel -> packed RGB222 (top two bits zero). Shared by
 * c_quantize_frame; exposed for the golden tests. */
uint8_t lk_color_quant_px(uint32_t r, uint32_t g, uint32_t b, int x, int y,
                          int dither) {
  uint32_t qr = c_quant_ch(r, x, y, dither);
  uint32_t qg = c_quant_ch(g, x, y, dither);
  uint32_t qb = c_quant_ch(b, x, y, dither);
  return (uint8_t)((qr << 4) | (qg << 2) | qb);
}
