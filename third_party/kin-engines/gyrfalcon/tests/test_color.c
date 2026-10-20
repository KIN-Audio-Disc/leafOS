/* test_color.c — S1b golden-frame runner + self-checks (KIN_SPEC O14).
 *
 * Prints one `CSCENE <name> frame=<hex16> dirty_lines=<n> gfx_ops=<n>
 * touched_pixels=<n>` line per colour scene (raw RGB222 FNV-1a over the
 * 57600-byte fb), and asserts the invariants that do NOT depend on the
 * committed hashes — plus the committed hashes themselves (GOLDEN_*), so
 * ctest has teeth even without the JSON gate. Exit non-zero on failure.
 *
 * Determinism (D5): every scene renders twice into separate buffers and
 * the two RGB222 frames must compare byte-identical. */
#include <stdio.h>

#include "leafos_gfx_color.h"

extern const char *const scene_color_names[];
extern const int scene_color_total;
void scene_color_render(int idx, uint8_t *work, uint8_t *fb, gfx_stats *stats);
int scene_color_index(const char *name);

static uint8_t g_work[LK_COLOR_WORK_BYTES];
static uint8_t g_fb[LK_COLOR_FB_BYTES];
static uint8_t g_work2[LK_COLOR_WORK_BYTES];
static uint8_t g_fb2[LK_COLOR_FB_BYTES];
static int g_failures = 0;

/* Committed raw-RGB222 FNV-1a goldens (57600-byte fb, memory order).
 * Regenerate only by re-running this binary and eyeballing the diff. */
#define GOLDEN_CHART64 0x6592116b4eb40ee5ULL
#define GOLDEN_PAL_BLIT 0x4258083b7ae9c725ULL
#define GOLDEN_TEXT_COLOR 0xd49b6f7fcc23d6ceULL
#define GOLDEN_GRADIENTS 0x7dbe113db736b8c0ULL
#define GOLDEN_HOME 0x29a6ff68a66d233dULL

#define CHECK(cond, msg)                                                       \
  do {                                                                         \
    if (!(cond)) {                                                             \
      printf("CHECK FAILED: %s\n", (msg));                                     \
      g_failures++;                                                            \
    }                                                                          \
  } while (0)

static void report(int idx, gfx_stats *s) {
  uint64_t h = gfx_hash_frame(g_fb, LK_COLOR_FB_BYTES);
  printf("CSCENE %s frame=0x%016llx dirty_lines=%d gfx_ops=%d "
         "touched_pixels=%d\n",
         scene_color_names[idx], (unsigned long long)h, s->dirty_lines,
         s->gfx_ops, s->touched_pixels);
  CHECK(s->panel_bytes == s->dirty_lines * LK_COLOR_STRIDE,
        "panel_bytes == dirty_lines*stride");
  CHECK(s->dirty_lines >= 0 && s->dirty_lines <= LK_COLOR_H,
        "dirty_lines within [0,240]");
  CHECK(s->touched_pixels >= 0, "touched_pixels non-negative");
}

int main(void) {
  /* 1. quant + aperture + composite unit pins (no scene needed). */
  CHECK(lk_color_quant_px(0, 0, 0, 0, 0, 0) == 0x00, "quant black exact");
  CHECK(lk_color_quant_px(85, 85, 85, 0, 0, 0) == 0x15, "quant grey exact");
  CHECK(lk_color_quant_px(255, 255, 255, 0, 0, 0) == 0x3F, "quant white exact");
  CHECK(lk_color_quant_px(170, 0, 85, 0, 0, 0) == 0x21, "quant mixed exact");
  {
    /* Exact levels never spread, at any Bayer cell, dither on. */
    int solid = 1;
    for (int y = 0; y < 4 && solid; y++) {
      for (int x = 0; x < 4 && solid; x++) {
        if (lk_color_quant_px(85, 170, 255, x, y, 1) != 0x1B)
          solid = 0;
      }
    }
    CHECK(solid, "exact levels snap under dither");
  }
  {
    /* v=42 sits at rem=126: cells with b>=8 (t>=136) round up, the
     * rest down — exactly 8 of 16. */
    int ups = 0;
    for (int y = 0; y < 4; y++) {
      for (int x = 0; x < 4; x++) {
        uint8_t q = lk_color_quant_px(42, 0, 0, x, y, 1);
        if ((q >> 4) == 1u)
          ups++;
        else
          CHECK((q >> 4) == 0u, "dither spreads by one level only");
      }
    }
    CHECK(ups == 8, "bayer density 8/16 at mid remainder");
  }
  CHECK(lk_rgb222_pack(9, 9, 9) == 0x3F, "pack clamps to 0..3");
  {
    lk_rgba w = lk_rgba_from222(0x1B, 255);
    CHECK(w.r == 85 && w.g == 170 && w.b == 255 && w.a == 255,
          "from222 expands ch*85");
  }
  CHECK(lk_color_visible(120, 120) == 1, "aperture centre shows");
  CHECK(lk_color_visible(0, 0) == 0, "aperture corner hidden");
  CHECK(lk_color_visible(120, 0) == 1, "aperture top edge shows");
  CHECK(lk_color_visible(0, 120) == 1, "aperture left edge shows");
  CHECK(lk_color_visible(239, 239) == 0, "aperture far corner hidden");
  {
    /* Half-alpha white over black: (255*128 + 127)/255 = 128, and
     * (128*3 + 127)/255 = 2 per channel => 0x2A. */
    lk_ccanvas c;
    lk_rgba half = {255, 255, 255, 128};
    for (int i = 0; i < LK_COLOR_WORK_BYTES; i++)
      g_work[i] = 0;
    for (int i = 0; i < LK_COLOR_FB_BYTES; i++)
      g_fb[i] = 0xAA;
    c_init(&c, g_work, g_fb, LK_COLOR_W, LK_COLOR_H);
    c_rect(&c, 120, 120, 1, 1, lk_cpaint_solid(half));
    CHECK(g_work[(120 * 240 + 120) * 3] == 128, "source-over blends half");
    c_quantize_frame(&c, 0);
    CHECK(g_fb[120 * 240 + 120] == 0x2A, "blended pixel quantises to 2s");
  }

  /* 2. every scene: print + generic invariant checks. */
  for (int i = 0; i < scene_color_total; i++) {
    gfx_stats s;
    scene_color_render(i, g_work, g_fb, &s);
    report(i, &s);
  }

  /* 3. scene-specific exact checks. */
  {
    gfx_stats s;
    scene_color_render(scene_color_index("chart64"), g_work, g_fb, &s);
    CHECK(g_fb[105 * 240 + 105] == 0x1B, "chart chip (3,3) is 0x1B");
    CHECK(g_fb[135 * 240 + 135] == 0x24, "chart chip (4,4) is 0x24");
    CHECK(g_fb[0 * 240 + 120] == 0x04, "chart top-edge chip is 0x04");
    CHECK(g_fb[0] == 0x00, "chart corner stays black (aperture)");
    CHECK(s.gfx_ops == 64, "chart is 64 rects");
    scene_color_render(scene_color_index("pal_blit"), g_work, g_fb, &s);
    CHECK(s.gfx_ops == 2, "pal_blit is two blits");
    CHECK(g_fb[76 * 240 + 76] == 0x3F, "pal_blit quadrant 3 is white");
    CHECK(g_fb[68 * 240 + 68] == 0x30, "pal_blit quadrant 0 is red");
    scene_color_render(scene_color_index("text_color"), g_work, g_fb, &s);
    CHECK(s.gfx_ops == 4, "text_color is four text draws");
    scene_color_render(scene_color_index("gradients"), g_work, g_fb, &s);
    CHECK(s.gfx_ops == 2, "gradients is two rects");
    scene_color_render(scene_color_index("home"), g_work, g_fb, &s);
    CHECK(s.gfx_ops == 6, "home is six draw calls");
    CHECK(g_fb[60 * 240 + 120] == 0x2A, "home disc face is 0x2A");
    CHECK(g_fb[124 * 240 + 120] == 0x00, "home hub is black");
  }

  /* 4. committed golden hashes (raw RGB222 FNV-1a). */
  {
    uint64_t golden[5] = {
        GOLDEN_CHART64,   GOLDEN_PAL_BLIT, GOLDEN_TEXT_COLOR,
        GOLDEN_GRADIENTS, GOLDEN_HOME,
    };
    for (int i = 0; i < scene_color_total; i++) {
      gfx_stats s;
      scene_color_render(i, g_work, g_fb, &s);
      if (gfx_hash_frame(g_fb, LK_COLOR_FB_BYTES) != golden[i]) {
        printf("CHECK FAILED: golden %s\n", scene_color_names[i]);
        g_failures++;
      }
    }
  }

  /* 5. two-buffer determinism (D5): re-render each scene aside and
   * compare every fb byte. */
  for (int i = 0; i < scene_color_total; i++) {
    gfx_stats a, b;
    scene_color_render(i, g_work, g_fb, &a);
    scene_color_render(i, g_work2, g_fb2, &b);
    int same = 1;
    for (int k = 0; k < LK_COLOR_FB_BYTES; k++) {
      if (g_fb[k] != g_fb2[k]) {
        same = 0;
        break;
      }
    }
    if (!same) {
      printf("CHECK FAILED: redeterminism %s\n", scene_color_names[i]);
      g_failures++;
    }
    CHECK(a.dirty_lines == b.dirty_lines && a.gfx_ops == b.gfx_ops &&
              a.touched_pixels == b.touched_pixels,
          "redeterminism counters match");
  }

  if (g_failures != 0) {
    printf("FAILURES: %d\n", g_failures);
    return 1;
  }
  printf("OK %d cscenes\n", scene_color_total);
  return 0;
}
