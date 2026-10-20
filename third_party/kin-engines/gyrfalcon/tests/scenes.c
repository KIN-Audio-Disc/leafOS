/* scenes.c — the ten S1 golden scenes (S1_PLAN §6). No RNG, no clock (D1/D4):
 * a scene is a pure function of the canvas dimensions, so its hash is stable
 * across runs, hosts and, later, wasm. Together they touch every primitive
 * (disc, ring, rect, rect_outline, line, text, bitmap_1bpp, clip) and every
 * paint kind (ON, OFF, PATTERN, DITHER). */
#include "scenes.h"

static void zero_fb(uint8_t *fb) {
  for (int i = 0; i < SCENE_BYTES; i++)
    fb[i] = 0;
}

/* every primitive paints through gfx_plot -> dirty_lines + cost counters */

static void scene_empty(lk_canvas *c) { (void)c; }

static void scene_fill_on(lk_canvas *c) { gfx_clear(c, SCENE_ON); }

static void scene_fill_off(lk_canvas *c) { gfx_clear(c, SCENE_OFF); }

static void scene_pattern_checker(lk_canvas *c) {
  gfx_rect(c, 0, 0, SCENE_W, SCENE_H, SCENE_PATTERN);
}

static void scene_dithered_disc(lk_canvas *c) {
  lk_paint p = {LK_DITHER, 8};
  gfx_disc(c, 64, 64, 48, p);
  gfx_disc(c, 104, 24, 18, (lk_paint){LK_DITHER, 4});
}

static void scene_ring_arc(lk_canvas *c) {
  gfx_ring(c, 64, 64, 56, 3, 0, (3 * LK_TURN) / 4, SCENE_ON);
  gfx_ring(c, 64, 64, 44, 2, LK_TURN / 4, LK_TURN / 2, SCENE_PATTERN);
}

static void scene_lines_cross(lk_canvas *c) {
  gfx_line(c, 8, 8, 119, 119, SCENE_ON);
  gfx_line(c, 119, 8, 8, 119, SCENE_ON);
  gfx_line(c, 64, 4, 64, 123, SCENE_ON);
  gfx_line(c, 4, 64, 123, 64, SCENE_PATTERN);
  gfx_line(c, 4, 4, 123, 4, (lk_paint){LK_DITHER, 2});
}

static void scene_rects_clipped(lk_canvas *c) {
  /* clip window: dither-filled field + an outline, then unclipped corner */
  gfx_clip_push(c, (lk_rect){16, 16, 64, 64});
  gfx_rect(c, 0, 0, SCENE_W, SCENE_H, SCENE_PATTERN);
  gfx_rect_outline(c, 8, 8, 112, 112, 2, SCENE_ON);
  gfx_clip_pop(c);
  gfx_rect(c, 100, 100, 20, 20, SCENE_ON);

  /* nested clips: a disc limited to the intersection of two windows */
  gfx_clip_push(c, (lk_rect){32, 32, 64, 64});
  gfx_clip_push(c, (lk_rect){48, 48, 64, 64});
  gfx_disc(c, 64, 64, 40, SCENE_ON);
  gfx_clip_pop(c);
  gfx_clip_pop(c);
}

/* 16x16 two-byte-per-row checkerboard stencil (32 bytes) */
static const uint8_t scene_stencil[32] = {
    0xAA, 0xAA, 0x55, 0x55, 0xAA, 0xAA, 0x55, 0x55, 0xAA, 0xAA, 0x55,
    0x55, 0xAA, 0xAA, 0x55, 0x55, 0xAA, 0xAA, 0x55, 0x55, 0xAA, 0xAA,
    0x55, 0x55, 0xAA, 0xAA, 0x55, 0x55, 0xAA, 0xAA, 0x55, 0x55,
};

static void scene_bitmap_1bpp(lk_canvas *c) {
  gfx_rect(c, 32, 32, 32, 32, SCENE_ON);
  gfx_bitmap_1bpp(c, 32, 32, 16, 16, scene_stencil,
                  SCENE_OFF); /* eraser mask */
  gfx_bitmap_1bpp(c, 80, 32, 16, 16, scene_stencil, SCENE_ON);
  gfx_bitmap_1bpp(c, 80, 80, 16, 16, scene_stencil, (lk_paint){LK_DITHER, 10});
}

static void scene_text_leafos(lk_canvas *c) {
  gfx_text(c, 8, 20, LK_FONT_6X8, "LeafOS", SCENE_ON);
  gfx_text(c, 8, 40, LK_FONT_6X8, "Gyrfalcon", SCENE_ON);
  gfx_text(c, 8, 60, LK_FONT_6X8, "128x128 1-bit", (lk_paint){LK_DITHER, 6});
  gfx_text(c, 8, 80, LK_FONT_6X8, "dirty-line panel", SCENE_PATTERN);
}

const char *const scene_names[] = {
    "empty",         "fill_on",     "fill_off",    "pattern_checker",
    "dithered_disc", "ring_arc",    "lines_cross", "rects_clipped",
    "bitmap_1bpp",   "text_leafos",
};

const int scene_total = (int)(sizeof(scene_names) / sizeof(scene_names[0]));

static void (*const scene_fns[])(lk_canvas *) = {
    scene_empty,           scene_fill_on,       scene_fill_off,
    scene_pattern_checker, scene_dithered_disc, scene_ring_arc,
    scene_lines_cross,     scene_rects_clipped, scene_bitmap_1bpp,
    scene_text_leafos,
};

void scene_render(int idx, uint8_t *fb, gfx_stats *stats) {
  zero_fb(fb);
  lk_canvas c;
  gfx_init(&c, fb, SCENE_W, SCENE_H);
  if (idx >= 0 && idx < scene_total)
    scene_fns[idx](&c);
  if (stats != 0)
    *stats = gfx_stats_get(&c);
}

static int name_eq(const char *a, const char *b) {
  while (*a != '\0' && *a == *b) {
    a++;
    b++;
  }
  return *a == *b;
}

int scene_index(const char *name) {
  for (int i = 0; i < scene_total; i++) {
    if (name_eq(scene_names[i], name))
      return i;
  }
  return -1;
}
