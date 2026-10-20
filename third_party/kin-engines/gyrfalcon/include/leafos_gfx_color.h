/* leafos_gfx_color.h — Gyrfalcon V1 colour path (S1b / KIN_SPEC O14).
 *
 * Contract: docs/LEAFOS.md slice S1b, docs/KIN_SPEC.md §3b (the LS012B7DD06
 * 240x240 64-colour round panel, RGB 2-2-2 on a 6-bit parallel bus) + §8
 * (the V1-colour column: working colour buffer, then quantise to RGB222 at
 * the final stage, ordered dither) + §9 O14.
 *
 * Composite-then-quantise split: every draw entry point composites integer
 * source-over into the caller-owned RGB888 working buffer; the single frame
 * writer `c_quantize_frame` converts work -> RGB222 (Bayer ordered dither,
 * exact levels snap). Nothing else writes `fb`. `lk_paint` (the 1-bit mono
 * vocabulary) is untouched — this header adds the separate `lk_cpaint`
 * vocabulary (SOLID/TEXEL/GRADIENT).
 *
 * Freestanding, integer-only, allocation-free. The canvas owns no memory:
 * the caller supplies `work` (stride*h*3 bytes RGB888) and `fb`
 * (stride*h bytes RGB222, one byte per pixel, low 6 bits `rrggbb`).
 * `stride == w` (one byte or one pixel per column step).
 *
 * Round aperture: the V1 panel is round (active area φ30.24 mm). Pixel
 * (x, y) shows iff (x-120)^2 + (y-120)^2 <= 120^2 (see `lk_color_visible`).
 * Every colour plot rejects aperture-outside pixels before touching `work`.
 *
 * Cost + flush model (line-only — O13b region addressing is OPEN, so there
 * is no region update here; anything fancier than changed-lines is marked
 * provisional in the docs): one dirty bit per gate line (240 bits), and
 * `panel_bytes == dirty_lines * stride` (240 B per changed line: one
 * MSB+LSB line-pair transfer per O13). Full frame: 240*240 = 57600 B in
 * ~25 ms inside the 30.3 ms floor (fV max 33 Hz).
 */
#ifndef LEAFOS_GFX_COLOR_H
#define LEAFOS_GFX_COLOR_H

#include <stddef.h>
#include <stdint.h>

#include "leafos_gfx.h"

#define LK_COLOR_W 240
#define LK_COLOR_H 240
/* One pixel per column step in both buffers (work row = stride*3 bytes,
 * fb row = stride bytes). */
#define LK_COLOR_STRIDE 240
#define LK_COLOR_FB_BYTES (LK_COLOR_STRIDE * LK_COLOR_H)       /* 57600 */
#define LK_COLOR_WORK_BYTES (LK_COLOR_STRIDE * LK_COLOR_H * 3) /* 172800 */
/* 240 gate lines need 240 bits; 8 words of 32 cover them. */
#define LK_COLOR_DIRTY_WORDS 8
#define LK_COLOR_CLIP_MAX 8

/* Aperture geometry: centre (120, 120), radius 120 (all in pixels). */
#define LK_COLOR_CX 120
#define LK_COLOR_CY 120
#define LK_COLOR_R 120
#define LK_COLOR_R2 (LK_COLOR_R * LK_COLOR_R) /* 14400 */

/* Packed RGB222 pixel as stored in `fb`: bits 5..4 red, 3..2 green, 1..0
 * blue, top two bits zero. Channel value 0..3 expands to 0..255 via *85. */
typedef struct {
  uint8_t v; /* rrggbb */
} lk_rgb222;

/* Working pixel: 8-bit channels, alpha 0..255 (0 transparent, 255 opaque).
 * Alpha has no hardware meaning on the panel (KIN_SPEC §8); it exists only
 * so layer blends resolve in the working buffer before quantisation. */
typedef struct {
  uint8_t r, g, b, a;
} lk_rgba;

typedef enum { LK_CSOLID = 0, LK_CTEXEL = 1, LK_CGRADIENT = 2 } lk_cpaint_kind;

typedef struct {
  uint8_t kind; /* lk_cpaint_kind; unknown values render transparent black */
  uint8_t axis; /* GRADIENT: 0 horizontal (t = x/239), else vertical */
  uint8_t bpp;  /* TEXEL: source bits per pixel, 1/2/4 (else blit draws nil) */
  uint8_t trans_on;   /* TEXEL: nonzero => palette index trans_idx is skipped */
  lk_rgba solid;      /* SOLID fill colour (alpha composites) */
  lk_rgba lo, hi;     /* GRADIENT endpoints across the full 240 span */
  const lk_rgba *pal; /* TEXEL palette, 1u << bpp entries (caller-owned) */
  uint8_t trans_idx;  /* TEXEL transparent palette index */
  uint8_t _pad;
} lk_cpaint;

typedef struct {
  int w, h, stride; /* stride = w (pixels per row) */
  uint8_t *work;    /* CALLER-owned RGB888, stride*h*3 bytes — never owned */
  uint8_t *fb;      /* CALLER-owned RGB222, stride*h bytes — written only
                     * by c_quantize_frame */
  uint32_t dirty_lines[LK_COLOR_DIRTY_WORDS]; /* 1 bit / gate line */
  int dirty_line_count; /* maintained incrementally (cost) */
  lk_rect dirty_rect;   /* union bbox; w == 0 => empty (debug only: the
                         * flusher is line-only, O13b stays OPEN) */
  lk_rect clip[LK_COLOR_CLIP_MAX];
  int clip_depth;
  int gfx_ops;        /* public draw calls this frame */
  int touched_pixels; /* work pixels composited this frame */
} lk_ccanvas;

/* Round-aperture predicate: 1 iff the pixel shows on the round V1 panel. */
int lk_color_visible(int x, int y);

/* Channel pack/unpack: pack clamps each channel to 0..3; expand maps
 * 0..3 -> {0, 85, 170, 255} (ch*85, the kin-emu dump mapping too). */
uint8_t lk_rgb222_pack(uint8_t r, uint8_t g, uint8_t b);
lk_rgba lk_rgba_from222(uint8_t v222, uint8_t alpha);

/* Paint constructors (all integer, all deterministic). */
lk_cpaint lk_cpaint_solid(lk_rgba fg);
lk_cpaint lk_cpaint_gradient(lk_rgba lo, lk_rgba hi, int axis);
lk_cpaint lk_cpaint_texel(const lk_rgba *pal, int bpp, int trans_on,
                          uint8_t trans_idx);

/* NULL-canvas contract (mirrors gfx_*): every draw entry point below no-ops
 * on NULL `c`. Geometry preconditions mirror the mono path: callers keep
 * endpoint differences inside `int` range; only clipping is guaranteed. */
void c_init(lk_ccanvas *c, uint8_t *work, uint8_t *fb, int w, int h);
void c_clear(lk_ccanvas *c, lk_rgba col); /* opaque fill, alpha ignored */
void c_dirty_reset(lk_ccanvas *c);
gfx_stats c_stats_get(const lk_ccanvas *c);
void c_clip_push(lk_ccanvas *c, lk_rect r);
void c_clip_pop(lk_ccanvas *c);

/* Resolve a non-texel paint at (x, y): SOLID returns solid; GRADIENT
 * interpolates lo->hi with t = (x*255)/239 (axis 0) or (y*255)/239. */
lk_rgba c_paint_at(lk_cpaint p, int x, int y);

/* BAM16 unit vector shared with the mono gfx_ring path (ring.c): `ang` is
 * BAM16 (LK_TURN per full turn, 0 = +x/3 o'clock, +16384 = +y/6 o'clock on
 * the y-down screen). Outputs are Q16.16 components sampled from the same
 * committed 256-entry quarter-indexed sine table gfx_ring walks
 * (index (ang>>8)&0xFF, cos = sin(ang + 16384)), scaled x2 so table entry
 * 32767 maps to 65534. Integer-only, deterministic (D2/D5); NULL outputs
 * are skipped. Polar menu geometry (leafos layers.c) walks its arc through
 * this helper instead of adding libm. */
void lk_bam_sincos(int ang_bam, int32_t *sin_q16, int32_t *cos_q16);

void c_rect(lk_ccanvas *c, int x, int y, int w, int h, lk_cpaint p);
void c_disc(lk_ccanvas *c, int cx, int cy, int r, lk_cpaint p);
/* Recoloured 6x8 text: every set glyph bit composites `fg`; when `opaque`
 * is nonzero every unset cell pixel composites `bg`, else it is skipped. */
void c_text(lk_ccanvas *c, int x, int y, lk_font_id f, const char *s,
            lk_rgba fg, lk_rgba bg, int opaque);
/* Paletted blit through a TEXEL paint: `bits` packs `bpp` bit planes
 * MSB-first, source stride = (w*bpp + 7)/8; index `trans_idx` is skipped
 * when the paint's `trans_on` is set, every other index composites
 * pal[index] source-over. A non-TEXEL paint (or bad bpp) draws nothing. */
void c_blit(lk_ccanvas *c, int x, int y, int w, int h, const uint8_t *bits,
            lk_cpaint p);

/* THE frame writer: converts the full work buffer to RGB222 `fb`. `dither`
 * zero => exact round ((v*3 + 127)/255); nonzero => Bayer 4x4 ordered
 * dither where exact RGB222 levels (0/85/170/255) still snap exactly and
 * only in-between working values spread. Deterministic (D5). */
void c_quantize_frame(lk_ccanvas *c, int dither);

/* color_dither.c — one working pixel (each channel 0..255) to packed RGB222.
 * Shared by c_quantize_frame; exposed so the golden tests pin the math. */
uint8_t lk_color_quant_px(uint32_t r, uint32_t g, uint32_t b, int x, int y,
                          int dither);

#endif /* LEAFOS_GFX_COLOR_H */
