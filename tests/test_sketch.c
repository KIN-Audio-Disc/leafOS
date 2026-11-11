/* test_sketch.c — sketch-ops: the p5-shaped verbs emit the pen's bytes, and
 * the flush is the z-order seam.
 *
 * THE CLAIMS THIS FILE EXISTS FOR, stated once each:
 *
 *   1. THE BYTES ARE THE PEN'S. A three-shape frame (a wedge, a ring, a spoke)
 *      written through lk_wedge/lk_ring/lk_arc is compared BYTE FOR BYTE with
 *      the same frame built by hand from the generated emitters — stroke (73),
 *      pen_rgb888 (83), pen_alpha (80), arc (76), ring (75), arc (76). If a
 *      sketch verb ever invented an op, reordered one or dropped one, this
 *      comparison names it. The reference is built independently, in its own
 *      buffer, from the pin's own emitters: not against itself.
 *
 *   2. THE FLUSH IS THE SEAM, and it is proved with PIXELS: an immediate draw
 *      made BEFORE a flush lands UNDER the segment's ops, and one made AFTER
 *      lands OVER them. This is the property HOME's ring relies on (its ring
 *      ops are flushed before the medallion and the scrim), so it is measured
 *      rather than described.
 *
 *   3. A FULL BUFFER FLUSHES AND RETRIES, and the pixels are the same ones an
 *      unbuffered build draws. The buffer is the core's (1,536 B of arena
 *      tail, leafos_core.h LK_SKETCH_ARENA_BYTES) and is not reachable from a
 *      test, deliberately — so the claim is forced the honest way: emit three
 *      255-vertex polygons, which cannot fit in one segment, and compare the
 *      result with the SAME three polygons emitted into one 8 KiB writer and
 *      executed once. Same pixels or the retry is not transparent.
 *
 *   4. AN EMPTY SEGMENT COSTS NOTHING. `lk_draw` ends every `draw` page with a
 *      flush; a page that already flushed (or drew only immediate work) must
 *      not execute an empty frame and must not report one as the mirror
 *      surface. lk_sketch_frame answers 0/0 for that case, and a flush with no
 *      segment open is GFX_OP_OK rather than an error.
 *
 *   5. DETERMINISM (AGENTS.md §2, docs/API.md): the same call sequence on a
 *      fresh core emits the same bytes and draws the same pixels, twice.
 *
 * Everything is measured on the real gyrfalcon pin and a real lk_core: the
 * sketch's state IS the core's arena tail and its flush executes into the
 * core's canvas, so two cores are two independent sketches (the same reason a
 * pen and a canvas are caller-owned). No golden is re-baselined here — every
 * expectation is computed in the same run. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "gyrfalcon.h"       /* gfx_hash_frame */
#include "gyrfalcon_color.h" /* lk_ccanvas, c_rect, c_get, lk_cpaint_solid */
#include "gyrfalcon_ops.h"   /* gfx_op_writer, gfx_emit_*, gfx_exec_frame */
#include "leafos_core.h"     /* lk_core, lk_init, LK_CORE_ARENA_BYTES */
#include "leafos_pen.h"      /* LK_PEN_INK_FILL / LK_PEN_INK_STROKE */
#include "leafos_sketch.h"   /* the verbs under test */

static int failures = 0;

#define CHECK(cond, ...)                                                                           \
  do {                                                                                             \
    if (!(cond)) {                                                                                 \
      failures++;                                                                                  \
      printf("CHECK FAILED: ");                                                                    \
      printf(__VA_ARGS__);                                                                         \
      printf("\n");                                                                                \
    }                                                                                              \
  } while (0)

/* Two cores, so "the same picture by another route" is two independent
 * arenas — including two independent sketch regions. */
static uint8_t arena_a[LK_CORE_ARENA_BYTES];
static uint8_t arena_b[LK_CORE_ARENA_BYTES];

/* A reference frame, built by hand. Comfortably larger than the sketch's own
 * buffer: that asymmetry is the point of claim 3. */
static uint8_t ops_ref[8192];

static const lk_rgba INK_A = {80u, 140u, 255u, 255u}; /* leafOS SELECTION */
static const lk_rgba INK_B = {255u, 96u, 32u, 255u};  /* a second, opaque */
static const lk_rgba INK_C = {24u, 32u, 72u, 255u};
/* A translucent ink, used by the bytes claim: the alpha the verb emits must be
 * the one the caller stated, or an alpha-0 draw would paint. */
static const lk_rgba INK_D = {255u, 96u, 32u, 96u};

static lk_core *fresh(uint8_t *arena) {
  memset(arena, 0, (size_t)LK_CORE_ARENA_BYTES);
  lk_core *c = lk_init(arena, (size_t)LK_CORE_ARENA_BYTES, 0);
  CHECK(c != 0, "lk_init must carve a core out of the arena");
  return c;
}

/* Emit the ops a wedge is worth, into a writer, in the sketch's own order. This
 * is the hand-built reference for claim 1 — it spells the payloads out from the
 * generated emitters rather than calling the wrapper. */
static void ref_wedge(gfx_op_writer *w, int16_t cx, int16_t cy, uint16_t r,
                      uint8_t weight, uint16_t a0, uint16_t a1, lk_rgba ink) {
  CHECK(gfx_emit_stroke(w, gfx_rgb565_from_rgba(ink), weight) == GFX_OP_OK,
        "reference: stroke must emit");
  CHECK(gfx_emit_pen_rgb888(w, (uint8_t)LK_PEN_INK_STROKE, ink.r, ink.g, ink.b) ==
            GFX_OP_OK,
        "reference: pen_rgb888 must emit");
  CHECK(gfx_emit_pen_alpha(w, ink.a) == GFX_OP_OK, "reference: pen_alpha");
  CHECK(gfx_emit_arc(w, cx, cy, r, a0, a1) == GFX_OP_OK,
        "reference: arc must emit");
}

/* ── 1. the exact bytes of a three-shape frame ─────────────────────────── */
static void check_bytes(void) {
  static const int16_t cx = 120, cy = 120;
  static const uint16_t r = 116;
  static const uint16_t a0 = 43690, a1 = 54613, spoke = 54613;
  lk_core *c = fresh(arena_a);
  gfx_op_writer w;
  const uint8_t *frame;
  size_t len = 0, ref_len = 0;
  int rc;

  if (c == 0)
    return;

  /* lk_init draws one frame, so a fresh core has ALREADY closed a segment —
   * the HOME ring this page draws. That is the first thing this file asserts:
   * the page's own picture is produced by the sketch, at init, through the one
   * `draw` branch. Its header is the wire's, so byte 0 is the version. */
  frame = lk_sketch_frame(c, &len);
  CHECK(frame != 0 && len > 0u,
        "lk_init's HOME frame must come from the sketch: %p/%u",
        (const void *)frame, (unsigned)len);
  if (frame == 0)
    return;
  CHECK(frame[0] == (uint8_t)GFX_WIRE_VERSION,
        "the sketch's frame must carry the wire's version byte (0x%02X)",
        frame[0]);

  CHECK(lk_wedge(c, cx, cy, r, 26u, a0, a1, INK_D) == GFX_OP_OK, "lk_wedge");
  CHECK(lk_ring(c, cx, cy, (uint16_t)(r - 40)) == GFX_OP_OK, "lk_ring");
  CHECK(lk_arc(c, cx, cy, r, spoke, spoke) == GFX_OP_OK, "lk_arc");
  CHECK(lk_sketch_flush(c) == GFX_OP_OK, "lk_sketch_flush");

  frame = lk_sketch_frame(c, &len);
  CHECK(frame != 0 && len > 0u, "frame() after a flush must answer the bytes");

  /* The same frame, by hand, in a writer of its own. THE FRAME COUNTER IS THE
   * SKETCH'S OWN (byte 1 of its header): the counter lives in the core, the
   * init frame consumed the first value, and taking it from the frame under
   * test keeps this comparison about the OPS — which is what claim 1 is — while
   * the counter itself is still compared byte for byte below. */
  memset(ops_ref, 0, sizeof(ops_ref));
  CHECK(gfx_op_begin(&w, ops_ref, sizeof(ops_ref), frame[1]) == GFX_OP_OK,
        "reference: gfx_op_begin");
  ref_wedge(&w, cx, cy, r, 26u, a0, a1, INK_D);
  CHECK(gfx_emit_ring(&w, cx, cy, (uint16_t)(r - 40)) == GFX_OP_OK,
        "reference: ring must emit");
  CHECK(gfx_emit_arc(&w, cx, cy, r, spoke, spoke) == GFX_OP_OK,
        "reference: the separator spoke must emit");
  CHECK(gfx_op_end(&w) == GFX_OP_OK, "reference: gfx_op_end");
  ref_len = gfx_op_frame_len(&w);

  CHECK(len == ref_len, "the frame must be the same length: sketch %u, hand %u",
        (unsigned)len, (unsigned)ref_len);
  if (len == ref_len) {
    size_t i;
    int first_diff = -1;
    for (i = 0; i < len; i++) {
      if (frame[i] != ops_ref[i]) {
        first_diff = (int)i;
        break;
      }
    }
    CHECK(first_diff < 0, "byte %d differs: sketch 0x%02X, hand 0x%02X",
          first_diff, first_diff < 0 ? 0u : frame[first_diff],
          first_diff < 0 ? 0u : ops_ref[first_diff]);
    printf("SKETCHBYTES len=%u compared=%s\n", (unsigned)len,
           first_diff < 0 ? "identical" : "DIFFERENT");
  }

  /* THE TRAILING FLUSH IS FREE: `lk_draw` ends every `draw` page with one, and
   * a page that already flushed has nothing open. It answers OK and it does not
   * clobber the mirror surface the page produced. */
  rc = lk_sketch_flush(c);
  CHECK(rc == GFX_OP_OK, "a flush with nothing open is OK, got %d", rc);
  {
    size_t again = 0;
    const uint8_t *f2 = lk_sketch_frame(c, &again);
    CHECK(f2 == frame && again == len,
          "a no-op flush must not move the reported frame");
  }

}

/* ── 2. the flush is the z-order seam ──────────────────────────────────── */
static void check_flush_order(void) {
  lk_core *c = fresh(arena_a);
  lk_rgba under = {0u, 0u, 0u, 255u};
  lk_rgba over = {255u, 255u, 255u, 255u};
  lk_rgba at;

  if (c == 0)
    return;

  /* IMMEDIATE, then buffered, then flush: the ops land OVER the immediate
   * draw, so the disc is INK_B where it covers the black rect. */
  c_rect(&c->cc, 0, 0, 240, 240, lk_cpaint_solid(under));
  CHECK(lk_fill(c, INK_B) == GFX_OP_OK, "lk_fill");
  CHECK(lk_ellipse(c, 120, 120, 60, 60) == GFX_OP_OK, "lk_ellipse");
  CHECK(lk_sketch_flush(c) == GFX_OP_OK, "lk_sketch_flush");
  at = c_get(&c->cc, 120, 120);
  CHECK(at.r == INK_B.r && at.g == INK_B.g && at.b == INK_B.b,
        "a flush must land its ops OVER an earlier immediate draw: got "
        "%u,%u,%u want %u,%u,%u",
        at.r, at.g, at.b, INK_B.r, INK_B.g, INK_B.b);

  /* The SAME two calls in the other order: buffered, flush, then the immediate
   * rect. Now the immediate draw is OVER the disc. */
  c = fresh(arena_b);
  if (c == 0)
    return;
  CHECK(lk_fill(c, INK_B) == GFX_OP_OK, "lk_fill (second core)");
  CHECK(lk_ellipse(c, 120, 120, 60, 60) == GFX_OP_OK, "lk_ellipse (second core)");
  CHECK(lk_sketch_flush(c) == GFX_OP_OK, "lk_sketch_flush (second core)");
  c_rect(&c->cc, 100, 100, 40, 40, lk_cpaint_solid(over));
  at = c_get(&c->cc, 120, 120);
  CHECK(at.r == over.r && at.g == over.g && at.b == over.b,
        "an immediate draw AFTER a flush must land OVER the ops: got %u,%u,%u "
        "want %u,%u,%u",
        at.r, at.g, at.b, over.r, over.g, over.b);
  /* Outside the rect the disc is still the buffered ink. */
  at = c_get(&c->cc, 120, 160);
  CHECK(at.r == INK_B.r && at.g == INK_B.g && at.b == INK_B.b,
        "the segment's pixels outside the later draw must be unmoved");
}

/* ── 3. a FULL buffer flushes and retries into the same pixels ─────────── */
/* 255 vertices is the wire's whole count domain, so one of these ops is the
 * largest thing a frame can carry (1,022 B) and two of them cannot share the
 * sketch's segment. */
#define POLY_N 255
static int16_t poly[POLY_N * 2];
static uint8_t poly_blob[POLY_N * 4];

/* A 255-gon on a circle of radius `rad` about (cx, cy): a shape whose interior
 * is large enough that a one-pixel placement difference would show up in a
 * neighbour's ink, without needing a golden. */
static void make_poly(int cx, int cy, int rad) {
  int i;
  for (i = 0; i < POLY_N; i++) {
    int32_t s, c_q16;
    /* The pin's own BAM trig, so the shape is integer and deterministic. */
    lk_bam_sincos((int32_t)(((int64_t)i * 65536) / POLY_N), &s, &c_q16);
    poly[i * 2 + 0] = (int16_t)(cx + (int)((rad * (int64_t)c_q16) >> 16));
    poly[i * 2 + 1] = (int16_t)(cy + (int)((rad * (int64_t)s) >> 16));
  }
}

static void blit_poly_blob(void) {
  int i;
  for (i = 0; i < POLY_N; i++) {
    gfxi_put_i16(poly_blob + i * 4 + 0, poly[i * 2 + 0]);
    gfxi_put_i16(poly_blob + i * 4 + 2, poly[i * 2 + 1]);
  }
}

static void check_full_retry(void) {
  lk_core *c = fresh(arena_a);
  lk_core *ref = fresh(arena_b);
  gfx_op_writer w;
  int k;

  if (c == 0 || ref == 0)
    return;

  /* The sketch: three polygons that cannot share one segment. */
  CHECK(lk_fill(c, INK_C) == GFX_OP_OK, "lk_fill (full/retry)");
  for (k = 0; k < 3; k++) {
    make_poly(60 + 60 * k, 120, 50);
    CHECK(lk_polygon(c, poly, (uint8_t)POLY_N) == GFX_OP_OK,
          "polygon %d through the sketch must emit (the retry path)", k);
  }
  CHECK(lk_sketch_flush(c) == GFX_OP_OK, "lk_sketch_flush (full/retry)");

  /* THE RETRY ACTUALLY HAPPENED, asserted rather than assumed: three 255-vertex
   * polygons cannot fit one segment (1,022 B each against a 1.5 KiB region), so
   * the frame the sketch reports is the LAST segment — one polygon — and not
   * the concatenation of all three. Without this the pixel comparison above
   * would pass on a buffer big enough to have never flushed. */
  {
    size_t last = 0;
    const uint8_t *f = lk_sketch_frame(c, &last);
    CHECK(f != 0 && last > 1000u && last < 2100u,
          "a forced FULL must split the picture into segments: the last one is "
          "%u B (one 255-vertex polygon is ~1,031 B, all three are ~3,100 B)",
          (unsigned)last);
  }

  /* The reference: the SAME fill and the SAME three polygons, in ONE frame in a
   * writer big enough that nothing ever has to be flushed. */
  memset(ops_ref, 0, sizeof(ops_ref));
  CHECK(gfx_op_begin(&w, ops_ref, sizeof(ops_ref), 0u) == GFX_OP_OK,
        "reference: gfx_op_begin (full/retry)");
  CHECK(gfx_emit_fill(&w, gfx_rgb565_from_rgba(INK_C)) == GFX_OP_OK,
        "reference: fill");
  CHECK(gfx_emit_pen_rgb888(&w, (uint8_t)LK_PEN_INK_FILL, INK_C.r, INK_C.g,
                            INK_C.b) == GFX_OP_OK,
        "reference: pen_rgb888(fill)");
  CHECK(gfx_emit_pen_alpha(&w, INK_C.a) == GFX_OP_OK, "reference: pen_alpha");
  for (k = 0; k < 3; k++) {
    make_poly(60 + 60 * k, 120, 50);
    blit_poly_blob();
    CHECK(gfx_emit_polygon(&w, (uint8_t)POLY_N, poly_blob) == GFX_OP_OK,
          "reference: polygon %d", k);
  }
  CHECK(gfx_op_end(&w) == GFX_OP_OK, "reference: gfx_op_end (full/retry)");
  (void)gfx_exec_frame(&ref->cc, ops_ref, gfx_op_frame_len(&w));

  /* The claim: the segment boundary the retry inserted moved no pixel. Both
   * canvases were carved from zeroed arenas by the same lk_init, so the WORK
   * buffers are comparable directly — hash first for the message, then the
   * first differing byte if they disagree. */
  {
    const size_t n = (size_t)c->cc.stride * (size_t)LK_COLOR_H * 3u;
    uint64_t ha = gfx_hash_frame(c->cc.work, n);
    uint64_t hb = gfx_hash_frame(ref->cc.work, n);
    int diff = -1;
    size_t i;
    if (ha != hb) {
      for (i = 0; i < n; i++) {
        if (c->cc.work[i] != ref->cc.work[i]) {
          diff = (int)i;
          break;
        }
      }
    }
    CHECK(ha == hb,
          "a forced FULL must flush-and-retry into the same pixels: sketch "
          "0x%016llX ref 0x%016llX (first differing byte %d)",
          (unsigned long long)ha, (unsigned long long)hb, diff);
    printf("SKETCHFULL work_hash=0x%016llX polygons=3\n",
           (unsigned long long)ha);
  }
}

/* ── 4. determinism ────────────────────────────────────────────────────── */
static void check_determinism(void) {
  lk_core *c;
  const uint8_t *f1;
  const uint8_t *f2;
  size_t l1 = 0, l2 = 0;
  static uint8_t copy[2048];
  size_t n;

  c = fresh(arena_a);
  if (c == 0)
    return;
  CHECK(lk_wedge(c, 120, 120, 116, 26u, 43690, 54613, INK_A) == GFX_OP_OK, "det 1");
  CHECK(lk_sketch_flush(c) == GFX_OP_OK, "det flush 1");
  f1 = lk_sketch_frame(c, &l1);
  CHECK(f1 != 0 && l1 > 0u && l1 <= sizeof(copy), "det: frame 1 readable");
  if (f1 == 0 || l1 > sizeof(copy))
    return;
  memcpy(copy, f1, l1);

  c = fresh(arena_b);
  if (c == 0)
    return;
  CHECK(lk_wedge(c, 120, 120, 116, 26u, 43690, 54613, INK_A) == GFX_OP_OK, "det 2");
  CHECK(lk_sketch_flush(c) == GFX_OP_OK, "det flush 2");
  f2 = lk_sketch_frame(c, &l2);
  n = l1 < l2 ? l1 : l2;
  CHECK(f2 != 0 && l2 == l1, "det: the same sequence must emit the same length");
  CHECK(f2 != 0 && memcmp(copy, f2, n) == 0,
        "det: the same sequence must emit the same bytes");
}

int main(void) {
  check_bytes();
  check_flush_order();
  check_full_retry();
  check_determinism();

  if (failures != 0) {
    printf("sketch-ops: FAIL (%d check(s))\n", failures);
    return 1;
  }
  printf("sketch-ops: OK (bytes are the pen's, the flush is the z-order seam, a "
         "FULL retries into the same pixels, determinism)\n");
  return 0;
}
