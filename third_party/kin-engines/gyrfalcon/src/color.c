/* color.c — the S1b V1 colour rasteriser (LEAFOS S1b / KIN_SPEC O14).
 *
 * Composite-then-quantise: every draw entry point resolves its `lk_cpaint`
 * per pixel and composites integer source-over into the RGB888 working
 * buffer via the single work writer `c_plot`; `c_quantize_frame` is the
 * ONLY writer of the RGB222 `fb`. The mono S1 path (canvas.c/paint.c) is
 * untouched — this file never calls gfx_plot and never widens `lk_paint`.
 *
 * Per-pixel gate in `c_plot`: canvas-box clip, pushed clip rect, round
 * aperture reject (`lk_color_visible`), then composite + dirty-line bit +
 * dirty-rect union + touched_pixels. Line-only flushing (O13b region
 * addressing is OPEN): only `dirty_lines` feeds the cost model.
 *
 * Integer only, allocation free, deterministic (D2/D3/D5). Reuses the
 * committed Bayer matrix and the hand-authored 6x8 font via the internal
 * header. Glyph layout mirrors text.c: column-major bytes, bit
 * (byte >> row) & 1 is the pixel at that row, row 0 = top. */
#include "leafos_gfx_color.h"

#include "leafos_gfx_internal.h"

#define C_DIRTY_WORDS LK_COLOR_DIRTY_WORDS
/* Colour-path defensive ceilings. Deliberately SMALLER than the mono path's
 * GFX_DISC_MAX_R / GFX_RECT_MAX_SIDE (both 4096, disc.c / rect.c): the colour
 * rasteriser pays the round-aperture test and paint resolution per pixel, so
 * a tighter bound caps the O(r^2)/O(w*h) work sooner. The two ceilings are
 * NOT unified — the values are shipped behaviour, and changing either moves
 * the point at which an out-of-range draw stops no-opping. */
#define C_DISC_MAX_R 512
#define C_RECT_MAX_SIDE 1024

int lk_color_visible(int x, int y) {
  long dx = (long)x - (long)LK_COLOR_CX;
  long dy = (long)y - (long)LK_COLOR_CY;
  return dx * dx + dy * dy <= (long)LK_COLOR_R2;
}

uint8_t lk_rgb222_pack(uint8_t r, uint8_t g, uint8_t b) {
  uint32_t qr = r > 3u ? 3u : (uint32_t)r;
  uint32_t qg = g > 3u ? 3u : (uint32_t)g;
  uint32_t qb = b > 3u ? 3u : (uint32_t)b;
  return (uint8_t)((qr << 4) | (qg << 2) | qb);
}

lk_rgba lk_rgba_from222(uint8_t v222, uint8_t alpha) {
  lk_rgba o;
  o.r = (uint8_t)(((uint32_t)(v222 >> 4) & 3u) * 85u);
  o.g = (uint8_t)(((uint32_t)(v222 >> 2) & 3u) * 85u);
  o.b = (uint8_t)(((uint32_t)v222 & 3u) * 85u);
  o.a = alpha;
  return o;
}

lk_cpaint lk_cpaint_solid(lk_rgba fg) {
  lk_cpaint p;
  p.kind = LK_CSOLID;
  p.axis = 0;
  p.bpp = 0;
  p.trans_on = 0;
  p.solid = fg;
  p.lo = fg;
  p.hi = fg;
  p.pal = 0;
  p.trans_idx = 0;
  p._pad = 0;
  return p;
}

lk_cpaint lk_cpaint_gradient(lk_rgba lo, lk_rgba hi, int axis) {
  lk_cpaint p;
  p.kind = LK_CGRADIENT;
  p.axis = axis == 0 ? 0u : 1u;
  p.bpp = 0;
  p.trans_on = 0;
  p.solid = lo;
  p.lo = lo;
  p.hi = hi;
  p.pal = 0;
  p.trans_idx = 0;
  p._pad = 0;
  return p;
}

lk_cpaint lk_cpaint_texel(const lk_rgba *pal, int bpp, int trans_on,
                          uint8_t trans_idx) {
  lk_cpaint p;
  p.kind = LK_CTEXEL;
  p.axis = 0;
  p.bpp = (uint8_t)bpp;
  p.trans_on = trans_on != 0 ? 1u : 0u;
  p.solid.r = 0;
  p.solid.g = 0;
  p.solid.b = 0;
  p.solid.a = 0;
  p.lo = p.solid;
  p.hi = p.solid;
  p.pal = pal;
  p.trans_idx = trans_idx;
  p._pad = 0;
  return p;
}

/* Gradient channel interpolation across the full 240 span:
 * t = (pos*255)/239, ch = lo + (hi-lo)*t/255. Long intermediates keep the
 * (hi-lo)*t product (max 255*255) exact; t itself truncates, which is fine
 * because it is deterministic. */
static uint8_t c_grad_ch(uint8_t lo, uint8_t hi, int pos) {
  long t = ((long)pos * 255L) / 239L;
  long d = (long)hi - (long)lo;
  return (uint8_t)((long)lo + (d * t) / 255L);
}

lk_rgba c_paint_at(lk_cpaint p, int x, int y) {
  lk_rgba o;
  switch (p.kind) {
  case LK_CSOLID:
    return p.solid;
  case LK_CGRADIENT: {
    int pos = p.axis == 0u ? x : y;
    if (pos < 0)
      pos = 0;
    if (pos > 239)
      pos = 239;
    o.r = c_grad_ch(p.lo.r, p.hi.r, pos);
    o.g = c_grad_ch(p.lo.g, p.hi.g, pos);
    o.b = c_grad_ch(p.lo.b, p.hi.b, pos);
    o.a = c_grad_ch(p.lo.a, p.hi.a, pos);
    return o;
  }
  default:
    /* TEXEL resolves only through c_blit; anywhere else it is see-through. */
    o.r = 0;
    o.g = 0;
    o.b = 0;
    o.a = 0;
    return o;
  }
}

/* BAM16 sincos walks the single shared table gfx_bam_sin_q15 (defined in
 * ring.c, declared in leafos_gfx.h); the mono arc and this helper therefore
 * cannot drift. Indexing contract: idx = (ang>>8)&0xFF, cos = sin(idx+64). */
void lk_bam_sincos(int ang_bam, int32_t *sin_q16, int32_t *cos_q16) {
  int norm = ((ang_bam % LK_TURN) + LK_TURN) % LK_TURN;
  int idx = (norm >> 8) & 0xFF;
  if (sin_q16 != 0)
    *sin_q16 = (int32_t)gfx_bam_sin_q15[idx] * 2;
  if (cos_q16 != 0)
    *cos_q16 = (int32_t)gfx_bam_sin_q15[(idx + 64) & 0xFF] * 2;
}

static void c_op_begin(lk_ccanvas *c) { c->gfx_ops++; }

/* Integer source-over of `s` onto the working pixel at (x, y):
 * out = (s*sa + d*(255-sa) + 127)/255 per channel. sa == 0 leaves the
 * buffer untouched (but the pixel still counts as touched: the caller
 * accepted it). */
static void c_composite(uint8_t *work, lk_rgba s) {
  uint32_t sa = s.a;
  if (sa == 0u)
    return;
  if (sa >= 255u) {
    work[0] = s.r;
    work[1] = s.g;
    work[2] = s.b;
    return;
  }
  uint32_t inv = 255u - sa;
  work[0] =
      (uint8_t)(((uint32_t)s.r * sa + (uint32_t)work[0] * inv + 127u) / 255u);
  work[1] =
      (uint8_t)(((uint32_t)s.g * sa + (uint32_t)work[1] * inv + 127u) / 255u);
  work[2] =
      (uint8_t)(((uint32_t)s.b * sa + (uint32_t)work[2] * inv + 127u) / 255u);
}

/* The single work writer (mirrors gfx_plot's bookkeeping): clip, aperture,
 * composite, dirty-line bit, dirty-rect union, touched_pixels. */
static void c_plot(lk_ccanvas *c, int x, int y, lk_rgba s) {
  if (!gfxi_clip_test(x, y, c->w, c->h, c->clip, c->clip_depth))
    return;
  if (!lk_color_visible(x, y))
    return;

  c_composite(c->work + ((size_t)y * (size_t)c->stride + (size_t)x) * 3u, s);

  if (y < LK_COLOR_DIRTY_WORDS * 32) {
    uint32_t bit = 1u << ((unsigned)y & 31u);
    uint32_t *word = &c->dirty_lines[(unsigned)y >> 5];
    if ((*word & bit) == 0u) {
      *word |= bit;
      c->dirty_line_count++;
    }
  }

  if (c->dirty_rect.w == 0) {
    c->dirty_rect.x = x;
    c->dirty_rect.y = y;
    c->dirty_rect.w = 1;
    c->dirty_rect.h = 1;
  } else {
    int x0 = c->dirty_rect.x;
    int y0 = c->dirty_rect.y;
    int x1 = x0 + c->dirty_rect.w;
    int y1 = y0 + c->dirty_rect.h;
    if (x < x0)
      x0 = x;
    if (y < y0)
      y0 = y;
    if (x + 1 > x1)
      x1 = x + 1;
    if (y + 1 > y1)
      y1 = y + 1;
    c->dirty_rect.x = x0;
    c->dirty_rect.y = y0;
    c->dirty_rect.w = x1 - x0;
    c->dirty_rect.h = y1 - y0;
  }

  c->touched_pixels++;
}

void c_init(lk_ccanvas *c, uint8_t *work, uint8_t *fb, int w, int h) {
  if (c == 0)
    return;
  if (w < 0)
    w = 0;
  if (h < 0)
    h = 0;
  if (h > LK_COLOR_DIRTY_WORDS * 32)
    h = LK_COLOR_DIRTY_WORDS * 32;
  c->w = w;
  c->h = h;
  c->stride = w;
  c->work = work;
  c->fb = fb;
  for (int i = 0; i < C_DIRTY_WORDS; i++)
    c->dirty_lines[i] = 0u;
  c->dirty_line_count = 0;
  c->dirty_rect.x = 0;
  c->dirty_rect.y = 0;
  c->dirty_rect.w = 0;
  c->dirty_rect.h = 0;
  c->clip_depth = 0;
  c->gfx_ops = 0;
  c->touched_pixels = 0;
}

void c_clear(lk_ccanvas *c, lk_rgba col) {
  if (c == 0)
    return;
  c_op_begin(c);
  /* Opaque fill: alpha is ignored (the working buffer has no alpha plane).
   * Aperture-outside pixels are left untouched so a cleared frame still
   * shows the round panel shape after quantise. */
  for (int y = 0; y < c->h; y++) {
    for (int x = 0; x < c->w; x++) {
      if (!gfxi_clip_test(x, y, c->w, c->h, c->clip, c->clip_depth))
        continue;
      if (!lk_color_visible(x, y))
        continue;
      uint8_t *px = c->work + ((size_t)y * (size_t)c->stride + (size_t)x) * 3u;
      px[0] = col.r;
      px[1] = col.g;
      px[2] = col.b;
      if (y < LK_COLOR_DIRTY_WORDS * 32) {
        uint32_t bit = 1u << ((unsigned)y & 31u);
        uint32_t *word = &c->dirty_lines[(unsigned)y >> 5];
        if ((*word & bit) == 0u) {
          *word |= bit;
          c->dirty_line_count++;
        }
      }
      c->touched_pixels++;
    }
  }
  if (c->touched_pixels > 0) {
    c->dirty_rect.x = 0;
    c->dirty_rect.y = 0;
    c->dirty_rect.w = c->w;
    c->dirty_rect.h = c->h;
  }
}

void c_dirty_reset(lk_ccanvas *c) {
  if (c == 0)
    return;
  for (int i = 0; i < C_DIRTY_WORDS; i++)
    c->dirty_lines[i] = 0u;
  c->dirty_line_count = 0;
  c->dirty_rect.x = 0;
  c->dirty_rect.y = 0;
  c->dirty_rect.w = 0;
  c->dirty_rect.h = 0;
  c->gfx_ops = 0;
  c->touched_pixels = 0;
}

gfx_stats c_stats_get(const lk_ccanvas *c) {
  return gfxi_dirty_stats(c->dirty_lines, C_DIRTY_WORDS, c->stride, c->gfx_ops,
                          c->touched_pixels);
}

/* NOT shared with gfx_clip_push/gfx_clip_pop (canvas.c): these NULL-guard and
 * the mono twins do not — the difference is shipped behaviour, keep it. */
void c_clip_push(lk_ccanvas *c, lk_rect r) {
  int bx = 0, by = 0, bw, bh;
  int rx1, bx1, ry1, by1, x0, y0, x1, y1;
  lk_rect out;
  if (c == 0)
    return;
  bw = c->w;
  bh = c->h;
  if (c->clip_depth > 0) {
    const lk_rect *t = &c->clip[c->clip_depth - 1];
    bx = t->x;
    by = t->y;
    bw = t->w;
    bh = t->h;
  }
  rx1 = r.x + r.w;
  bx1 = bx + bw;
  ry1 = r.y + r.h;
  by1 = by + bh;
  x0 = r.x > bx ? r.x : bx;
  y0 = r.y > by ? r.y : by;
  x1 = rx1 < bx1 ? rx1 : bx1;
  y1 = ry1 < by1 ? ry1 : by1;
  if (x1 < x0)
    x1 = x0;
  if (y1 < y0)
    y1 = y0;
  out.x = x0;
  out.y = y0;
  out.w = x1 - x0;
  out.h = y1 - y0;
  if (c->clip_depth < LK_COLOR_CLIP_MAX) {
    c->clip[c->clip_depth] = out;
    c->clip_depth++;
  } else {
    c->clip[LK_COLOR_CLIP_MAX - 1] = out;
  }
}

void c_clip_pop(lk_ccanvas *c) {
  if (c == 0)
    return;
  if (c->clip_depth > 0)
    c->clip_depth--;
}

void c_rect(lk_ccanvas *c, int x, int y, int w, int h, lk_cpaint p) {
  if (c == 0)
    return;
  c_op_begin(c);
  if (w <= 0 || h <= 0 || w > C_RECT_MAX_SIDE || h > C_RECT_MAX_SIDE)
    return;
  /* TEXEL resolves only through c_blit. */
  if (p.kind == LK_CTEXEL)
    return;
  {
    long x1 = (long)x + (long)w;
    long y1 = (long)y + (long)h;
    for (long yy = y; yy < y1; yy++) {
      for (long xx = x; xx < x1; xx++)
        c_plot(c, (int)xx, (int)yy, c_paint_at(p, (int)xx, (int)yy));
    }
  }
}

/* NOT shared with gfx_disc (disc.c): the 512 ceiling, the c_plot/c_paint_at
 * per-pixel action and the TEXEL skip all diverge — see disc.c's twin note. */
void c_disc(lk_ccanvas *c, int cx, int cy, int r, lk_cpaint p) {
  if (c == 0)
    return;
  c_op_begin(c);
  if (r < 0 || r > C_DISC_MAX_R)
    return;
  /* TEXEL resolves only through c_blit. */
  if (p.kind == LK_CTEXEL)
    return;
  for (int dy = -r; dy <= r; dy++) {
    int rem = r * r - dy * dy;
    int dx = 0;
    while ((dx + 1) * (dx + 1) <= rem)
      dx++;
    int yy = cy + dy;
    for (int x = cx - dx; x <= cx + dx; x++)
      c_plot(c, x, yy, c_paint_at(p, x, yy));
  }
}

void c_text(lk_ccanvas *c, int x, int y, lk_font_id f, const char *s,
            lk_rgba fg, lk_rgba bg, int opaque) {
  int cx;
  if (c == 0)
    return;
  c_op_begin(c);
  if (s == 0)
    return;
  if (f != LK_FONT_6X8)
    return;
  cx = x;
  for (; *s != '\0'; s++) {
    unsigned int ch = (unsigned char)*s;
    const uint8_t *g;
    if (ch < 32u || ch > 127u)
      ch = 63u; /* '?' */
    g = font_6x8[ch - 32u];
    for (int col = 0; col < 6; col++) {
      uint8_t bits = g[col];
      for (int row = 0; row < 8; row++) {
        int px = cx + col, py = y + row;
        if (((bits >> (unsigned)row) & 1u) != 0u)
          c_plot(c, px, py, fg);
        else if (opaque != 0)
          c_plot(c, px, py, bg);
      }
    }
    cx += 6;
  }
}

void c_blit(lk_ccanvas *c, int x, int y, int w, int h, const uint8_t *bits,
            lk_cpaint p) {
  int entries;
  int src_stride;
  if (c == 0)
    return;
  c_op_begin(c);
  if (p.kind != LK_CTEXEL || bits == 0 || p.pal == 0)
    return;
  if (p.bpp != 1u && p.bpp != 2u && p.bpp != 4u)
    return;
  if (w <= 0 || h <= 0)
    return;
  entries = 1 << p.bpp;
  src_stride = (w * (int)p.bpp + 7) / 8;
  for (int yy = 0; yy < h; yy++) {
    for (int xx = 0; xx < w; xx++) {
      /* Pixel index for 1/2/4-bpp MSB-first packing. */
      int bitpos = xx * (int)p.bpp;
      int idx;
      uint8_t byte =
          bits[(size_t)yy * (size_t)src_stride + (size_t)(bitpos >> 3)];
      int shift = 8 - (bitpos & 7) - (int)p.bpp;
      idx = ((int)byte >> shift) & (entries - 1);
      if (p.trans_on != 0u && idx == (int)p.trans_idx)
        continue;
      c_plot(c, x + xx, y + yy, p.pal[idx]);
    }
  }
}

void c_quantize_frame(lk_ccanvas *c, int dither) {
  int dz;
  if (c == 0)
    return;
  dz = dither != 0 ? 1 : 0;
  for (int y = 0; y < c->h; y++) {
    for (int x = 0; x < c->w; x++) {
      const uint8_t *px =
          c->work + ((size_t)y * (size_t)c->stride + (size_t)x) * 3u;
      c->fb[(size_t)y * (size_t)c->stride + (size_t)x] =
          lk_color_quant_px(px[0], px[1], px[2], x, y, dz);
    }
  }
}
