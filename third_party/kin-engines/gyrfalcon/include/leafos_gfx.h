/* leafos_gfx.h — Gyrfalcon: the leafos-gfx 1-bit rasteriser public API.
 *
 * Contract: docs/LEAFOS.md §2 (the `leafos-gfx` boundary), §3 (D2 no-float,
 * D3 no-malloc, D5 byte-identical framebuffers), §5 (the `dirty_lines` cost
 * field); docs/KIN_SPEC.md §3 (line-delta panel frame model) and §8 (the
 * RGBA/alpha -> 1-bit `lk_paint` translation).
 *
 * Freestanding, integer-only, allocation-free. The canvas owns no memory:
 * the caller supplies a `stride*h`-byte 1-bpp framebuffer. `lk_paint` is the
 * only style vocabulary (LEAFOS §2). `a0`/`a1` are BAM16 (binary angle,
 * LK_TURN per full turn).
 *
 * PANEL TARGET — the `lk_paint` vocabulary (ON/OFF/PATTERN/DITHER) is
 * 1-BIT-SPECIFIC. This slice targets the Sharp LS013B7DH03 (128x128 1-bit mono,
 * serial SPI with a per-line address protocol): its `dirty_lines` + 16 B/line
 * model is exactly why gfx_stats reports `dirty_lines`/`panel_bytes`.
 *
 * V1 IS THE OTHER PANEL (owner decision, 2026-10-06): the Sharp LS012B7DD06,
 * 240x240 64-COLOUR (RGB 2-2-2) round panel on a 6-bit PARALLEL bus
 * (GSP/GCK/BSP/BCK) with no SPI and no per-line address protocol — see
 * docs/KIN_SPEC.md §3b. So this API does NOT drive V1 as-is: the colour target
 * needs a paint model carrying an RGB222 value AND a different frame transfer
 * (the parallel bus has no dirty-line protocol). This 1-bit path is the
 * LOW-POWER/MONO TIER, and it owns the 1-bpp primitives (text, bitmaps, erase
 * masks) that the colour path will need too. Only w/h/stride are generic; the
 * paint model is 1-bit by design, and these golden frames are the regression
 * net for the colour format that follows.
 */
#ifndef LEAFOS_GFX_H
#define LEAFOS_GFX_H

#include <stddef.h>
#include <stdint.h>

/* 256 lines => 128-line KIN panel fits with room to spare (KIN_SPEC §3). */
#define GFX_CLIP_MAX 8
#define GFX_MAX_LINES 256
#define LK_TURN 65536

typedef struct {
  int x, y, w, h;
} lk_rect;

typedef enum { LK_ON, LK_OFF, LK_PATTERN, LK_DITHER } lk_paint_kind;

typedef struct {
  uint8_t kind; /* lk_paint_kind; unknown values render OFF (0) */
  /* LK_DITHER density 0..16 (Bayer 4x4 threshold: bit = m[y][x] < level).
   * Values >16 clamp to 16 at use (saturate fully ON); ignored otherwise. */
  uint8_t level;
} lk_paint;

typedef enum { LK_FONT_6X8 = 0 } lk_font_id;

typedef struct {
  int w, h, stride; /* stride = (w + 7) / 8 */
  uint8_t *fb;      /* CALLER-owned, stride*h bytes — never malloc'd */
  uint32_t dirty_lines[GFX_MAX_LINES / 32]; /* 1 bit / line */
  int dirty_line_count; /* maintained incrementally (cost) */
  lk_rect dirty_rect;   /* union bbox; w == 0 => empty */
  lk_rect clip[GFX_CLIP_MAX];
  int clip_depth;
  int gfx_ops;        /* public draw calls this frame */
  int touched_pixels; /* pixels written this frame */
} lk_canvas;

typedef struct {
  int dirty_lines, panel_bytes, gfx_ops, touched_pixels;
} gfx_stats;

/* gfx_init sets the canvas fields and zeroes the dirty mask/rect — it NEVER
 * touches the caller's `fb` (LEAFOS §5: gfx_init must not clear the panel).
 * Defensive bounds (no-op for every realistic canvas): NULL `c` is a no-op;
 * `w < 0` clamps to 0; `h` clamps to [0, GFX_MAX_LINES] so the line-dirty
 * mask (one bit per line) always covers the canvas — tall canvases are
 * clamped, never silently under-reported by gfx_plot's `y < GFX_MAX_LINES`
 * guard. `fb` may be NULL only when the clamped canvas is empty. */
void gfx_init(lk_canvas *c, uint8_t *fb, int w, int h);
/* NULL-canvas contract (2026-10-09): every draw entry point below no-ops on
 * NULL `c` (same convention as gfx_init). Coordinate precondition: endpoint
 * differences must not overflow `int` (gfx_line's `x1 - x0` / `y1 - y0` wrap
 * on extremes, and gfxi_abs(INT_MIN) is UB) — callers keep geometry within
 * range; only gfx_plot's clipping is guaranteed. */
void gfx_clear(lk_canvas *c, lk_paint p);
void gfx_dirty_reset(lk_canvas *c);
gfx_stats gfx_stats_get(const lk_canvas *c);

void gfx_disc(lk_canvas *c, int cx, int cy, int r, lk_paint p);
/* Arc sweep is `span = (a1 - a0) mod LK_TURN` BAM16 units from `a0`.
 * `span == 0` (i.e. `a0 == a1`) draws ONLY the single endpoint column —
 * `thickness` pixels at angle `a0` — NOT a full circle. There is no
 * full-circle encoding; sweep up to LK_TURN - 1. */
void gfx_ring(lk_canvas *c, int cx, int cy, int r, int thickness, int a0,
              int a1, lk_paint p);
void gfx_rect(lk_canvas *c, int x, int y, int w, int h, lk_paint p);
void gfx_rect_outline(lk_canvas *c, int x, int y, int w, int h, int t,
                      lk_paint p);
void gfx_line(lk_canvas *c, int x0, int y0, int x1, int y1, lk_paint p);
/* Single-line printable ASCII 32..127: no wrapping, no newline handling —
 * `\n` and any other control/out-of-range byte maps to `'?'` (63). */
void gfx_text(lk_canvas *c, int x, int y, lk_font_id f, const char *s,
              lk_paint p);
void gfx_bitmap_1bpp(lk_canvas *c, int x, int y, int w, int h,
                     const uint8_t *bits, lk_paint p);

void gfx_clip_push(lk_canvas *c, lk_rect r);
void gfx_clip_pop(lk_canvas *c);

/* Deterministic paint resolution + the frame hash (D4/D5). */
uint8_t gfx_paint_bit(lk_paint p, int x, int y);
uint64_t gfx_hash_frame(const uint8_t *fb, size_t nbytes);

/* --- Internal sharing (ring.c/canvas.c / colour color.c) -----------------
 * Declared here, not in the private header, because leafos_gfx.h is the one
 * header both rasteriser translation units already include. NOT part of the
 * public draw API: nothing outside packages/gyrfalcon may call these. */

/* Shared BAM16 sine table: sin(2*pi*i/256) * 32767, rounded; i = 64 is +1.
 * Walked by gfx_ring (ring.c) and lk_bam_sincos (color.c) so the mono and
 * colour paths cannot drift. Index (ang>>8)&0xFF; cos = sin(idx+64). */
extern const int16_t gfx_bam_sin_q15[256];

/* Shared canvas bookkeeping (definitions in canvas.c): both rasterisers call
 * the one body, and the caller passes its own fields, so the mono and colour
 * canvas layouts need not match. Each was TU-static before the 2026-10-20
 * merge; the pixel writers (gfx_plot vs c_plot) deliberately stay split. */
int gfxi_clip_test(int x, int y, int w, int h, const lk_rect *clip,
                   int clip_depth);
gfx_stats gfxi_dirty_stats(const uint32_t *dirty, int words, int stride,
                           int gfx_ops, int touched_pixels);

#endif /* LEAFOS_GFX_H */
