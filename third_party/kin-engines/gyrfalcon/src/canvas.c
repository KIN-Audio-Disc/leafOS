/* canvas.c — the leafos-gfx canvas: the single pixel writer, dirty-line
 * bookkeeping and clip stack. LEAFOS §2 (boundary), §3 D3 (no malloc) and §5
 * (`dirty_lines`/`panel_bytes`). The caller owns the framebuffer; this file
 * allocates nothing and never touches `fb` outside gfx_plot/gfx_clear. */
#include "leafos_gfx_internal.h"

#define GFX_DIRTY_WORDS (GFX_MAX_LINES / 32)

/* Shared clip test (leafos_gfx.h); c_plot/c_clear in color.c call it too. */
int gfxi_clip_test(int x, int y, int w, int h, const lk_rect *clip,
                   int clip_depth) {
  if (x < 0 || y < 0 || x >= w || y >= h)
    return 0;
  if (clip_depth > 0) {
    const lk_rect *r = &clip[clip_depth - 1];
    if (x < r->x || y < r->y || x >= r->x + r->w || y >= r->y + r->h)
      return 0;
  }
  return 1;
}

void gfx_op_begin(lk_canvas *c) { c->gfx_ops++; }

void gfx_plot(lk_canvas *c, int x, int y, int on) {
  if (!gfxi_clip_test(x, y, c->w, c->h, c->clip, c->clip_depth))
    return;

  uint8_t *p = c->fb + (size_t)y * (size_t)c->stride + (size_t)(x >> 3);
  uint8_t mask = gfx_bit_mask(x);
  if (on) {
    *p = (uint8_t)(*p | mask);
  } else {
    *p = (uint8_t)(*p & (uint8_t)~mask);
  }

  /* line dirty bit (KIN_SPEC §3: dirty granularity is a line) */
  if (y < GFX_MAX_LINES) {
    uint32_t bit = 1u << ((unsigned)y & 31u);
    uint32_t *word = &c->dirty_lines[(unsigned)y >> 5];
    if ((*word & bit) == 0u) {
      *word |= bit;
      c->dirty_line_count++;
    }
  }

  /* union bbox; w == 0 marks it still empty */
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

void gfx_init(lk_canvas *c, uint8_t *fb, int w, int h) {
  if (c == NULL)
    return;
  /* Defensive clamp (header contract): negatives collapse to an empty
   * canvas; h above GFX_MAX_LINES clamps so the dirty-line mask always
   * covers the canvas. The 128x128 golden path is untouched. */
  if (w < 0)
    w = 0;
  if (h < 0)
    h = 0;
  if (h > GFX_MAX_LINES)
    h = GFX_MAX_LINES;
  c->w = w;
  c->h = h;
  c->stride = (int)(((long)w + 7L) / 8L);
  c->fb = fb;
  for (int i = 0; i < GFX_DIRTY_WORDS; i++)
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

void gfx_clear(lk_canvas *c, lk_paint p) {
  if (c == NULL)
    return;
  gfx_op_begin(c);
  for (int y = 0; y < c->h; y++) {
    for (int x = 0; x < c->w; x++)
      gfx_plot(c, x, y, gfx_paint_bit(p, x, y));
  }
}

/* Begin a new frame: clear the dirty mask/rect and the per-frame cost
 * counters (LEAFOS §5). The framebuffer is untouched. */
void gfx_dirty_reset(lk_canvas *c) {
  for (int i = 0; i < GFX_DIRTY_WORDS; i++)
    c->dirty_lines[i] = 0u;
  c->dirty_line_count = 0;
  c->dirty_rect.x = 0;
  c->dirty_rect.y = 0;
  c->dirty_rect.w = 0;
  c->dirty_rect.h = 0;
  c->gfx_ops = 0;
  c->touched_pixels = 0;
}

gfx_stats gfxi_dirty_stats(const uint32_t *dirty, int words, int stride,
                           int gfx_ops, int touched_pixels) {
  gfx_stats s;
  int lines = 0;
  for (int i = 0; i < words; i++) {
    uint32_t v = dirty[i];
    while (v != 0u) {
      lines += (int)(v & 1u);
      v >>= 1;
    }
  }
  s.dirty_lines = lines;
  s.panel_bytes = lines * stride;
  s.gfx_ops = gfx_ops;
  s.touched_pixels = touched_pixels;
  return s;
}

gfx_stats gfx_stats_get(const lk_canvas *c) {
  return gfxi_dirty_stats(c->dirty_lines, GFX_DIRTY_WORDS, c->stride,
                          c->gfx_ops, c->touched_pixels);
}

/* NOT shared with c_clip_push/c_clip_pop (color.c): the colour twins no-op on
 * NULL while this pair dereferences unconditionally — a behaviour difference.
 */
void gfx_clip_push(lk_canvas *c, lk_rect r) {
  int bx = 0, by = 0, bw = c->w, bh = c->h;
  if (c->clip_depth > 0) {
    const lk_rect *t = &c->clip[c->clip_depth - 1];
    bx = t->x;
    by = t->y;
    bw = t->w;
    bh = t->h;
  }
  int rx1 = r.x + r.w, bx1 = bx + bw;
  int ry1 = r.y + r.h, by1 = by + bh;
  int x0 = r.x > bx ? r.x : bx;
  int y0 = r.y > by ? r.y : by;
  int x1 = rx1 < bx1 ? rx1 : bx1;
  int y1 = ry1 < by1 ? ry1 : by1;
  if (x1 < x0)
    x1 = x0;
  if (y1 < y0)
    y1 = y0;
  lk_rect out = {x0, y0, x1 - x0, y1 - y0};
  if (c->clip_depth < GFX_CLIP_MAX) {
    c->clip[c->clip_depth] = out;
    c->clip_depth++;
  } else {
    /* stack full: replace the innermost rect rather than overflow */
    c->clip[GFX_CLIP_MAX - 1] = out;
  }
}

void gfx_clip_pop(lk_canvas *c) {
  if (c->clip_depth > 0)
    c->clip_depth--;
}
