/* ring.c — BAM16 arc with thickness. sin/cos come from a committed Q1.15
 * quarter-indexed table (index (ang>>8)&0xFF; cos = sin(ang + 16384)); the
 * radial step is integer. No float anywhere (D2, docs/LEAFOS.md §3). */
#include "leafos_gfx_internal.h"

/* Shared BAM16 sine table (declared in leafos_gfx.h). sin(2*pi*i/256) *
 * 32767, rounded; i = 64 is +1 (32767), i = 192 is -1. Non-static so
 * lk_bam_sincos (color.c) walks the identical table — one definition, no
 * drift. */
const int16_t gfx_bam_sin_q15[256] = {
    0,      804,    1608,   2410,   3212,   4011,   4808,   5602,   6393,
    7179,   7962,   8739,   9512,   10278,  11039,  11793,  12539,  13279,
    14010,  14732,  15446,  16151,  16846,  17530,  18204,  18868,  19519,
    20159,  20787,  21403,  22005,  22594,  23170,  23731,  24279,  24811,
    25329,  25832,  26319,  26790,  27245,  27683,  28105,  28510,  28898,
    29268,  29621,  29956,  30273,  30571,  30852,  31113,  31356,  31580,
    31785,  31971,  32137,  32285,  32412,  32521,  32609,  32678,  32728,
    32757,  32767,  32757,  32728,  32678,  32609,  32521,  32412,  32285,
    32137,  31971,  31785,  31580,  31356,  31113,  30852,  30571,  30273,
    29956,  29621,  29268,  28898,  28510,  28105,  27683,  27245,  26790,
    26319,  25832,  25329,  24811,  24279,  23731,  23170,  22594,  22005,
    21403,  20787,  20159,  19519,  18868,  18204,  17530,  16846,  16151,
    15446,  14732,  14010,  13279,  12539,  11793,  11039,  10278,  9512,
    8739,   7962,   7179,   6393,   5602,   4808,   4011,   3212,   2410,
    1608,   804,    0,      -804,   -1608,  -2410,  -3212,  -4011,  -4808,
    -5602,  -6393,  -7179,  -7962,  -8739,  -9512,  -10278, -11039, -11793,
    -12539, -13279, -14010, -14732, -15446, -16151, -16846, -17530, -18204,
    -18868, -19519, -20159, -20787, -21403, -22005, -22594, -23170, -23731,
    -24279, -24811, -25329, -25832, -26319, -26790, -27245, -27683, -28105,
    -28510, -28898, -29268, -29621, -29956, -30273, -30571, -30852, -31113,
    -31356, -31580, -31785, -31971, -32137, -32285, -32412, -32521, -32609,
    -32678, -32728, -32757, -32767, -32757, -32728, -32678, -32609, -32521,
    -32412, -32285, -32137, -31971, -31785, -31580, -31356, -31113, -30852,
    -30571, -30273, -29956, -29621, -29268, -28898, -28510, -28105, -27683,
    -27245, -26790, -26319, -25832, -25329, -24811, -24279, -23731, -23170,
    -22594, -22005, -21403, -20787, -20159, -19519, -18868, -18204, -17530,
    -16846, -16151, -15446, -14732, -14010, -13279, -12539, -11793, -11039,
    -10278, -9512,  -8739,  -7962,  -7179,  -6393,  -5602,  -4808,  -4011,
    -3212,  -2410,  -1608,  -804};

static void ring_angle(lk_canvas *c, int cx, int cy, int r, int thickness,
                       int ang, lk_paint p) {
  int idx = (ang >> 8) & 0xFF;
  int s = gfx_bam_sin_q15[idx];
  int co = gfx_bam_sin_q15[(idx + 64) & 0xFF];
  for (int i = 0; i < thickness; i++) {
    int rr = r - i;
    if (rr <= 0)
      break;
    /* >> is an arithmetic shift on the clang hosted + wasm32 targets used
     * here (two's-complement assumed): exact / 32768 for non-negative
     * products, floor / 32768 for negative ones. A negative (rr*co)/(rr*s)
     * product just below a multiple of 32768 therefore floors one further
     * pixel away from zero than truncation would — a <=1px bias on near-zero
     * negative offsets. Golden scenes pin the result. */
    int px = cx + ((rr * co) >> 15);
    int py = cy + ((rr * s) >> 15);
    gfx_plot(c, px, py, gfx_paint_bit(p, px, py));
  }
}

void gfx_ring(lk_canvas *c, int cx, int cy, int r, int thickness, int a0,
              int a1, lk_paint p) {
  if (c == NULL)
    return;
  gfx_op_begin(c);
  if (r <= 0 || thickness <= 0)
    return;

  /* angular step: LK_TURN / (8*r), at least one BAM16 unit. The `long`
   * intermediate only matters past r ~ 2^28; every realistic r takes the
   * identical `int` path (golden-pinned). */
  long denom = 8L * (long)(r > 1 ? r : 1);
  int step = (int)(LK_TURN / denom);
  if (step < 1)
    step = 1;

  int base = ((a0 % LK_TURN) + LK_TURN) % LK_TURN;
  int span = (((a1 - a0) % LK_TURN) + LK_TURN) % LK_TURN;

  int k = 0;
  for (; k < span; k += step) {
    ring_angle(c, cx, cy, r, thickness, (base + k) % LK_TURN, p);
  }
  /* always emit the far endpoint (k == span) exactly */
  ring_angle(c, cx, cy, r, thickness, (base + span) % LK_TURN, p);
}
