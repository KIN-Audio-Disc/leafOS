/* test_main.c — native golden-frame runner + self-checks (S1_PLAN §6/§8).
 * Prints one `SCENE <name> frame=<hex16> dirty_lines=<n> gfx_ops=<n>
 * touched_pixels=<n>` line per scene for the Node wrapper to parse, and asserts
 * the invariants that do NOT depend on the committed hashes (so ctest still has
 * teeth even if the JSON is regenerated). Exit code is non-zero on any failure.
 *
 * Determinism (D5): the output is a pure function of the source, so two
 * consecutive runs are byte-identical (checked in the suite + by hand). */
#include <stdio.h>

#include "scenes.h"

static uint8_t g_fb[SCENE_BYTES];
static int g_failures = 0;

#define CHECK(cond, msg)                                                       \
  do {                                                                         \
    if (!(cond)) {                                                             \
      printf("CHECK FAILED: %s\n", (msg));                                     \
      g_failures++;                                                            \
    }                                                                          \
  } while (0)

/* FNV-1a of an all-zero and an all-0xFF 2048-byte frame, computed
 * independently in Node (see the CHANGELOG entry) — this cross-checks
 * gfx_hash_frame, not just its self-consistency. */
#define FNV_ZERO_2048 0x28c31cf8df2ec325ULL
#define FNV_FF_2048 0xf024277fb3c50b25ULL

static int all_bytes(uint8_t v) {
  for (int i = 0; i < SCENE_BYTES; i++) {
    if (g_fb[i] != v)
      return 0;
  }
  return 1;
}

static void report(int idx, gfx_stats *s) {
  uint64_t h = gfx_hash_frame(g_fb, SCENE_BYTES);
  printf(
      "SCENE %s frame=0x%016llx dirty_lines=%d gfx_ops=%d touched_pixels=%d\n",
      scene_names[idx], (unsigned long long)h, s->dirty_lines, s->gfx_ops,
      s->touched_pixels);
  CHECK(s->panel_bytes == s->dirty_lines * SCENE_STRIDE,
        "panel_bytes == dirty_lines*stride");
  CHECK(s->dirty_lines >= 0 && s->dirty_lines <= SCENE_H,
        "dirty_lines within [0,h]");
  CHECK(s->touched_pixels >= 0, "touched_pixels non-negative");
}

int main(void) {
  /* 1. every scene: print + generic invariant checks */
  for (int i = 0; i < scene_total; i++) {
    gfx_stats s;
    scene_render(i, g_fb, &s);
    report(i, &s);
  }

  /* 2. scene-specific exact checks */
  gfx_stats s;

  scene_render(scene_index("empty"), g_fb, &s);
  CHECK(gfx_hash_frame(g_fb, SCENE_BYTES) == FNV_ZERO_2048,
        "empty frame == FNV(zeros)");
  CHECK(all_bytes(0x00), "empty frame is all zero bits");
  CHECK(s.dirty_lines == 0 && s.gfx_ops == 0 && s.touched_pixels == 0,
        "empty scene touches nothing");

  scene_render(scene_index("fill_on"), g_fb, &s);
  CHECK(gfx_hash_frame(g_fb, SCENE_BYTES) == FNV_FF_2048,
        "fill_on frame == FNV(0xff)");
  CHECK(all_bytes(0xFF), "fill_on fills every bit");
  CHECK(s.dirty_lines == SCENE_H, "fill_on dirties all 128 lines");
  CHECK(s.gfx_ops == 1, "fill_on is one draw call");
  CHECK(s.touched_pixels == SCENE_W * SCENE_H, "fill_on touches every pixel");

  scene_render(scene_index("fill_off"), g_fb, &s);
  CHECK(gfx_hash_frame(g_fb, SCENE_BYTES) == FNV_ZERO_2048,
        "fill_off frame == FNV(zeros)");
  CHECK(s.dirty_lines == SCENE_H, "fill_off still dirties all 128 lines");

  scene_render(scene_index("pattern_checker"), g_fb, &s);
  CHECK(s.dirty_lines == SCENE_H, "pattern_checker covers the panel");

  scene_render(scene_index("rects_clipped"), g_fb, &s);
  CHECK(s.dirty_lines > 0 && s.dirty_lines < SCENE_H,
        "clip scenes dirty a subset of lines");

  /* 3. init must not clear the caller's framebuffer (LEAFOS §5) */
  uint8_t probe[SCENE_BYTES];
  for (int i = 0; i < SCENE_BYTES; i++)
    probe[i] = 0x5A;
  lk_canvas c;
  gfx_init(&c, probe, SCENE_W, SCENE_H);
  int untouched = 1;
  for (int i = 0; i < SCENE_BYTES; i++) {
    if (probe[i] != 0x5A)
      untouched = 0;
  }
  CHECK(untouched == 1, "gfx_init never writes fb");

  if (g_failures != 0) {
    printf("FAILURES: %d\n", g_failures);
    return 1;
  }
  printf("OK %d scenes\n", scene_total);
  return 0;
}
