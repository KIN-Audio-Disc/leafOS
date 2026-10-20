/* scenes_color.c — the S1b V1 colour golden scenes (KIN_SPEC O14).
 *
 * No RNG, no clock (D1/D4): a scene is a pure function of the panel
 * geometry, so its RGB222 hash is stable across runs and hosts. The five
 * scenes cover the S1b surface: the 64-chip chart, a paletted blit,
 * recoloured text, ordered-dither gradients, and a composite home frame.
 *
 * Each scene zeroes `work` (black) and `fb`, draws into the working buffer,
 * then runs the single frame writer `c_quantize_frame` (the chart uses
 * exact quantise so every chip is a flat level; the rest use Bayer dither).
 * Corner pixels stay black: they sit outside the round aperture and neither
 * c_clear nor c_plot touches them. */
#include "leafos_gfx_color.h"

/* ---- shared assets ---- */

static lk_rgba c_rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
  lk_rgba o;
  o.r = r;
  o.g = g;
  o.b = b;
  o.a = a;
  return o;
}

/* 2-bpp 32x32 source: index = (x/16) + 2*(y/16) (four quadrants 0..3). */
static uint8_t pal_src_2bpp(int x, int y) {
  return (uint8_t)(((x >> 4) & 1) | (((y >> 4) & 1) << 1));
}

static void build_pal_src(uint8_t *bits, int w, int h, int bpp) {
  int stride = (w * bpp + 7) / 8;
  for (int i = 0; i < stride * h; i++)
    bits[i] = 0;
  for (int y = 0; y < h; y++) {
    for (int x = 0; x < w; x++) {
      int idx = (bpp == 2) ? pal_src_2bpp(x, y) : ((x + y) & 1);
      int bitpos = x * bpp;
      int shift = 8 - (bitpos & 7) - bpp;
      bits[y * stride + (bitpos >> 3)] =
          (uint8_t)(bits[y * stride + (bitpos >> 3)] |
                    (uint8_t)((idx << shift) & 0xFF));
    }
  }
}

/* 16x16 play-triangle stencil, 1-bpp MSB-first, for the home icon. */
static void build_play_bits(uint8_t *bits) {
  for (int i = 0; i < 32; i++)
    bits[i] = 0;
  for (int y = 0; y < 16; y++) {
    int w = 2 + (y * 10) / 15; /* 2..12 px wide */
    for (int x = 2; x < 2 + w; x++)
      bits[y * 2 + (x >> 3)] |= (uint8_t)(0x80u >> (x & 7));
  }
}

/* ---- scenes ---- */

static void scene_chart64(lk_ccanvas *c) {
  /* 8x8 chips of 30x30 (8*30 = 240): index -> (r, g, b) counts blue
   * fastest, so adjacent chips step one blue level. */
  for (int idx = 0; idx < 64; idx++) {
    uint8_t r = (uint8_t)((idx >> 4) & 3);
    uint8_t g = (uint8_t)((idx >> 2) & 3);
    uint8_t b = (uint8_t)(idx & 3);
    int col = idx & 7, row = (idx >> 3) & 7;
    lk_rgba fg = lk_rgba_from222(lk_rgb222_pack(r, g, b), 255);
    c_rect(c, col * 30, row * 30, 30, 30, lk_cpaint_solid(fg));
  }
}

static const lk_rgba pal4[4] = {
    {255, 0, 0, 255},
    {0, 255, 0, 255},
    {0, 0, 255, 255},
    {255, 255, 255, 255},
};

static const lk_rgba pal2[2] = {
    {255, 255, 0, 255},
    {0, 0, 0, 0},
};

static void scene_pal_blit(lk_ccanvas *c) {
  static uint8_t src2[256]; /* 32x32 2-bpp: stride 8, 256 bytes */
  static uint8_t src1[32];  /* 16x16 1-bpp: stride 2, 32 bytes */
  lk_cpaint p4, p1;
  build_pal_src(src2, 32, 32, 2);
  build_pal_src(src1, 16, 16, 1);
  p4 = lk_cpaint_texel(pal4, 2, 0, 0);
  c_blit(c, 60, 60, 32, 32, src2, p4);
  /* 1-bpp checker through a transparent-black palette entry: only the
   * yellow cells composite (alpha 255), the rest skip the pixel. */
  p1 = lk_cpaint_texel(pal2, 1, 1, 1);
  c_blit(c, 140, 140, 16, 16, src1, p1);
}

static void scene_text_color(lk_ccanvas *c) {
  lk_rgba bg = c_rgba(16, 16, 32, 255);
  c_text(c, 60, 60, LK_FONT_6X8, "LeafOS", c_rgba(255, 64, 64, 255), bg, 0);
  c_text(c, 60, 80, LK_FONT_6X8, "Gyrfalcon", c_rgba(64, 255, 64, 255), bg, 0);
  c_text(c, 48, 110, LK_FONT_6X8, "240x240 RGB222", c_rgba(64, 64, 255, 255),
         c_rgba(255, 255, 0, 255), 1);
  /* Half-alpha overlay line: exercises source-over onto work. */
  c_text(c, 60, 140, LK_FONT_6X8, "overlay", c_rgba(255, 255, 255, 128), bg, 0);
}

static void scene_gradients(lk_ccanvas *c) {
  lk_rgba black = c_rgba(0, 0, 0, 255);
  c_rect(c, 0, 40, 240, 70,
         lk_cpaint_gradient(black, c_rgba(255, 0, 0, 255), 0));
  c_rect(c, 0, 130, 240, 70,
         lk_cpaint_gradient(black, c_rgba(0, 64, 255, 255), 1));
}

static void scene_home(lk_ccanvas *c) {
  static uint8_t play[32];
  lk_cpaint icon;
  /* Backdrop: dark slate -> deep blue vertical wash. */
  c_rect(
      c, 0, 0, 240, 240,
      lk_cpaint_gradient(c_rgba(10, 12, 24, 255), c_rgba(24, 32, 72, 255), 1));
  /* Album disc + hub ring. */
  c_disc(c, 120, 112, 62, lk_cpaint_solid(c_rgba(202, 196, 184, 255)));
  c_disc(c, 120, 112, 14, lk_cpaint_solid(c_rgba(20, 20, 28, 255)));
  /* Play icon, transparent background. */
  build_play_bits(play);
  {
    static const lk_rgba ipal[2] = {
        {32, 32, 40, 255},
        {255, 255, 255, 255},
    };
    icon = lk_cpaint_texel(ipal, 1, 1, 0);
    c_blit(c, 112, 104, 16, 16, play, icon);
  }
  c_text(c, 78, 190, LK_FONT_6X8, "LeafOS", c_rgba(255, 255, 255, 255),
         c_rgba(0, 0, 0, 255), 0);
  c_text(c, 84, 202, LK_FONT_6X8, "48kHz", c_rgba(150, 180, 255, 255),
         c_rgba(0, 0, 0, 255), 0);
}

/* ---- registry ---- */

const char *const scene_color_names[] = {
    "chart64", "pal_blit", "text_color", "gradients", "home",
};

const int scene_color_total =
    (int)(sizeof(scene_color_names) / sizeof(scene_color_names[0]));

static void (*const scene_color_fns[])(lk_ccanvas *) = {
    scene_chart64,   scene_pal_blit, scene_text_color,
    scene_gradients, scene_home,
};

/* Per-scene quantise flag: the chart is exact (flat chips), the rest ride
 * the Bayer dither (exact levels still snap — see color_dither.c). */
static const int scene_color_dither[] = {0, 1, 1, 1, 1};

void scene_color_render(int idx, uint8_t *work, uint8_t *fb, gfx_stats *stats) {
  lk_ccanvas c;
  for (int i = 0; i < LK_COLOR_WORK_BYTES; i++)
    work[i] = 0;
  for (int i = 0; i < LK_COLOR_FB_BYTES; i++)
    fb[i] = 0;
  c_init(&c, work, fb, LK_COLOR_W, LK_COLOR_H);
  if (idx >= 0 && idx < scene_color_total)
    scene_color_fns[idx](&c);
  c_quantize_frame(&c, scene_color_dither[idx]);
  if (stats != 0)
    *stats = c_stats_get(&c);
}

int scene_color_index(const char *name) {
  for (int i = 0; i < scene_color_total; i++) {
    const char *a = scene_color_names[i], *b = name;
    while (*a != '\0' && *a == *b) {
      a++;
      b++;
    }
    if (*a == *b)
      return i;
  }
  return -1;
}
