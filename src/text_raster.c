/* text_raster.c — the MSDF sampler: glyph runs in, coverage out (renders nothing
 * else).
 *
 * Contract: docs/GLYPH_RUN.md §1.1 and §3. Layout (src/text.c) owns POSITIONS
 * and emits glyph runs; this unit owns PIXELS: it takes each run, finds the
 * glyph's cell in the bound atlas, inverse-maps the destination box into cell
 * space, bilinearly samples the three distance channels, and hands one row of
 * 8-bit coverage at a time to gyrfalcon's `c_blit_a8`. Text therefore rides the
 * ONE work writer (`c_plot`): clip stack, round aperture, alpha composite,
 * dirty-line bits and `touched_pixels` all behave exactly as for a `c_rect` of
 * the same area, and text can be drawn BETWEEN other elements at a call site.
 *
 * ── Integer only, and why every formula looks like that ──────────────────
 *
 * The wasm build is `-nostdlib` with zero libm imports and the core is
 * deterministic by contract (AGENTS.md §2), so there is no float, no `exp`, no
 * `sqrt`, no `long` (32-bit on ILP32) anywhere below. Everything is Q16.16 or
 * Q8 with `int64_t` intermediates, and every division truncates toward zero —
 * the same single rounding rule src/text.c documents, because the two units
 * must agree about where a glyph's pixels are.
 *
 *   1. SCALE.  scale_q16 = (em_px << 16) / bake_px
 *      `bake_px` is the atlas' em size (32 for the reference bake). At
 *      em == bake the scale is exactly 65536, i.e. 1:1, and the sampler reads
 *      one texel per pixel with no interpolation weight at all.
 *
 *   2. WHERE.  The run carries the PEN origin on the baseline, as a whole
 *      pixel PLUS a Q8 fraction: pen_q16 = (x << 16) | (frac_x << 8), exactly
 *      (the Q8 fraction is the top half of the 16-bit remainder, and layout
 *      rounds it down, so the reconstructed pen is never more than 1/256 px
 *      away from the exact one). Every offset below is measured from THAT pen
 *      — one coherent translation on both axes, applied to the destination box
 *      and to the per-pixel inverse map alike, so the fraction reaches the
 *      sampler instead of being rounded away at the run boundary. A run with
 *      frac_x == frac_y == 0 gives the pen the pre-fraction sampler used, bit
 *      for bit: that is why the committed goldens did not move.
 *      The ink box is (bear_x_fu, bear_y_fu) for its top-left corner, w_px/h_px
 *      cells at `scale` for its size:
 *        ink_x_q16 = trunc(bear_x_fu * em_px * 65536 / upm)
 *        ink_y_q16 = trunc(bear_y_fu * em_px * 65536 / upm)
 *        ink_w_q16 = w_px * scale_q16
 *        ink_h_q16 = h_px * scale_q16
 *      bear_y_fu is measured DOWN from the baseline, so an ascender's top is
 *      negative and the box lies above the pen. y-down throughout: no flip
 *      anywhere in this file.
 *
 *   3. ROTATE. `lk_bam_sincos` — gyrfalcon's committed BAM16 table — is the
 *      single authority (0 = +x, 16384 = +y, y-down), the same one polar, the
 *      CD face and c_ring walk. Forward: (X cos - Y sin, X sin + Y cos) >> 16.
 *      Angle 0 is short-circuited to cos = 65536, sin = 0: the table's cos(0)
 *      is 65534/65536, and a rotation of nothing must move nothing.
 *
 *   4. BOX. The four ink corners are rotated about the pen origin, the AABB is
 *      taken, floored/ceiled to whole pixels, translated to panel coordinates,
 *      grown by one pixel (a rotated box can contain a pixel whose centre is
 *      outside the AABB of its corners) and clipped to the panel. All of that
 *      arithmetic is `int64_t`: a prior audit found real signed-overflow UB in
 *      a derived-coordinate path in this codebase, and the per-pixel inverse
 *      map multiplies a 2^17-ish coordinate by a 2^16 cosine.
 *
 *   5. SAMPLE. Per destination pixel: inverse-rotate its CENTRE (px + 0.5)
 *      about the pen INCLUDING the Q8 fraction, subtract the ink origin,
 *      reject outside [0, ink_w) x [0, ink_h), map to cell pixels with
 *      tx_q16 = u_q16 * 65536 / scale_q16, then bilinear:
 *      weights (256 - f, f) per axis sum to exactly 256, applied as two 1-D
 *      lerps per channel (top/bottom then vertical), then
 *
 *        m   = median3(r, g, b)        <- corners stay sharp
 *        d   = m - 128 + (bias_q8 >> 8)   <- optical weight (below)
 *        cov = 128 + (d * screen_px_range_q8) / 256, clamped to [0, 255]
 *
 *      where screen_px_range_q8 = pxrange_q8 * em_px / bake_px (Q8 pixels,
 *      4 px -> 1024 at em == bake). The median is what makes a corner sharp:
 *      averaging the three channels instead smooths exactly the corner the
 *      MSDF encoding put there, so it is a DIFFERENT algorithm, not a
 *      simplification, and the golden would move.
 *
 *      OPTICAL WEIGHT (bias_q8). MSDF preserves SHAPE at any scale but not
 *      WEIGHT: below the bake size an edge lands mid-ramp and the same text
 *      reads thinner at em 24 than at em 32 (measured: GLYPH_RUN §9). The bias
 *      is a size-dependent push of the distance toward "inside", from
 *      leafos_core.h:
 *
 *        bias_q8 = (bake_px > em_px)
 *                    ? ((bake_px - em_px) * LK_TEXT_OPTICAL_K_Q8) / bake_px
 *                    : 0;
 *        bias_q8 = min(bias_q8, LK_TEXT_OPTICAL_MAX_Q8);
 *
 *      It is exactly 0 at em >= bake, monotone non-increasing in em, and
 *      bounded — it never dilates a glyph (no geometry moves), it only lifts
 *      coverage along the ramp. A run whose flags carry LK_TEXT_RUN_NO_OPTICAL
 *      is sampled with bias_q8 = 0: the exactness gates pin the field itself.
 *
 *      TRADE-OFF, stated rather than hidden: `d * range` is a LINEAR ramp
 *      across the distance field. The analytic form msdfgen's reference
 *      shader uses is `saturate(0.5 - sd * range * dFdx)`-equivalent, i.e. a
 *      screen-derivative-scaled ramp; the "true" analytic coverage is a
 *      sigmoid and needs `exp`/`sqrt`, which this build excludes. A linear
 *      ramp is off by a fraction of a level in the mid-tones of an edge and
 *      exact at 0 and 255, so a glyph's body and background are right and its
 *      antialiasing is honest-but-cheap. That is the trade, and it is pinned
 *      by text-raster-alpha-ramp.
 *
 *   6. EMIT. One row of coverage at a time (LK_TEXT_ROW_BYTES in lk_core, not
 *      on the wasm stack) into `c_blit_a8`. Pixels the sampler rejects stay 0,
 *      and `cov == 0` is c_blit_a8's source-skip: an uninked pixel is never
 *      even visited, so an empty cell costs no plot and marks nothing dirty.
 *
 * COLOUR: the run's `color` is a palette INDEX (GLYPH_RUN §2.4), resolved
 * against the registry's token row — 0 fg, 1 bg, 2 ac — and turned into a
 * paint with gyrfalcon's `lk_cpaint_solid`. A slot the core does not know
 * paints nothing (a palette index is an index: it must not wrap to a different
 * colour). There is NO colour outside the token row: the radial selection used
 * to be a fixed orange and is now the accent token (2026-10-31), so nothing in
 * the frame is unreachable from the theme any more.
 */
#include "leafos_core.h"

/* The ABI this unit transmits is a fact: a glyph run is 14 B and the glyph
 * record it resolves is 16 B (src/text.c asserts its own copy of the run and
 * the fields it reads). */
_Static_assert(sizeof(lk_glyph_run_t) == 14, "a glyph run is 14 bytes");
_Static_assert(offsetof(lk_glyph_run_t, frac_x) == 12, "run: frac_x");
_Static_assert(offsetof(lk_glyph_run_t, frac_y) == 13, "run: frac_y");
_Static_assert(sizeof(sepia_glyph_t) == 16, "a glyph record is 16 bytes");

/* Gate the run's optical flag against the style bit it mirrors, so the two
 * halves of "disable optical weight" can never drift into two different bits. */
_Static_assert(LK_TEXT_RUN_NO_OPTICAL == LK_TEXT_STYLE_NO_OPTICAL,
               "run flag bit1 mirrors style flag bit1");

#define LK_TX_ONE_Q16 ((int64_t)65536)

/* Palette slots this unit can paint. The row is the registry's tokens, in the
 * order GLYPH_RUN §2.4 names them; anything else draws nothing. */
#define LK_TEXT_PALETTE_SLOTS 3

/* The run array carries an atlas slot, not a codepoint, so the record is found
 * by scanning the metrics table for that slot. 99 records is one pass per run
 * per frame — small next to a glyph's pixel work — and it needs no second
 * ordering to trust (the atlas descriptor's order is the compiler's, not
 * layout's). A miss means "this table has no such glyph": no coverage. */
static const sepia_glyph_t *by_atlas_slot(const sepia_font_t *m,
                                          uint16_t atlas_index) {
  uint32_t i;
  if (m == 0 || m->glyphs == 0)
    return 0;
  for (i = 0; i < m->glyph_count; i++)
    if (m->glyphs[i].atlas_index == atlas_index)
      return &m->glyphs[i];
  return 0;
}

/* floor for a signed 64-bit value divided by 65536 (C division truncates
 * toward zero, which would push a negative AABB edge the wrong way). */
static int64_t floor_q16(int64_t v) {
  int64_t q = v / LK_TX_ONE_Q16;
  if (v < 0 && q * LK_TX_ONE_Q16 != v)
    q -= 1;
  return q;
}

/* ceil, the same way round. */
static int64_t ceil_q16(int64_t v) {
  int64_t q = v / LK_TX_ONE_Q16;
  if (v > 0 && q * LK_TX_ONE_Q16 != v)
    q += 1;
  return q;
}

/* One channel of the 4-texel bilinear sample: two 1-D lerps whose weights
 * (256 - f, f) sum to exactly 256 on each axis. Rounding is +128 >> 8 — an
 * integer rounding, so it is identical on every host and in wasm. */
static int bilinear_u8(int v00, int v10, int v01, int v11, int fx8, int fy8) {
  int top = (v00 * (256 - fx8) + v10 * fx8 + 128) >> 8;
  int bot = (v01 * (256 - fx8) + v11 * fx8 + 128) >> 8;
  return (top * (256 - fy8) + bot * fy8 + 128) >> 8;
}

/* median of three: the MSDF corner rule (see the header comment). */
static int median3(int a, int b, int c) {
  if (a > b) {
    int t = a;
    a = b;
    b = t;
  }
  if (b > c) {
    b = c;
  }
  return a > b ? a : b;
}

/* ── atlas binding ─────────────────────────────────────────────────────── */

int lk_text_bind_atlas(lk_core *c, const uint8_t *rgb, int w, int h) {
  const sepia_font_t *m;
  uint32_t i;
  if (c == 0)
    return 0;
  if (rgb == 0) {
    /* NULL UNBINDS — the same rule as lk_text_bind_metrics, and deliberate:
     * a renderer must be able to give its atlas back without a second verb.
     * The previous binding is dropped, which is a state change, so it is
     * reported as one (1), not as a refusal (0). */
    c->text_atlas = 0;
    c->text_atlas_w = 0;
    c->text_atlas_h = 0;
    return 1;
  }
  if (w <= 0 || h <= 0)
    return 0; /* an extent with no pixels holds no glyph */
  m = c->text_metrics;
  if (m != 0) {
    /* The extent must be able to hold every cell the BOUND table names, and
     * the bake size says what "one em of atlas" is: an extent smaller than the
     * baked em cannot contain any glyph box, so it disagrees with bake_px on
     * its face. Both are refusals, never clamps, and a refusal binds NOTHING
     * (the previous atlas survives — the cover-bind rule). */
    int64_t need_x = 0;
    int64_t need_y = 0;
    if (m->bake_px == 0)
      return 0; /* a table with no bake size cannot be sampled at all */
    if (w < (int)m->bake_px || h < (int)m->bake_px)
      return 0; /* smaller than one baked em: it is not this font's atlas */
    if (m->glyphs != 0) {
      for (i = 0; i < m->glyph_count; i++) {
        int64_t ex = (int64_t)m->glyphs[i].atlas_x + (int64_t)m->glyphs[i].w_px;
        int64_t ey = (int64_t)m->glyphs[i].atlas_y + (int64_t)m->glyphs[i].h_px;
        if (ex > need_x)
          need_x = ex;
        if (ey > need_y)
          need_y = ey;
      }
    }
    if (need_x > (int64_t)w || need_y > (int64_t)h)
      return 0; /* a cell runs off the extent: wrong atlas, not a clip */
  }
  c->text_atlas = rgb;
  c->text_atlas_w = w;
  c->text_atlas_h = h;
  return 1;
}

/* ── the sampler ───────────────────────────────────────────────────────── */

/* Resolve one run's palette slot against the registry tokens. Returns 0 when
 * the slot is not a colour this core has. */
static int palette_paint(const lk_core *c, uint8_t color, lk_cpaint *out) {
  lk_rgba rgba;
  if (c == 0 || color >= LK_TEXT_PALETTE_SLOTS)
    return 0;
  switch (color) {
  case 0:
    rgba.r = c->reg.tokens.fg_r;
    rgba.g = c->reg.tokens.fg_g;
    rgba.b = c->reg.tokens.fg_b;
    rgba.a = c->reg.tokens.fg_a;
    break;
  case 1:
    rgba.r = c->reg.tokens.bg_r;
    rgba.g = c->reg.tokens.bg_g;
    rgba.b = c->reg.tokens.bg_b;
    rgba.a = c->reg.tokens.bg_a;
    break;
  default:
    rgba.r = c->reg.tokens.ac_r;
    rgba.g = c->reg.tokens.ac_g;
    rgba.b = c->reg.tokens.ac_b;
    rgba.a = c->reg.tokens.ac_a;
    break;
  }
  *out = lk_cpaint_solid(rgba);
  return 1;
}

/* Rasterise ONE run. Returns 0 when the run covered nothing, 1 when it drew. */
static int draw_run(lk_core *c, const lk_glyph_run_t *r, lk_cpaint paint) {
  const sepia_font_t *m = c->text_metrics;
  const sepia_glyph_t *g;
  int32_t sin_q16 = 0;
  int32_t cos_q16 = 0;
  int em_px;
  int w_px;
  int h_px;
  int64_t scale_q16;
  int64_t spr_q8;
  int bias_px = 0;
  int64_t pen_x_q16;
  int64_t pen_y_q16;
  int64_t ink_x;
  int64_t ink_y;
  int64_t ink_w;
  int64_t ink_h;
  int64_t bx0, bx1, by0, by1;
  int row_count = 0;

  if (m == 0 || c->text_atlas == 0)
    return 0;
  if (m->upm < LK_TEXT_UPM_MIN || m->upm > LK_TEXT_UPM_MAX || m->bake_px == 0)
    return 0;
  g = by_atlas_slot(m, r->atlas_index);
  if (g == 0)
    return 0; /* this table has no such glyph: nothing to sample */
  if ((g->flags & 1u) == 0u)
    return 0; /* the record says: no ink at all (a space, a blank) */
  w_px = (int)g->w_px;
  h_px = (int)g->h_px;
  if (w_px <= 0 || h_px <= 0)
    return 0;
  if ((int64_t)g->atlas_x + w_px > (int64_t)c->text_atlas_w ||
      (int64_t)g->atlas_y + h_px > (int64_t)c->text_atlas_h)
    return 0; /* a cell the bound extent cannot address: draw nothing */

  /* em_q8 is the authority for size (GLYPH_RUN §2.3): a run can only carry an
   * 8-bit em, so em_px is recovered from it exactly. */
  em_px = (int)(r->em_q8 >> 8);
  if (em_px < 1)
    return 0;

  /* 1. scale. bake_px != 0 (checked above), so this cannot divide by zero. */
  scale_q16 = ((int64_t)em_px << 16) / (int64_t)m->bake_px;
  if (scale_q16 <= 0)
    return 0; /* a scale below one Q16 quantum draws nothing, not a line */
  /* screen_px_range in Q8 pixels: pxrange_q8 * em / bake. */
  spr_q8 = ((int64_t)m->pxrange_q8 * (int64_t)em_px) / (int64_t)m->bake_px;

  /* OPTICAL WEIGHT: a size-dependent push toward "inside" (the header comment
   * derives the form; leafos_core.h owns the two constants). Exactly 0 at
   * em >= bake, so text at or above the bake size is sampled from the field
   * verbatim — which is what the committed goldens are. `>> 8` is the Q8
   * bias's whole-pixel part: the ramp below is in whole distance units. */
  if ((r->flags & LK_TEXT_RUN_NO_OPTICAL) == 0u &&
      (int64_t)m->bake_px > (int64_t)em_px) {
    int64_t bias_q8 = (((int64_t)m->bake_px - (int64_t)em_px) *
                       (int64_t)LK_TEXT_OPTICAL_K_Q8) /
                      (int64_t)m->bake_px;
    if (bias_q8 > (int64_t)LK_TEXT_OPTICAL_MAX_Q8)
      bias_q8 = (int64_t)LK_TEXT_OPTICAL_MAX_Q8;
    bias_px = (int)(bias_q8 >> 8);
  }

  /* THE PEN, whole pixel plus Q8 fraction (see the header, item 2). This is
   * the ONE place the fraction is turned back into a position: every offset
   * below is measured from it, so a run and its fraction cannot disagree. */
  pen_x_q16 = ((int64_t)r->x << 16) + ((int64_t)r->frac_x << 8);
  pen_y_q16 = ((int64_t)r->y << 16) + ((int64_t)r->frac_y << 8);

  /* 2. the ink box, glyph-local, y-down from the pen on the baseline. */
  ink_x = ((int64_t)g->bear_x_fu * (int64_t)em_px * LK_TX_ONE_Q16) /
          (int64_t)m->upm;
  ink_y = ((int64_t)g->bear_y_fu * (int64_t)em_px * LK_TX_ONE_Q16) /
          (int64_t)m->upm;
  ink_w = (int64_t)w_px * scale_q16;
  ink_h = (int64_t)h_px * scale_q16;

  /* 3. rotation: the core's one BAM16 authority, angle 0 exact. */
  if (r->angle_bam16 != 0u) {
    lk_bam_sincos((int)r->angle_bam16, &sin_q16, &cos_q16);
  } else {
    sin_q16 = 0;
    cos_q16 = (int32_t)LK_TX_ONE_Q16;
  }

  /* 4. destination box: rotate the four corners, take the AABB, in 64 bits. */
  {
    int64_t cxs[4];
    int64_t cys[4];
    int64_t minx, maxx, miny, maxy;
    int k;
    cxs[0] = ink_x;
    cys[0] = ink_y;
    cxs[1] = ink_x + ink_w;
    cys[1] = ink_y;
    cxs[2] = ink_x;
    cys[2] = ink_y + ink_h;
    cxs[3] = ink_x + ink_w;
    cys[3] = ink_y + ink_h;
    minx = maxx = 0;
    miny = maxy = 0;
    for (k = 0; k < 4; k++) {
      int64_t rx = (cxs[k] * (int64_t)cos_q16 - cys[k] * (int64_t)sin_q16) /
                   LK_TX_ONE_Q16;
      int64_t ry = (cxs[k] * (int64_t)sin_q16 + cys[k] * (int64_t)cos_q16) /
                   LK_TX_ONE_Q16;
      if (k == 0 || rx < minx)
        minx = rx;
      if (k == 0 || rx > maxx)
        maxx = rx;
      if (k == 0 || ry < miny)
        miny = ry;
      if (k == 0 || ry > maxy)
        maxy = ry;
    }
    bx0 = floor_q16(pen_x_q16 + minx);
    bx1 = ceil_q16(pen_x_q16 + maxx);
    by0 = floor_q16(pen_y_q16 + miny);
    by1 = ceil_q16(pen_y_q16 + maxy);
  }
  /* One pixel of slack on every side: a rotated box can contain a pixel whose
   * centre is inside the box but outside the corners' AABB. The per-pixel test
   * below rejects the rest, and the clip stack rejects the panel's outside. */
  bx0 -= 1;
  by0 -= 1;
  bx1 += 1;
  by1 += 1;
  if (bx0 < 0)
    bx0 = 0;
  if (by0 < 0)
    by0 = 0;
  if (bx1 > (int64_t)LK_COLOR_W)
    bx1 = (int64_t)LK_COLOR_W;
  if (by1 > (int64_t)LK_COLOR_H)
    by1 = (int64_t)LK_COLOR_H;
  if (bx0 >= bx1 || by0 >= by1)
    return 0; /* entirely off-panel: not a draw, and not a clip */
  /* The clip above is what makes the row buffer large enough: a box wider than
   * the panel (a 255 px glyph at the edge) is clipped to 240 columns. This
   * check is the belt to that brace — if the clip were ever removed, a wider
   * row would run off the end of `c->text_row` (a member of lk_core, so the
   * write would land in the core's own state), and refusing is the only
   * honest answer. text-atlas-bind draws exactly that case. */
  if (bx1 - bx0 > (int64_t)LK_TEXT_ROW_BYTES)
    return 0;

  /* 5+6. per row: fill the coverage row, hand it to c_blit_a8. */
  for (int64_t py = by0; py < by1; py++) {
    int n = 0;
    int64_t dy_q16 = (py * LK_TX_ONE_Q16 + 32768) - pen_y_q16;
    for (int64_t px = bx0; px < bx1; px++) {
      uint8_t cov = 0;
      int64_t dx_q16 = (px * LK_TX_ONE_Q16 + 32768) - pen_x_q16;
      /* inverse rotation (the transpose), 64-bit: |dx| <= ~2^24 after the
       * pixel-centre form and |cos| <= 2^16, so the product stays inside
       * int64 with room to spare. */
      int64_t gx_q16 =
          (dx_q16 * (int64_t)cos_q16 + dy_q16 * (int64_t)sin_q16) / LK_TX_ONE_Q16;
      int64_t gy_q16 =
          (-dx_q16 * (int64_t)sin_q16 + dy_q16 * (int64_t)cos_q16) / LK_TX_ONE_Q16;
      int64_t u_q16 = gx_q16 - ink_x;
      int64_t v_q16 = gy_q16 - ink_y;
      if (u_q16 >= 0 && v_q16 >= 0 && u_q16 < ink_w && v_q16 < ink_h) {
        int64_t tx_q16 = u_q16 * LK_TX_ONE_Q16 / scale_q16;
        int64_t ty_q16 = v_q16 * LK_TX_ONE_Q16 / scale_q16;
        /* Q16.16 texel coords -> the integer texel (>>16) and the Q8
         * fraction (bits 8..15). Using >>8 for the index would be reading
         * the Q8 fraction AS the index — every pixel would land on texel
         * 128-ish and the sampler would clamp to the cell's edge. */
        int tx = (int)(tx_q16 >> 16);
        int ty = (int)(ty_q16 >> 16);
        int fx8 = (int)((tx_q16 >> 8) & 255);
        int fy8 = (int)((ty_q16 >> 8) & 255);
        int tx1;
        int ty1;
        const uint8_t *row_a;
        const uint8_t *row_b;
        int m0, m1, m2, median, d, cv;
        if (tx > w_px - 1)
          tx = w_px - 1;
        if (ty > h_px - 1)
          ty = h_px - 1;
        tx1 = tx + 1 < w_px ? tx + 1 : tx;
        ty1 = ty + 1 < h_px ? ty + 1 : ty;
        row_a = c->text_atlas +
                (((size_t)g->atlas_y + (size_t)ty) * (size_t)c->text_atlas_w *
                     3u +
                 ((size_t)g->atlas_x + (size_t)tx) * 3u);
        row_b = c->text_atlas +
                (((size_t)g->atlas_y + (size_t)ty1) * (size_t)c->text_atlas_w *
                     3u +
                 ((size_t)g->atlas_x + (size_t)tx) * 3u);
        /* three channels, each bilinear over the same four texels; a stride-3
         * sub-pixel read is the neighbouring texels' bytes. */
        {
          const uint8_t *ta = row_a;
          const uint8_t *tb = row_b;
          const uint8_t *ta1 = row_a + (size_t)(tx1 - tx) * 3u;
          const uint8_t *tb1 = row_b + (size_t)(tx1 - tx) * 3u;
          int ch;
          int med[3];
          for (ch = 0; ch < 3; ch++)
            med[ch] = bilinear_u8(ta[ch], ta1[ch], tb[ch], tb1[ch], fx8, fy8);
          m0 = med[0];
          m1 = med[1];
          m2 = med[2];
        }
        median = median3(m0, m1, m2);
        d = median - 128 + bias_px;
        cv = (int)(128 + ((int64_t)d * spr_q8) / 256);
        if (cv < 0)
          cv = 0;
        else if (cv > 255)
          cv = 255;
        cov = (uint8_t)cv;
      }
      c->text_row[n] = cov;
      n += 1;
    }
    if (n > 0) {
      c_blit_a8(&c->cc, (int)bx0, (int)py, n, 1, c->text_row, n, paint);
      row_count += 1;
    }
  }
  return row_count > 0 ? 1 : 0;
}

int lk_text_draw(lk_core *c, int x, int y, const char *s, int len, int em_px,
                 uint16_t angle_bam16, uint8_t color) {
  return lk_text_draw_styled(c, x, y, s, len, em_px, angle_bam16, color, 0);
}

int lk_text_draw_styled(lk_core *c, int x, int y, const char *s, int len,
                        int em_px, uint16_t angle_bam16, uint8_t color,
                        const lk_text_style_t *st) {
  lk_cpaint paint;
  int runs;
  int drawn = 0;
  int i;
  if (c == 0)
    return 0;
  /* Refuse BEFORE laying out: a draw with no atlas or no metrics must not move
   * the run array (or the generation) and must write no byte. That is the
   * "unbound draws nothing" rule, and it is why it is checked here rather than
   * deep in draw_run. */
  if (c->text_atlas == 0 || c->text_metrics == 0)
    return 0;
  if (palette_paint(c, color, &paint) == 0)
    return 0; /* a palette slot this core cannot paint: nothing is drawn */
  runs = lk_text_layout_styled(c, s, len, x, y, em_px, angle_bam16, color, st);
  if (runs <= 0)
    return 0;
  for (i = 0; i < runs; i++) {
    const lk_glyph_run_t *r = &c->text_runs[i];
    if (draw_run(c, r, paint))
      drawn += 1;
  }
  return drawn;
}
