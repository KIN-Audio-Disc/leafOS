/* test_core.c — determinism + stub-contract runner (LEAFOS S2, UI stubbed).
 *
 * Prints one `SCENE <name> frame=<hex16> dirty_lines=<n> gfx_ops=<n>
 * touched_pixels=<n>` line per core scene (raw RGB222 FNV-1a over the
 * 57600-byte fb) for the Node wrapper to parse. Visual goldens are
 * SUSPENDED while the UX designer rebuilds the UI from a p5.js prototype
 * (all layers draw nothing, so every frame is blank): no committed hashes
 * live here anymore. What remains has teeth — two-buffer determinism (D5),
 * transfer invariants, host-shim parsing, the save contract, and the stub
 * contract itself (stubbed mappings change nothing observable). Exit
 * non-zero on any failure. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gyrfalcon_color.h"
#include "scenes_core.h"
#include "sim_input.h"
#include "cd.h"

/* Two full core arenas (struct + work + fb, see LK_CORE_ARENA_BYTES). */
static uint8_t g_arena1[LK_CORE_ARENA_BYTES];
static uint8_t g_arena2[LK_CORE_ARENA_BYTES];
static uint8_t g_blob[64];
static int g_failures = 0;

/* ASan detection, both spellings (clang feature test first): the fast-forward
 * proof below poisons the rows a cover must never read, and only an ASan build
 * can make that read fatal. Without ASan the block still runs, but its
 * guarantee is only "no crash" — the printed line says which it was. */
#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define LK_TEST_ASAN 1
#endif
#endif
#if defined(__SANITIZE_ADDRESS__) && !defined(LK_TEST_ASAN)
#define LK_TEST_ASAN 1
#endif
#ifndef LK_TEST_ASAN
#define LK_TEST_ASAN 0
#endif
#if LK_TEST_ASAN
extern void __asan_poison_memory_region(void const volatile *addr, size_t size);
extern void __asan_unpoison_memory_region(void const volatile *addr,
                                          size_t size);
#endif

/* ── Cover art (P1.2) fixtures ───────────────────────────────────────────
 *
 * A 240x240 RGB222 cover is 57,600 B and the core's arena headroom is
 * ~13 KiB, so the cover NEVER enters core state: the core holds a pointer
 * and two ints and blits in place. Fixtures are file-scope so no 57 KB stack
 * frame exists under ASan. */
static uint8_t g_cover[240 * 240];
/* A guard-padded source for the fast-forward proof: the cover is bound at
 * +48000 (row 200), and the 200 rows BELOW it are poisoned under ASan. */
static uint8_t g_cover_pad[48000 + 240 * 240];

/* A recognisable, position-dependent pattern; low 6 bits only (bits 7..6 are
 * reserved in the RGB222 source byte and ignored by c_image). */
static void cover_fill(void) {
  int x, y;
  for (y = 0; y < 240; y++) {
    for (x = 0; x < 240; x++) {
      unsigned r = ((unsigned)x >> 5) & 3u;
      unsigned g = ((unsigned)y >> 5) & 3u;
      unsigned b = (((unsigned)x >> 3) ^ ((unsigned)y >> 3)) & 3u;
      g_cover[y * 240 + x] = (uint8_t)((r << 4) | (g << 2) | b);
    }
  }
}

/* Expected packed byte for one blitted source byte — DERIVED, not copied from
 * a run: c_image expands each 2-bit channel with lk_rgba_from222
 * (channel * 85, i.e. one of {0, 85, 170, 255}) and composites it opaque;
 * every one of those is an EXACT quantiser level (v*3 % 255 == 0) and the
 * ordered-dither path snaps exact levels, so the packed frame byte equals the
 * source byte's low six bits wherever the round aperture admits the pixel. */
static uint8_t cover_expect(uint8_t src_byte) {
  return (uint8_t)(src_byte & 0x3Fu);
}

/* The 14 frame hashes this tree prints with nothing bound. The HOME screens
 * on the pie (boot/idle/rotate/tap/polar_enable) are the radial composition;
 * LIBRARY/NOWPLAY/save/roundtrip still have no painted body and are the one
 * backdrop hash. The two CD rows switch the menu off (the face is the whole
 * picture). The two CD rows are skipped under LK_CD_PERTURB: that run is the
 * parity gate's negative control and is REQUIRED to move them.
 *
 * RE-MEASURED 2026-10-31 (v0.9.0) for two deliberate frame changes, in the
 * same pass as the wasm pin:
 *   - the backdrop is a SOLID background token (the old `lk_cpaint_gradient`
 *     wash is gone), which moves every row — including the LIBRARY/backdrop
 *     hash and both CD scenes;
 *   - the selected sector and the selected bezel tick are the device ACCENT
 *     token instead of the fixed #FF5E00, which moves the HOME and polar rows
 *     (the accent is blue in the default profile).
 * The values are the runner's own printout, not hand-computed: re-pin by
 * running `build/leafos-core-tests` and copying SCENE/POLAR, never by
 * arithmetic. */
static const uint64_t k_unbound_core[10] = {
    0x5212df867fdfb8abull, /* boot (pie, item 0, accent selection) */
    0x5212df867fdfb8abull, /* idle_60 */
    0x5212df867fdfb8abull, /* rotate_cw (fixed; a full turn returns) */
    0x5212df867fdfb8abull, /* rotate_seam (fixed; +5 steps does not reselect) */
    0x5212df867fdfb8abull, /* tap_toggle (PLAY -> PAUSE -> PLAY) */
    0xe64d5c93f6cd3725ull, /* to_library (body still stubbed; solid backdrop) */
    0xe64d5c93f6cd3725ull, /* nowplay (body still stubbed) */
    0xe64d5c93f6cd3725ull, /* save_roundtrip (menu off; solid backdrop) */
    0x71a608c5f3b6cf11ull, /* cd_hover (menu off; solid backdrop) */
    0xe0b1b495ac730453ull, /* cd_spin (menu off; solid backdrop) */
};
static const uint64_t k_unbound_polar[4] = {
    0x5212df867fdfb8abull, /* polar_enable (pie, settled) */
    0xbe8ffa9256ce00a4ull, /* polar_rotate (fixed sectors; selection only) */
    0xbe8ffa9256ce00a4ull, /* polar_settle (same picture) */
    0xe64d5c93f6cd3725ull, /* polar_roundtrip (menu off; solid backdrop) */
};
static const int k_core_scene_cd[10] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1};

#define CHECK(cond, msg)                                                       \
  do {                                                                         \
    if (!(cond)) {                                                             \
      printf("CHECK FAILED: %s\n", (msg));                                     \
      g_failures++;                                                            \
    }                                                                          \
  } while (0)

/* CRC-32 (reflected, poly 0xEDB88320) — the construction src/save.c seals
 * blobs with, reimplemented here so a crafted blob can be re-sealed after
 * mutation and then load (or refuse) for the intended reason rather than
 * for a stale checksum. The core does not export it. */
static uint32_t crc_ref(uint32_t crc, const uint8_t *buf, size_t n) {
  size_t i;
  int k;
  for (i = 0; i < n; i++) {
    crc ^= buf[i];
    for (k = 0; k < 8; k++)
      crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
  }
  return crc;
}

/* Re-seal an LK01 blob: crc over [0, len) written little-endian at len. */
static void seal_blob(uint8_t *p, size_t len) {
  uint32_t crc = crc_ref(0xFFFFFFFFu, p, len) ^ 0xFFFFFFFFu;
  p[len + 0u] = (uint8_t)(crc & 0xFFu);
  p[len + 1u] = (uint8_t)((crc >> 8) & 0xFFu);
  p[len + 2u] = (uint8_t)((crc >> 16) & 0xFFu);
  p[len + 3u] = (uint8_t)((crc >> 24) & 0xFFu);
}

static void report(int idx) {
  lk_core *c = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
  gfx_stats s;
  uint64_t h;
  CHECK(c != 0, "lk_init accepts the full arena");
  if (c == 0)
    return;
  core_scene_run(idx, c);
  h = lk_frame_hash(c);
  s = lk_frame_stats(c);
  printf("SCENE %s frame=0x%016llx dirty_lines=%d gfx_ops=%d "
         "touched_pixels=%d\n",
         core_scene_names[idx], (unsigned long long)h, s.dirty_lines, s.gfx_ops,
         s.touched_pixels);
  CHECK(s.panel_bytes == s.dirty_lines * LK_COLOR_STRIDE,
        "panel_bytes == dirty_lines*stride");
  CHECK(s.dirty_lines >= 0 && s.dirty_lines <= LK_COLOR_H,
        "dirty_lines within [0,240]");
  CHECK(s.touched_pixels >= 0, "touched_pixels non-negative");
  {
    const lk_cost *k = lk_cost(c);
    CHECK(k != 0, "cost report exists");
    if (k != 0) {
      CHECK(k->panel_bytes == s.dirty_lines * LK_COLOR_STRIDE,
            "cost panel_bytes == lines*stride");
      CHECK(k->audio_margin > 0, "audio headroom never negative");
    }
  }
}

/* TEST 1 — UNBOUND = UNCHANGED (the regression guard).
 *
 * Run every committed scene with NOTHING bound and require the frame hash to
 * equal what this tree shipped before cover art existed, plus that two
 * independent cores agree. This is the hard "additive" requirement: an
 * unbound lk_draw must not touch the canvas beyond the pre-existing wash and
 * layers. CD rows are exempt under the negative-control build. */
static void check_unbound_baseline(int perturb) {
  int i;
  int matched = 0;
  int expected = 0;
  for (i = 0; i < core_scene_total; i++) {
    lk_core *a = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
    lk_core *b = lk_init(g_arena2, sizeof(g_arena2), &LK_PROFILE_KIN_BASE);
    uint64_t ha;
    CHECK(a != 0 && b != 0, "both arenas init for the unbound baseline");
    if (a == 0 || b == 0)
      continue;
    core_scene_run(i, a);
    core_scene_run(i, b);
    ha = lk_frame_hash(a);
    CHECK(ha == lk_frame_hash(b), "unbound: two runs agree (D5)");
    if (k_core_scene_cd[i] != 0 && perturb != 0)
      continue;
    expected++;
    if (ha == k_unbound_core[i])
      matched++;
    else
      printf("  unbound baseline MISS %s got 0x%016llx want 0x%016llx\n",
             core_scene_names[i], (unsigned long long)ha,
             (unsigned long long)k_unbound_core[i]);
    CHECK(ha == k_unbound_core[i], "unbound frame matches the committed baseline");
  }
  for (i = 0; i < polar_scene_total; i++) {
    lk_core *a = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
    lk_core *b = lk_init(g_arena2, sizeof(g_arena2), &LK_PROFILE_KIN_BASE);
    uint64_t ha;
    CHECK(a != 0 && b != 0, "both arenas init for the unbound polar baseline");
    if (a == 0 || b == 0)
      continue;
    polar_scene_run(i, a);
    polar_scene_run(i, b);
    ha = lk_frame_hash(a);
    CHECK(ha == lk_frame_hash(b), "unbound polar: two runs agree (D5)");
    expected++;
    if (ha == k_unbound_polar[i])
      matched++;
    else
      printf("  unbound baseline MISS %s got 0x%016llx want 0x%016llx\n",
             polar_scene_names[i], (unsigned long long)ha,
             (unsigned long long)k_unbound_polar[i]);
    CHECK(ha == k_unbound_polar[i],
          "unbound polar frame matches the committed baseline");
  }
  printf("COVER unbound_baseline matched=%d expected=%d perturb=%d\n", matched,
         expected, perturb);
}

/* ── Text layout (docs/GLYPH_RUN.md) ──────────────────────────────────────
 *
 * The layout engine (src/text.c) turns a string + a metrics table into
 * positioned glyph runs. There is no font compiler in this tree yet, so the
 * table below is a FIXTURE in the SHAPE the compiler emits (PP Neue Montreal
 * Book: upm 1000, ascent 958, descent -242): its glyphs, the em dash's wide
 * advance, and a two-pair kern table (A+V, V+a) that the sorted search has to
 * choose between — plus a second record with NO kern table, because the real
 * face keeps its 2691 pairs in GPOS and a zero-pair face must pass through.
 * The generated table is bound by pointer: nothing in src/text.c changes.
 *
 * The fixture is ALSO the parity fixture: every glyph and kern is printed as a
 * TMETRIC/TGLYPH/TKERN line, and tests/leafos.test.mjs writes exactly those
 * numbers into the wasm module's linear memory. One table, two backends, no
 * second definition that could drift.
 *
 * Gate map (GLYPH_RUN §5):
 *   text-run-golden      TGOLDEN  (FNV-1a over the run bytes; pinned in node)
 *   text-run-kerning     TKERNCHK (A+V kerned vs a non-pair's plain sum)
 *   text-run-integer     TINTEGER (on-panel placements, plus no-wrap off-panel)
 *   text-run-rotate      TROTATE  (indices/advances held, placement moved)
 *   text-run-generation  TGEN     (relayout bumps, reads do not)
 *   text-run-parity      TLOG     (raw run bytes, replayed in wasm by node)
 */
static const sepia_glyph_t k_font_glyphs[] = {
    /* codepoint, adv_fu, bear_x_fu, bear_y_fu, atlas_x, atlas_y, w_px, h_px,
     * atlas_index, flags, reserved — the 16 B record the font compiler emits
     * (PP Neue Montreal Book, upm 1000, ascent 958, descent -242), narrowed to
     * what LAYOUT reads (its cells are zero: this fixture measures advances,
     * not pixels — the raster gates use their own synthetic table).
     * atlas_index is the position in the atlas descriptor's glyph array, which
     * is ordered by ASCENDING CODEPOINT — so this array is sorted by codepoint
     * and the indices run 0..17 in order. A generated header drops in as is.
     * The em dash (U+2014) is the WIDE glyph: adv 1081 makes the §3 numerator
     * exceed int32 at em 32, which is the overflow this fixture exists to
     * catch (see the em-dash case below). */
    {32u, 260, 0, 0, 0, 0, 0, 0, 0u, 0u, 0u},        /* space  */
    {65u, 640, 10, -714, 0, 0, 0, 0, 1u, 1u, 0u},    /* A      */
    {66u, 620, 45, -714, 0, 0, 0, 0, 2u, 1u, 0u},    /* B      */
    {67u, 660, 30, -714, 0, 0, 0, 0, 3u, 1u, 0u},    /* C      */
    {69u, 560, 45, -714, 0, 0, 0, 0, 4u, 1u, 0u},    /* E      */
    {76u, 540, 45, -714, 0, 0, 0, 0, 5u, 1u, 0u},    /* L      */
    {79u, 700, 25, -714, 0, 0, 0, 0, 6u, 1u, 0u},    /* O      */
    {83u, 600, 30, -714, 0, 0, 0, 0, 7u, 1u, 0u},    /* S      */
    {86u, 620, 8, -714, 0, 0, 0, 0, 8u, 1u, 0u},     /* V      */
    {87u, 900, 10, -714, 0, 0, 0, 0, 9u, 1u, 0u},    /* W      */
    {97u, 540, 30, -517, 0, 0, 0, 0, 10u, 1u, 0u},   /* a      */
    {101u, 530, 30, -517, 0, 0, 0, 0, 11u, 1u, 0u},  /* e      */
    {105u, 250, 20, -730, 0, 0, 0, 0, 12u, 1u, 0u},  /* i      */
    {108u, 250, 20, -730, 0, 0, 0, 0, 13u, 1u, 0u},  /* l      */
    {110u, 570, 30, -517, 0, 0, 0, 0, 14u, 1u, 0u},  /* n      */
    {111u, 570, 30, -517, 0, 0, 0, 0, 15u, 1u, 0u},  /* o      */
    {118u, 530, 8, -517, 0, 0, 0, 0, 16u, 1u, 0u},   /* v      */
    {8212u, 1081, 0, -494, 0, 0, 0, 0, 17u, 1u, 0u}  /* em dash U+2014 */
};

/* Sorted by (left << 16 | right) — the search key src/text.c builds. A KERN
 * table is optional in the artefact (the real face has none: its kerning is
 * GPOS), so the fixture carries two pairs to exercise the search AND a second
 * font record below carries none, to exercise the pass-through. */
static const sepia_kern_t k_font_kerns[] = {
    {65u, 86u, -40}, /* A V: the classic clash pair */
    {86u, 97u, -30}, /* V a */
};

static const sepia_font_t k_font = {
    k_font_glyphs,
    k_font_kerns,
    (uint32_t)(sizeof(k_font_glyphs) / sizeof(k_font_glyphs[0])),
    (uint32_t)(sizeof(k_font_kerns) / sizeof(k_font_kerns[0])),
    1000, /* upm: the real face's design grid — the one divisor */
    958,  /* ascender_fu, above the baseline */
    -242, /* descender_fu, below it */
    0,    /* linegap_fu */
    1024, /* pxrange_q8: MSDF range 4 px (the sampler's) */
    32,   /* bake_px: the atlas' em size (the sampler's divisor) */
    {0, 0, 0} /* reserved */
};

/* The same face with NO kern table at all: a legal shape (GPOS faces emit one
 * after baking, but a face with no pairs is just a count of 0), which must lay
 * out exactly as the plain sums and must never dereference a NULL array. */
static const sepia_font_t k_font_nokern = {
    k_font_glyphs,
    0,
    (uint32_t)(sizeof(k_font_glyphs) / sizeof(k_font_glyphs[0])),
    0,
    1000,
    958,
    -242,
    0,
    1024,
    32,
    {0, 0, 0}
};

/* FNV-1a 64 over the RAW run bytes: the parity hash of GLYPH_RUN §3. */
static uint64_t text_hash_runs(const lk_core *c) {
  const lk_glyph_run_t *r = lk_text_runs(c);
  int n = lk_text_run_count(c);
  const uint8_t *p = (const uint8_t *)(const void *)r;
  size_t nbytes = (size_t)n * sizeof(lk_glyph_run_t);
  uint64_t h = 14695981039346656037ull;
  size_t i;
  if (r == 0)
    return h;
  for (i = 0; i < nbytes; i++) {
    h ^= (uint64_t)p[i];
    h *= 1099511628211ull;
  }
  return h;
}

static void text_hex_into(char *dst, const uint8_t *p, size_t n) {
  static const char k_nib[16] = {'0', '1', '2', '3', '4', '5', '6', '7',
                                 '8', '9', 'a', 'b', 'c', 'd', 'e', 'f'};
  size_t i;
  for (i = 0; i < n; i++) {
    dst[2 * i] = k_nib[(p[i] >> 4) & 0x0Fu];
    dst[2 * i + 1] = k_nib[p[i] & 0x0Fu];
  }
  dst[2 * n] = '\0';
}

/* Copy the current run array out, so a second layout cannot overwrite the
 * thing under test. Returns the count (0 on a NULL core / NULL runs). */
static int text_snap(const lk_core *c, lk_glyph_run_t *dst) {
  const lk_glyph_run_t *r = lk_text_runs(c);
  int n = lk_text_run_count(c);
  int i;
  if (r == 0 || n < 0)
    return 0;
  for (i = 0; i < n; i++)
    dst[i] = r[i];
  return n;
}

static void check_text_layout(void) {
  enum { RUNBYTES = (int)sizeof(lk_glyph_run_t) };
  static lk_glyph_run_t snap0[LK_TEXT_MAX_RUNS];
  static lk_glyph_run_t snap1[LK_TEXT_MAX_RUNS];
  static char hstr[2 * 64 + 1];
  static char hruns[2 * LK_TEXT_MAX_RUNS * (int)sizeof(lk_glyph_run_t) + 1];
  lk_core *c;
  int n;
  int i;
  uint32_t g1;
  uint32_t g2;
  uint64_t hgold;

  c = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
  CHECK(c != 0, "arena init for text layout");
  if (c == 0)
    return;

  /* The arena arithmetic this change has to keep alive: lk_core (run array
   * included) + work + fb must still fit LK_CORE_ARENA_BYTES, which
   * src/draw.c static-asserts. Printed so the headroom is reportable. */
  printf("TEXT headroom=%d sizeof_core=%d run_cap=%d run_bytes=%d "
         "arena=%d\n",
         (int)((size_t)LK_CORE_ARENA_BYTES - sizeof(lk_core) -
               (size_t)LK_COLOR_WORK_BYTES - (size_t)LK_COLOR_FB_BYTES),
         (int)sizeof(lk_core), (int)LK_TEXT_MAX_RUNS,
         (int)(LK_TEXT_MAX_RUNS * (int)sizeof(lk_glyph_run_t)),
         (int)LK_CORE_ARENA_BYTES);

  /* The fixture, announced: node writes these numbers into wasm memory. */
  printf("TMETRIC upm=%d nglyph=%u nkern=%u ascender=%d descender=%d "
         "pxrange=%d bake=%d linegap=%d stride=%d\n",
         (int)k_font.upm, (unsigned)k_font.glyph_count,
         (unsigned)k_font.kern_count, (int)k_font.ascender_fu,
         (int)k_font.descender_fu, (int)k_font.pxrange_q8,
         (int)k_font.bake_px, (int)k_font.linegap_fu,
         (int)sizeof(sepia_glyph_t));
  for (i = 0; i < (int)k_font.glyph_count; i++)
    printf("TGLYPH cp=%u adv=%d bx=%d by=%d ax=%d ay=%d w=%d h=%d atlas=%u "
           "fl=%u\n",
           (unsigned)k_font_glyphs[i].codepoint,
           (int)k_font_glyphs[i].adv_fu, (int)k_font_glyphs[i].bear_x_fu,
           (int)k_font_glyphs[i].bear_y_fu, (int)k_font_glyphs[i].atlas_x,
           (int)k_font_glyphs[i].atlas_y, (int)k_font_glyphs[i].w_px,
           (int)k_font_glyphs[i].h_px,
           (unsigned)k_font_glyphs[i].atlas_index,
           (unsigned)k_font_glyphs[i].flags);
  for (i = 0; i < (int)k_font.kern_count; i++)
    printf("TKERN l=%u r=%u adv=%d\n", (unsigned)k_font_kerns[i].left_cp,
           (unsigned)k_font_kerns[i].right_cp, (int)k_font_kerns[i].kern_fu);

  /* ── NO METRICS, NO RUNS (never a guess) ── */
  {
    lk_core *u = lk_init(g_arena2, sizeof(g_arena2), &LK_PROFILE_KIN_BASE);
    CHECK(u != 0, "second arena init for the unbound-metrics check");
    if (u != 0) {
      uint64_t h0 = lk_frame_hash(u);
      int r1 = lk_text_layout(u, "AV Wave", 7, 12, 180, 24, 0u, 3u);
      int r2;
      CHECK(r1 == 0, "an unbound core lays out 0 runs");
      CHECK(lk_text_run_count(u) == 0, "an unbound core leaves the count at 0");
      CHECK(lk_frame_hash(u) == h0,
            "layout draws NOTHING: the frame is byte-identical");
      lk_text_bind_metrics(u, 0);
      r2 = lk_text_layout(u, "AV Wave", 7, 12, 180, 24, 0u, 3u);
      CHECK(r2 == 0, "binding NULL unbinds: still 0 runs");
      /* Bind rejections leave the previous binding untouched. */
      {
        sepia_font_t bad = k_font;
        bad.upm = 0;
        lk_text_bind_metrics(u, &bad);
        CHECK(u->text_metrics == 0, "upm == 0 is rejected (the one divisor)");
        lk_text_bind_metrics(u, &k_font);
        CHECK(u->text_metrics == &k_font, "the fixture binds");
        bad = k_font;
        bad.upm = -2048;
        lk_text_bind_metrics(u, &bad);
        CHECK(u->text_metrics == &k_font,
              "a negative upm is rejected and the binding survives");
        /* The upper bound is a REFUSAL, not a clamp: above LK_TEXT_UPM_MAX one
         * font unit is finer than a Q16 quantum, so the conversion would drop
         * real advance instead of reporting it. */
        bad = k_font;
        bad.upm = LK_TEXT_UPM_MAX + 1;
        lk_text_bind_metrics(u, &bad);
        CHECK(u->text_metrics == &k_font,
              "an upm above the Q16 bound is rejected and the binding survives");
        bad.upm = LK_TEXT_UPM_MAX;
        lk_text_bind_metrics(u, &bad);
        CHECK(u->text_metrics != 0 && u->text_metrics != &k_font,
              "the finest representable upm is accepted");
        lk_text_bind_metrics(u, &k_font);
        CHECK(u->text_metrics == &k_font, "the fixture binds again");
        bad = k_font;
        bad.kerns = 0; /* count without an array */
        lk_text_bind_metrics(u, &bad);
        CHECK(u->text_metrics == &k_font,
              "a kern count with a NULL array is rejected");
        bad = k_font;
        bad.glyphs = 0;
        lk_text_bind_metrics(u, &bad);
        CHECK(u->text_metrics == &k_font,
              "a glyph count with a NULL array is rejected");
        /* Out-of-range em is refused, not clamped: em_q8 is the authority. */
        CHECK(lk_text_layout(u, "AV", 2, 10, 10, 0, 0u, 1u) == 0,
              "em 0 lays out nothing");
        CHECK(lk_text_layout(u, "AV", 2, 10, 10, LK_TEXT_EM_PX_MAX + 1, 0u,
                             1u) == 0,
              "an em that cannot fit em_q8 lays out nothing");
        printf("TEXTUNBOUND runs=%d\n", lk_text_run_count(u));
      }
    }
  }

  lk_text_bind_metrics(c, &k_font);
  CHECK(c->text_metrics == &k_font, "the fixture binds on the main core");
  CHECK(lk_text_generation(c) == 1u, "bind bumps the generation");

  /* ── gate: text-run-golden ── */
  n = lk_text_layout(c, "AV Wave", 7, 12, 180, 32, 0u, 3u);
  CHECK(n == 7, "the golden string lays out 7 runs");
  CHECK(lk_text_run_count(c) == n, "run count matches the return value");
  for (i = 0; i < n; i++) {
    const lk_glyph_run_t *r = lk_text_runs(c);
    printf("TPOS i=%d atlas=%u x=%d y=%d fx=%u fy=%u angle=%u em_q8=%u "
           "color=%u flags=%u\n",
           i, (unsigned)r[i].atlas_index, (int)r[i].x, (int)r[i].y,
           (unsigned)r[i].frac_x, (unsigned)r[i].frac_y,
           (unsigned)r[i].angle_bam16, (unsigned)r[i].em_q8,
           (unsigned)r[i].color, (unsigned)r[i].flags);
  }
  hgold = text_hash_runs(c);
  text_hex_into(hstr, (const uint8_t *)"AV Wave", 7u);
  printf("TGOLDEN str=%s em=32 x=12 y=180 ang=0 col=3 runs=%d "
         "hash=0x%016llx\n",
         hstr, n, (unsigned long long)hgold);

  /* ── gate: text-run-kerning ──
   * At upm 1000 and em 200 (of a 255 px ceiling) the kern is a whole pixel of
   * advance: A+V kerns by -40 fu (= -8 px at 200/1000), so V's pen is
   * trunc((640-40)*200/1000) = 120 px from A's, against trunc(640*200/1000) =
   * 128 px for a pair the table does not name (A+O). The expected values are
   * DERIVED here, not read back from the engine. */
  {
    lk_glyph_run_t av[LK_TEXT_MAX_RUNS];
    lk_glyph_run_t ao[LK_TEXT_MAX_RUNS];
    int nav = 0;
    int nao = 0;
    int adv_kerned = -1;
    int adv_plain = -1;
    CHECK(lk_text_layout(c, "AV", 2, 0, 100, 200, 0u, 1u) == 2,
          "AV lays out 2 runs");
    nav = text_snap(c, av);
    CHECK(lk_text_layout(c, "AO", 2, 0, 100, 200, 0u, 1u) == 2,
          "AO lays out 2 runs");
    nao = text_snap(c, ao);
    if (nav == 2 && nao == 2) {
      adv_kerned = (int)av[1].x - (int)av[0].x;
      adv_plain = (int)ao[1].x - (int)ao[0].x;
    }
    CHECK(adv_kerned == (640 - 40) * 200 / 1000,
          "AV advances by adv(A)+kern (derived: (640-40)*200/1000 == 120)");
    CHECK(adv_plain == 640 * 200 / 1000,
          "a non-pair advances by the plain sum (640*200/1000 == 128)");
    CHECK(adv_kerned < adv_plain, "the A+V kern actually pulls the pair in");
    printf("TKERNCHK pair=AV kerned=%d plain=%d kern_fu=%d nonpair=AO "
           "nonpair_adv=%d\n",
           adv_kerned, adv_plain, -40, adv_plain);
  }

  /* ── a face with NO kern table is a pass-through, not an error ──
   * The real face carries no `kern` table (its 2691 pairs live in GPOS), so a
   * count of 0 with a NULL array has to be the ordinary case: same glyphs,
   * same advances, no dereference. */
  {
    lk_core *u = lk_init(g_arena2, sizeof(g_arena2), &LK_PROFILE_KIN_BASE);
    CHECK(u != 0, "arena init for the no-kern pass-through");
    if (u != 0) {
      lk_glyph_run_t nk[LK_TEXT_MAX_RUNS];
      int nn = 0;
      int d = -1;
      lk_text_bind_metrics(u, &k_font_nokern);
      CHECK(u->text_metrics == &k_font_nokern, "a face with no kerns binds");
      CHECK(lk_text_layout(u, "Va", 2, 0, 100, 200, 0u, 1u) == 2,
            "Va lays out 2 runs with no kern table");
      nn = text_snap(u, nk);
      if (nn == 2)
        d = (int)nk[1].x - (int)nk[0].x;
      CHECK(d == 620 * 200 / 1000,
            "with no kern table V advances by the plain sum (620*200/1000)");
      printf("TEXTNOKERN nkern=0 adv=%d plain=%d\n", d, 620 * 200 / 1000);
    }
  }

  /* ── the §3 OVERFLOW regression (the corrected conversion) ──
   * The font compiler's face: upm 1000, em dash adv 1081 fu. At em 32 the §3
   * numerator is 1081 * 32 * 65536 = 2,267,021,312, which EXCEEDS INT32_MAX
   * (2,147,483,647) — an int32 implementation of `fu * (em_px << 16)` wraps
   * and emits a garbage pen. The 64-bit form truncates to px_q16 = 2,267,021
   * (34.592 px), so the run after the em dash must sit exactly 34 whole pixels
   * right of the origin. That single position is the regression test. */
  {
    long long num = 1081LL * 32LL * 65536LL;
    long long q16 = num / 1000LL;
    CHECK(num == 2267021312LL, "the em-dash numerator is 2,267,021,312");
    CHECK(num > 2147483647LL, "that numerator overflows int32 (the bug)");
    CHECK(q16 == 2267021LL, "64-bit truncation gives px_q16 2,267,021");
    CHECK(q16 / 65536LL == 34LL, "px_q16 2,267,021 is 34 whole pixels");
    n = lk_text_layout(c, "\xe2\x80\x94" "A", 4, 10, 100, 32, 0u, 1u);
    CHECK(n == 2, "the em dash and A lay out 2 runs");
    CHECK(n == 2 && lk_text_runs(c)[1].x == 10 + 34,
          "the glyph after the em dash sits 34 px along, not a wrapped pen");
    printf("TEXTEMDASH fu=1081 em=32 num=2267021312 px_q16=2267021 px=34 "
           "overflows_int32=1\n");
  }

  /* ── gate: text-run-integer ── */
  {
    const lk_glyph_run_t *r;
    int in_panel = 1;
    int monotone = 1;
    int past_edge = 0;
    n = lk_text_layout(c, "AV Wave", 7, 12, 180, 32, 0u, 3u);
    r = lk_text_runs(c);
    for (i = 0; i < n; i++) {
      if (r[i].x < 0 || r[i].x >= LK_COLOR_W || r[i].y < 0 ||
          r[i].y >= LK_COLOR_H)
        in_panel = 0;
      if (r[i].flags != 0u || r[i].em_q8 != (uint16_t)(32 * 256))
        in_panel = 0;
    }
    printf("TINTEGER case=golden runs=%d in_panel=%d\n", n, in_panel);
    CHECK(in_panel, "every golden run is inside the panel, flags 0, em_q8 set");

    /* The SAME string placed so its tail runs off the right edge: layout must
     * emit every run (the BACKEND clips) and must never wrap a position. */
    n = lk_text_layout(c, "AV Wave", 7, 200, 180, 32, 0u, 3u);
    r = lk_text_runs(c);
    for (i = 0; i < n; i++) {
      if (r[i].x < 0)
        monotone = 0;
      if (i > 0 && r[i].x <= r[i - 1].x)
        monotone = 0;
      if (r[i].x >= LK_COLOR_W)
        past_edge = 1;
    }
    printf("TINTEGER case=offpanel runs=%d in_panel=0 monotone=%d "
           "past_edge=%d\n",
           n, monotone, past_edge);
    CHECK(n == 7, "an off-panel placement still emits every run");
    CHECK(monotone, "off-panel x values stay ordered and non-negative");
    CHECK(past_edge, "layout does NOT clip: a run past 240 is the backend's");
    CHECK(r != 0 && r[n - 1].x > 0, "the last run did not wrap negative");
  }

  /* ── gate: text-run-rotate ──
   * A quarter turn of the PLACEMENT about the text origin: same glyphs, same
   * advances, different positions. cos(16384) is exactly 0 in the committed
   * table, so every rotated run's x is the origin x, exactly — an assertion
   * with no tolerance in it. The advances survive as the y steps, which the
   * Q15-sampled table can move by at most 1 px. */
  {
    int n0;
    int nr;
    int same_glyphs = 1;
    int moved = 0;
    int advances_ok = 1;
    int x_exact = 1;
    n0 = lk_text_layout(c, "AV Wave", 7, 12, 100, 32, 0u, 3u);
    n0 = text_snap(c, snap0);
    nr = lk_text_layout(c, "AV Wave", 7, 12, 100, 32, 16384u, 3u);
    nr = text_snap(c, snap1);
    CHECK(n0 == nr, "rotation changes no run count");
    for (i = 0; i < n0 && i < nr; i++) {
      if (snap0[i].atlas_index != snap1[i].atlas_index ||
          snap0[i].em_q8 != snap1[i].em_q8 ||
          snap0[i].color != snap1[i].color)
        same_glyphs = 0;
      if (snap0[i].x != snap1[i].x || snap0[i].y != snap1[i].y)
        moved = 1;
      if (snap1[i].x != 12)
        x_exact = 0;
      if (snap1[i].angle_bam16 != 16384u)
        same_glyphs = 0;
      if (i > 0) {
        int dx0 = (int)snap0[i].x - (int)snap0[i - 1].x;
        int dy1 = (int)snap1[i].y - (int)snap1[i - 1].y;
        int d = dx0 - dy1;
        if (d < 0)
          d = -d;
        if (d > 1)
          advances_ok = 0;
      }
    }
    CHECK(same_glyphs, "rotation keeps every glyph index, em and colour");
    CHECK(moved, "rotation moves the placement");
    CHECK(x_exact, "a quarter turn puts every run on the origin's x (cos==0)");
    CHECK(advances_ok, "rotation preserves each advance to within 1 px");
    printf("TROTATE runs=%d same_indices=%d moved=%d advances_ok=%d\n", nr,
           same_glyphs, moved, advances_ok);
    /* A full turn IS angle 0 (BAM16 is modular) — byte-identical runs. */
    lk_text_layout(c, "AV Wave", 7, 12, 100, 32, 0u, 3u);
    n = lk_text_layout(c, "AV Wave", 7, 100, 100, 32, 0u, 3u);
    n = text_snap(c, snap0);
    lk_text_layout(c, "AV Wave", 7, 100, 100, 32, 0u, 3u);
    {
      int same = 1;
      CHECK(n == text_snap(c, snap1), "a repeat layout has the same count");
      for (i = 0; i < n; i++) {
        const uint8_t *a = (const uint8_t *)(const void *)&snap0[i];
        const uint8_t *b = (const uint8_t *)(const void *)&snap1[i];
        int k;
        for (k = 0; k < RUNBYTES; k++)
          if (a[k] != b[k])
            same = 0;
      }
      CHECK(same, "relayout of the same input is byte-identical");
    }
  }

  /* ── the run cap: ALL OR NOTHING ── */
  {
    char big[LK_TEXT_MAX_RUNS + 8];
    int len = LK_TEXT_MAX_RUNS + 4; /* 4 runs past the cap */
    for (i = 0; i < len; i++)
      big[i] = 'A';
    n = lk_text_layout(c, big, len, 0, 100, 12, 0u, 1u);
    CHECK(n == 0, "a string past LK_TEXT_MAX_RUNS writes NO runs");
    CHECK(lk_text_run_count(c) == 0, "the overflow leaves the count at 0");
    printf("TEXTOVERFLOW len=%d runs=%d\n", len, n);
  }

  /* ── gate: text-run-generation ── */
  {
    uint32_t g0;
    uint32_t g_l1;
    uint32_t g_reads;
    uint32_t g_l2;
    int reads_changed = 0;
    (void)lk_text_layout(c, "AV", 2, 10, 120, 32, 0u, 1u);
    g0 = lk_text_generation(c);
    (void)lk_text_layout(c, "AV", 2, 10, 120, 32, 0u, 1u);
    g_l1 = lk_text_generation(c);
    CHECK(g_l1 == g0 + 1u, "a relayout bumps the generation, even unchanged");
    g_reads = g_l1;
    for (i = 0; i < 8; i++) {
      (void)lk_text_runs(c);
      (void)lk_text_run_count(c);
      if (lk_text_generation(c) != g_reads)
        reads_changed = 1;
    }
    CHECK(reads_changed == 0, "reads never bump the generation");
    (void)lk_text_layout(c, "AV", 2, 10, 120, 32, 0u, 2u);
    g_l2 = lk_text_generation(c);
    CHECK(g_l2 == g_l1 + 1u, "the next relayout bumps again");
    /* An unbind is a state change too: runs go stale the instant it happens. */
    lk_text_bind_metrics(c, 0);
    CHECK(lk_text_generation(c) == g_l2 + 1u, "an unbind bumps the generation");
    CHECK(lk_text_run_count(c) == 0, "an unbind empties the run array");
    printf("TGEN bind=1 base=%u layout1=%u reads=%u layout2=%u unbind=%u\n",
           (unsigned)g0, (unsigned)g_l1, (unsigned)g_reads, (unsigned)g_l2,
           (unsigned)lk_text_generation(c));
    lk_text_bind_metrics(c, &k_font);
    (void)g1;
    (void)g2;
  }
  g1 = lk_text_generation(c);

  /* ── gate: text-run-parity ──
   * One input log, replayed byte-for-byte by tests/leafos.test.mjs against the
   * wasm module (which binds the SAME TMETRIC/TGLYPH/TKERN table). Each line
   * carries the run bytes, so the comparison is over the parity surface, not
   * over a summary of it. */
  {
    static const struct {
      const char *s;
      int x, y, em;
      unsigned ang;
      unsigned col;
    } k_log[] = {
        {"AV Wave", 12, 180, 32, 0u, 3u},
        {"Va", 60, 100, 48, 0u, 1u},
        {"AV Wave", 12, 100, 32, 16384u, 3u},
        {"AV Wave", 12, 100, 32, 9000u, 2u},
        {"A\xc3\xa9 V", 40, 60, 40, 0u, 5u},
        {"\xe2\x80\x94" "A", 10, 40, 32, 0u, 4u},
        {"AV Wave", 12, 180, 32, 0u, 3u},
        {"AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA", 4, 60, 12, 0u, 0u},
    };
    int steps = (int)(sizeof(k_log) / sizeof(k_log[0]));
    int step;
    for (step = 0; step < steps; step++) {
      int slen = (int)strlen(k_log[step].s);
      int nruns;
      const lk_glyph_run_t *r;
      nruns = lk_text_layout(c, k_log[step].s, slen, k_log[step].x,
                             k_log[step].y, k_log[step].em,
                             (uint16_t)k_log[step].ang,
                             (uint8_t)k_log[step].col);
      r = lk_text_runs(c);
      text_hex_into(hstr, (const uint8_t *)k_log[step].s, (size_t)slen);
      text_hex_into(hruns, (const uint8_t *)(const void *)r,
                    (size_t)nruns * sizeof(lk_glyph_run_t));
      printf("TLOG step=%d str=%s x=%d y=%d em=%d ang=%u col=%u runs=%d "
             "bytes=%s\n",
             step, hstr, k_log[step].x, k_log[step].y, k_log[step].em,
             k_log[step].ang, k_log[step].col, nruns, hruns);
      (void)g1;
      (void)g2;
    }
  }
}

int main(void) {
  int i;

  /* Negative-control hook: LK_CD_PERTURB=1 shifts the Bruton input 1nm
   * (a deliberately different rounding in this build). The parity gate
   * runs the binary both ways and requires the CD frames to DIFFER —
   * proving the comparison has teeth rather than passing vacuously. */
  c_cd_perturb_set(getenv("LK_CD_PERTURB") != 0 ? 1 : 0);

  /* 0. THE FIRST TEST: nothing bound means nothing changed. */
  cover_fill();
  check_unbound_baseline(getenv("LK_CD_PERTURB") != 0 ? 1 : 0);

  /* 1. every scene: print + generic invariant checks. */
  for (i = 0; i < core_scene_total; i++)
    report(i);

  /* 2b. polar menu-layer scenes: one `POLAR <name> ...` line per scene
   * (no hashes asserted — see header). */
  {
    for (i = 0; i < polar_scene_total; i++) {
      lk_core *c = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
      gfx_stats s;
      uint64_t h;
      CHECK(c != 0, "lk_init accepts the full arena");
      if (c == 0)
        continue;
      polar_scene_run(i, c);
      h = lk_frame_hash(c);
      s = lk_frame_stats(c);
      printf("POLAR %s frame=0x%016llx dirty_lines=%d gfx_ops=%d "
             "touched_pixels=%d\n",
             polar_scene_names[i], (unsigned long long)h, s.dirty_lines,
             s.gfx_ops, s.touched_pixels);
      CHECK(s.panel_bytes == s.dirty_lines * LK_COLOR_STRIDE,
            "polar panel_bytes == dirty_lines*stride");
      CHECK(s.dirty_lines >= 0 && s.dirty_lines <= LK_COLOR_H,
            "polar dirty_lines within [0,240]");
      (void)h;
    }
  }

  /* 3. scene-specific exact checks. */
  {
    /* Seam crossing sums to +5 in the core (host did the unwrap). */
    lk_core *c = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
    CHECK(c != 0, "lk_init accepts the full arena");
    if (c != 0) {
      core_scene_run(core_scene_index("rotate_seam"), c);
      CHECK(lk_motion_pos(c) == 5, "seam deltas sum to +5");
    }
  }
  {
    /* Full clockwise turn: +96 steps on the odometer, selection frozen
     * (stubbed mapping — the new detent design lands here). */
    lk_core *c = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
    CHECK(c != 0, "lk_init accepts the full arena");
    if (c != 0) {
      core_scene_run(core_scene_index("rotate_cw"), c);
      CHECK(lk_motion_pos(c) == 96, "cw turn totals +96");
      CHECK(lk_selection(c) == 0, "stubbed ROTATE leaves selection put");
    }
  }
  {
    /* Taps are stubbed: play state never moves (tap meanings belong to
     * the redesigned interaction). */
    lk_core *c = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
    CHECK(c != 0, "lk_init accepts the full arena");
    if (c != 0) {
      lk_event e;
      int before;
      e.type = (uint16_t)LK_EV_TAP;
      e.a = 0;
      e.b = 0;
      e.c = 0;
      before = lk_playing(c);
      lk_tick(c, &e, 1);
      lk_tick(c, &e, 1);
      CHECK(lk_playing(c) == before, "stubbed tap changes nothing");
    }
  }
  {
    /* Event drain is bounded: 20 events set the sticky flag. */
    lk_core *c = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
    CHECK(c != 0, "lk_init accepts the full arena");
    if (c != 0) {
      lk_event ev[20];
      for (i = 0; i < 20; i++) {
        ev[i].type = (uint16_t)LK_EV_TICK_HOLD;
        ev[i].a = 0;
        ev[i].b = 0;
        ev[i].c = 0;
      }
      CHECK(lk_overflow(c) == 0, "overflow starts clear");
      lk_tick(c, ev, 20);
      CHECK(lk_overflow(c) == 1, "over-drain sets sticky overflow");
      lk_overflow_clear(c);
      CHECK(lk_overflow(c) == 0, "overflow clears on request");
    }
  }
  {
    /* Host shim sanity: the seam unwrap folds 95 -> 2 into +3. */
    lk_wheel_cursor w;
    int16_t d;
    lk_wheel_cursor_init(&w, LK_WHEEL_RANGE);
    (void)lk_wheel_observe(&w, 95);
    d = lk_wheel_observe(&w, 2);
    CHECK(d == 3, "host unwrap folds the seam to +3");
  }
  {
    /* ── Wheel: the IQS7222A ABSOLUTE slider, end to end ────────────────
     * The point of this block is that the absolute path is REACHABLE and
     * lands on the same odometer ROTATE feeds: one full turn of absolute
     * Slider Position, pushed as LK_EV_WHEEL_POS events through the normal
     * tick queue, must come out as +96 on motion.pos_steps and as 96 detent
     * edges at 96 detents. Two cores run the same sweep — one through the
     * event queue, one through the direct call the wasm bridge uses — and
     * the results must be identical (`ev_steps == direct_steps`), which is
     * what makes the int16 event path and lk_wasm_wheel_pos one behaviour
     * rather than two.
     *
     * period = 4080 is the datasheet's maximum Slider Resolution (255 * 16;
     * Table A.29) — deliberately NOT a divisor of 98304, so this also
     * exercises the carried remainder: the turn has to land exactly on 96,
     * not 95. */
    enum { SWEEP = 16 }; /* 16 x 255 == 4080 == one full turn */
    lk_core *ev = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
    lk_core *dr = lk_init(g_arena2, sizeof(g_arena2), &LK_PROFILE_KIN_BASE);
    int ev_det = 0;
    int i2;
    CHECK(ev != 0 && dr != 0, "both arenas init for the wheel check");
    if (ev != 0 && dr != 0) {
      /* 1. UNCONFIGURED is INERT: period 0 (the default) never divides. */
      {
        lk_event e;
        int moved;
        e.type = (uint16_t)LK_EV_WHEEL_POS;
        e.a = 2000;
        e.b = 1;
        e.c = 0;
        moved = lk_motion_pos(ev);
        lk_tick(ev, &e, 1);
        lk_tick(ev, &e, 1);
        CHECK(lk_motion_pos(ev) == moved,
              "unconfigured wheel (period 0) is inert");
      }
      /* 2. Arm both cores from the sensor configuration. */
      lk_wheel_config(ev, 4080, LK_WHEEL_RANGE, 0);
      lk_wheel_config(dr, 4080, LK_WHEEL_RANGE, 0);

      /* 3. Event path: 0, 255, ... 4080, all touching, one tick each. */
      for (i2 = 0; i2 <= SWEEP; i2++) {
        lk_event e;
        e.type = (uint16_t)LK_EV_WHEEL_POS;
        e.a = (int16_t)(i2 * 255);
        e.b = 1;
        e.c = 0;
        lk_tick(ev, &e, 1);
        /* Direct path: the same sample, straight at the core. */
        (void)lk_wheel_sample(dr, i2 * 255, 1);
      }
      /* 4. Edges: one read consumes the whole turn's clicks. */
      ev_det = lk_wheel_take_detents(ev);
      CHECK(lk_wheel_take_detents(ev) == 0,
            "detent read is read-and-clear (second read is 0)");
      CHECK(lk_motion_pos(ev) == 96, "one absolute turn is +96 grid steps");
      CHECK(lk_motion_pos(dr) == lk_motion_pos(ev),
            "event path and direct path agree on the odometer");
      CHECK(ev_det == 96, "one absolute turn is 96 detent edges at 96");
      CHECK(lk_wheel_take_detents(dr) == ev_det,
            "event path and direct path agree on the edges");
      /* 5. Velocity follows the credited travel (255 units/tick here), and
       *   a release zeroes it without losing the accumulated position. */
      CHECK(lk_wheel_velocity(ev) > 0, "a moving absolute sweep has velocity");
      {
        lk_event e;
        e.type = (uint16_t)LK_EV_WHEEL_POS;
        e.a = 0;
        e.b = 0;
        e.c = 0;
        lk_tick(ev, &e, 1);
      }
      CHECK(lk_wheel_velocity(ev) == 0, "release zeroes velocity");
      CHECK(lk_motion_pos(ev) == 96,
            "release keeps the accumulated position (no phantom step)");
      /* 6. Out-of-range positions are REJECTED, not clamped: a saturated or
       *   corrupt sample must not inject travel. */
      {
        int before = lk_motion_pos(ev);
        CHECK(lk_wheel_sample(ev, -1, 1) == 0, "negative position rejected");
        CHECK(lk_wheel_sample(ev, LK_WHEEL_POS_MAX + 1, 1) == 0,
              "position past the int16 wire limit rejected");
        CHECK(lk_motion_pos(ev) == before, "rejected samples move nothing");
      }
      printf("WHEEL ev_steps=%d ev_detents=%d direct_steps=%d vel_after=%d "
             "period=4080 detents=%d\n",
             lk_motion_pos(ev), ev_det, lk_motion_pos(dr),
             lk_wheel_velocity(ev), LK_WHEEL_RANGE);
    }
  }
  {
    /* IQS7222C slider position (regs 0x14 / 0x15) -> ROTATE: resolution
     * 96 maps 1:1 onto the grid, and the seam still folds (95 -> 2
     * is +3) through the same unwrap machinery. NOTE: reg numbers and the
     * slider-vs-wheel model are A-era detail — re-derive from C's docs
     * (see KIN_SPEC O7); grid math unchanged. */
    lk_wheel_cursor w;
    lk_event e;
    lk_wheel_cursor_init(&w, LK_WHEEL_RANGE);
    e = lk_iqs_slider(&w, 0, 96);
    CHECK(e.type == (uint16_t)LK_EV_ROTATE && e.a == 0,
          "C slider first reading emits no delta");
    e = lk_iqs_slider(&w, 24, 96);
    CHECK(e.a == 24 && e.b == 24, "C slider quarter turn is +24");
    lk_wheel_cursor_init(&w, LK_WHEEL_RANGE);
    (void)lk_iqs_slider(&w, 90, 96);
    e = lk_iqs_slider(&w, 95, 96);
    CHECK(e.a == 5, "C slider 90 -> 95 is +5");
    e = lk_iqs_slider(&w, 2, 96);
    CHECK(e.a == 3, "C slider seam 95 -> 2 folds to +3");
    /* Ring endpoint clamps to grid 95, adjacent to 0 across the seam:
     * from grid 0 the endpoint step is a single -1 wrap. */
    lk_wheel_cursor_init(&w, LK_WHEEL_RANGE);
    (void)lk_iqs_slider(&w, 0, 96);
    e = lk_iqs_slider(&w, 96, 96);
    CHECK(e.a == -1, "C slider endpoint pos == resolution is grid 95");
    /* Live resolution scales: 960-step range, half range is grid 48. */
    lk_wheel_cursor_init(&w, LK_WHEEL_RANGE);
    (void)lk_iqs_slider(&w, 0, 960);
    e = lk_iqs_slider(&w, 480, 960);
    CHECK(e.a == 48, "C slider resolution scales half range to +48");
    /* Zero (unprogrammed 0xB002) falls back to a raw 96 grid. */
    lk_wheel_cursor_init(&w, LK_WHEEL_RANGE);
    (void)lk_iqs_slider(&w, 0, 0);
    e = lk_iqs_slider(&w, 12, 0);
    CHECK(e.a == 12, "C slider zero resolution passes the grid through");
  }
  {
    /* IQS7222C gesture status (regs 0x16 / 0x17, Table A.6) drains to
     * TAP / SWIPE; flick rides as SWIPE with the flick flag, tap +
     * swipe pairs (App. B.2) arrive swipe-first. NOTE: A-era register
     * detail — re-derive from C's docs (see KIN_SPEC O7). */
    lk_event out[2];
    int n;
    n = lk_iqs_gesture(0x00, out, 2);
    CHECK(n == 0, "C gesture idle word drains to nothing");
    n = lk_iqs_gesture((uint16_t)LK_IQS_GEST_TAP, out, 2);
    CHECK(n == 1 && out[0].type == (uint16_t)LK_EV_TAP && out[0].a == 0,
          "C gesture tap bit drains to TAP");
    n = lk_iqs_gesture((uint16_t)LK_IQS_GEST_SWIPE, out, 2);
    CHECK(n == 1 && out[0].type == (uint16_t)LK_EV_SWIPE && out[0].a == 1 &&
              out[0].c == 0,
          "C gesture positive swipe drains to SWIPE +1");
    n = lk_iqs_gesture((uint16_t)(LK_IQS_GEST_SWIPE | LK_IQS_GEST_NEG), out, 2);
    CHECK(n == 1 && out[0].type == (uint16_t)LK_EV_SWIPE && out[0].a == -1 &&
              out[0].c == 0,
          "C gesture negative swipe drains to SWIPE -1");
    n = lk_iqs_gesture((uint16_t)LK_IQS_GEST_FLICK, out, 2);
    CHECK(n == 1 && out[0].type == (uint16_t)LK_EV_SWIPE && out[0].a == 1 &&
              out[0].c == (int16_t)LK_EV_SWIPE_FLICK,
          "C gesture flick drains to SWIPE with the flick flag");
    n = lk_iqs_gesture((uint16_t)(LK_IQS_GEST_FLICK | LK_IQS_GEST_NEG), out, 2);
    CHECK(n == 1 && out[0].a == -1 && out[0].c == (int16_t)LK_EV_SWIPE_FLICK,
          "C gesture negative flick keeps sign and flag");
    n = lk_iqs_gesture((uint16_t)(LK_IQS_GEST_SWIPE | LK_IQS_GEST_TAP), out, 2);
    CHECK(n == 2 && out[0].type == (uint16_t)LK_EV_SWIPE &&
              out[1].type == (uint16_t)LK_EV_TAP,
          "C gesture swipe+tap pair arrives swipe-first (B.2)");
    n = lk_iqs_gesture((uint16_t)(LK_IQS_GEST_SWIPE | LK_IQS_GEST_TAP), out, 1);
    CHECK(n == 1 && out[0].type == (uint16_t)LK_EV_SWIPE,
          "C gesture drain respects a cap of one");
    n = lk_iqs_gesture((uint16_t)LK_IQS_GEST_TAP, 0, 0);
    CHECK(n == 0, "C gesture drain with no room writes nothing");
  }
  {
    /* On-chip gestures drain through the host shim AND carry their live
     * meanings: TAP on HOME activates the pie's selected item (item 0 is
     * PLAY, so it toggles the transport), SWIPE/FLICK remain unimplemented,
     * and LONGPRESS is the way out of a screen (on HOME it has nothing to
     * undo). Hold markers still tick the held counter. */
    lk_core *c = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
    CHECK(c != 0, "lk_init accepts the full arena");
    if (c != 0) {
      lk_event out[2];
      lk_event hold;
      int n;
      CHECK(lk_screen(c) == 0, "gesture scene starts on home");
      n = lk_iqs_gesture((uint16_t)LK_IQS_GEST_SWIPE, out, 2);
      lk_tick(c, out, n);
      CHECK(lk_screen(c) == 0, "swipe leaves the screen put");
      n = lk_iqs_gesture((uint16_t)(LK_IQS_GEST_FLICK | LK_IQS_GEST_NEG), out,
                         2);
      lk_tick(c, out, n);
      CHECK(lk_screen(c) == 0, "flick leaves the screen put");
      n = lk_iqs_gesture((uint16_t)LK_IQS_GEST_TAP, out, 2);
      lk_tick(c, out, n);
      CHECK(lk_playing(c) == 0, "tap on PLAY toggles the transport");
      hold = lk_iqs_hold(5);
      CHECK(hold.type == (uint16_t)LK_EV_TICK_HOLD && hold.a == 5,
            "short hold stays a hold marker");
      lk_tick(c, &hold, 1);
      hold = lk_iqs_hold(31);
      CHECK(hold.type == (uint16_t)LK_EV_LONGPRESS && hold.b == 31,
            "long hold becomes LONGPRESS");
      lk_tick(c, &hold, 1);
      CHECK(lk_playing(c) == 0 && lk_screen(c) == 0,
            "LONGPRESS on HOME parks nothing");
      /* From another screen the same hold is the way back to the pie. */
      lk_screen_request(c, (uint8_t)LK_SCREEN_LIBRARY);
      lk_tick(c, 0, 0);
      CHECK(lk_screen(c) == (int)LK_SCREEN_LIBRARY, "library is reachable");
      hold = lk_iqs_hold(31);
      lk_tick(c, &hold, 1);
      CHECK(lk_screen(c) == (int)LK_SCREEN_HOME,
            "LONGPRESS returns to the pie from a screen");
    }
  }

  /* 3b. radial HOME menu exact checks (flag + API + input/tick contract). */
  {
    /* The pie IS the landing screen: ON by default, NULL-safe, toggle
     * round-trips. */
    lk_core *c = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
    CHECK(c != 0, "lk_init accepts the full arena");
    if (c != 0) {
      CHECK(lk_menu_polar(c) == 1, "the pie is the landing screen");
      CHECK(lk_menu_polar(0) == 0, "polar NULL reads OFF");
      lk_menu_polar_set(0, 1);
      lk_menu_polar_set(c, 1);
      CHECK(lk_menu_polar(c) == 1, "polar enables");
      lk_menu_polar_set(c, 0);
      CHECK(lk_menu_polar(c) == 0, "polar disables");
      /* Enabling alone parks item 0 with no motion and no selection. */
      polar_scene_run(polar_scene_index("polar_enable"), c);
      CHECK(lk_menu_polar(c) == 1, "enable scene leaves polar on");
      CHECK(lk_selection(c) == 0, "enable touches no selection");
      CHECK(lk_motion_pos(c) == 0, "enable moves no steps");
    }
  }
  {
    /* ROTATE on HOME pushes the same 96-grid steps verbatim: the grid moves
     * the selection (180 degrees over 4 x 12 steps) and the nearest-item
     * reselect lands on the middle sector. The sectors stay fixed. Motion is
     * still the odometer. */
    lk_core *c = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
    CHECK(c != 0, "lk_init accepts the full arena");
    if (c != 0) {
      polar_scene_run(polar_scene_index("polar_rotate"), c);
      CHECK(lk_menu_polar(c) == 1, "rotate scene leaves polar on");
      CHECK(lk_motion_pos(c) == 48, "radial rotates stay verbatim (+48)");
      CHECK(lk_selection(c) == 1, "180 degrees selects the middle sector");
    }
  }
  {
    /* The legacy/dev TAP target 1 is still the SCREEN STEP shortcut: it moves
     * HOME -> LIBRARY, where the ring is not the active surface (ROTATE is
     * inert for the menu, the odometer still counts). */
    lk_core *c = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
    CHECK(c != 0, "lk_init accepts the full arena");
    if (c != 0) {
      lk_event e;
      lk_menu_polar_set(c, 1);
      e.type = (uint16_t)LK_EV_TAP;
      e.a = 1;
      e.b = 0;
      e.c = 0;
      lk_tick(c, &e, 1);
      e.type = (uint16_t)LK_EV_ROTATE;
      e.a = 12;
      lk_tick(c, &e, 1);
      CHECK(lk_screen(c) == (int)LK_SCREEN_LIBRARY, "tap 1 steps to library");
      CHECK(lk_motion_pos(c) == 12, "the rotate still audits on library");
      CHECK(lk_selection(c) == 0, "the ring is inert off HOME");
      CHECK(lk_menu_polar(c) == 1, "ticks keep the menu flag");
    }
  }
  {
    /* Disabling the menu leaves the empty backdrop: a fresh core with the
     * menu off and the same 60 ticks renders the same frame. */
    lk_core *a = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
    lk_core *b = lk_init(g_arena2, sizeof(g_arena2), &LK_PROFILE_KIN_BASE);
    CHECK(a != 0 && b != 0, "both arenas init");
    if (a != 0 && b != 0) {
      polar_scene_run(polar_scene_index("polar_roundtrip"), a);
      lk_menu_polar_set(b, 0);
      core_scene_run(core_scene_index("idle_60"), b);
      CHECK(lk_menu_polar(a) == 0, "roundtrip ends polar-off");
      CHECK(lk_frame_hash(a) == lk_frame_hash(b),
            "roundtrip frame == menu-off backdrop");
    }
  }
  {
    /* Settle is exact and stable: +120 idle ticks past the rotate tail
     * agree with +600 (snapped, not creeping). The pie is drawn now, so the
     * settle is also visible in the frame; the equality is the claim. */
    lk_core *a = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
    lk_core *b = lk_init(g_arena2, sizeof(g_arena2), &LK_PROFILE_KIN_BASE);
    CHECK(a != 0 && b != 0, "both arenas init");
    if (a != 0 && b != 0) {
      lk_event e;
      uint64_t hs, hl;
      int i;
      polar_scene_run(polar_scene_index("polar_settle"), a);
      hs = lk_frame_hash(a);
      lk_menu_polar_set(b, 1);      for (i = 0; i < 5; i++)
        lk_tick(b, 0, 0);
      e.type = (uint16_t)LK_EV_ROTATE;
      e.a = 12;
      e.b = 0;
      e.c = 0;
      for (i = 0; i < 4; i++)
        lk_tick(b, &e, 1);
      for (i = 0; i < 600; i++)
        lk_tick(b, 0, 0);
      hl = lk_frame_hash(b);
      CHECK(hs == hl, "settle is exact and stable (+120 == +600 idle)");
      /* The menu is drawn, so a travelling damp would also be visible: the
       * mid-damp frame is asserted to differ from the settled one elsewhere
       * (the golden scenes). The equality above is the model claim. */
    }
  }

  /* 4. save / load round trip keeps the frame; corruption refuses. */
  {
    lk_core *c = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
    CHECK(c != 0, "lk_init accepts the full arena");
    if (c != 0) {
      size_t n;
      uint64_t h1, h2;
      uint32_t tick1;
      int rc;
      /* The save blob is CORE state; the pie's live angle/selection is
       * deliberately outside it (same rule as the wheel). Disable it so the
       * frame is a function of what the blob actually carries. */
      lk_menu_polar_set(c, 0);
      core_scene_run(core_scene_index("rotate_cw"), c);
      n = lk_save(c, g_blob, sizeof(g_blob));
      CHECK(n == 10u + LK_SAVE_LEN + 4u, "blob is 46 bytes");
      CHECK(g_blob[0] == 'L' && g_blob[1] == 'K' && g_blob[2] == '0' &&
                g_blob[3] == '1',
            "blob carries the LK01 magic");
      h1 = lk_frame_hash(c);
      tick1 = lk_tick_index(c);
      for (i = 0; i < 40; i++)
        lk_tick(c, 0, 0);
      rc = lk_load(c, g_blob, n);
      CHECK(rc == 0, "clean blob loads");
      h2 = lk_frame_hash(c);
      CHECK(h1 == h2, "round trip restores the frame");
      CHECK(lk_tick_index(c) == tick1, "round trip restores the tick");
      g_blob[20] ^= 0xFFu;
      CHECK(lk_load(c, g_blob, n) != 0, "corrupt blob refuses");
      g_blob[20] ^= 0xFFu;
      CHECK(lk_tick_index(c) == tick1, "refusal keeps old state");
      CHECK(lk_load(c, g_blob, 12) != 0, "short blob refuses");

      /* 4b. crafted-blob hardening. Two regressions: overlong input used
       * to be accepted (`len <` was the only length guard, so a longer
       * buffer loaded while silently ignoring its tail), and a crafted
       * blob used to restore a crate count beyond its storage. */
      {
        uint8_t blob[64];
        uint8_t out[64];
        size_t m = lk_save(c, blob, sizeof(blob));
        int32_t smooth;
        CHECK(m == n, "scratch blob saves at the same length");
        CHECK(lk_load(c, blob, m) == 0, "unmodified scratch blob loads");
        CHECK(lk_load(c, blob, m + 1) != 0, "overlong blob refuses");

        /* count = 255 into LK_CRATE_MAX rows of storage, selection past
         * the end of the clamped range. */
        blob[37] = 255u;
        blob[36] = 200u;
        seal_blob(blob, m - 4u);
        CHECK(lk_load(c, blob, m) == 0, "crafted crate blob loads");
        CHECK(lk_save(c, out, sizeof(out)) == m, "re-save after crafted crate");
        CHECK(out[37] == (uint8_t)LK_CRATE_MAX,
              "crate count clamps to LK_CRATE_MAX");
        CHECK(out[36] == 0u, "selection past the clamp resets to 0");

        /* An odometer of 100000 steps (~1042 turns) overflows a 16.16
         * multiply: the chase target must saturate, not wrap negative. */
        CHECK(lk_save(c, blob, sizeof(blob)) == m, "scratch blob re-saves");
        blob[24] = 0xA0u;
        blob[25] = 0x86u;
        blob[26] = 0x01u;
        blob[27] = 0x00u;
        blob[28] = 0u;
        blob[29] = 0u;
        blob[30] = 0u;
        blob[31] = 0u;
        seal_blob(blob, m - 4u);
        CHECK(lk_load(c, blob, m) == 0, "crafted motion blob loads");
        CHECK(lk_motion_pos(c) == 100000, "crafted odometer reads back");
        lk_tick(c, 0, 0);
        CHECK(lk_save(c, out, sizeof(out)) == m, "re-save after motion tick");
        smooth = (int32_t)((uint32_t)out[28] | ((uint32_t)out[29] << 8) |
                           ((uint32_t)out[30] << 16) |
                           ((uint32_t)out[31] << 24));
        CHECK(smooth > 0, "huge odometer chases positive (no wraparound)");
      }
    }
  }

  /* 4c. CD face exact checks (op cd_disc): phase-lock math, the
   * frozen-hover theorem, and the negative-control hook. */
  {
    /* Lock capture: HOVER lands exactly k=1 (one rev/tick); dead rig
     * and zero eye rate refuse (0, never a wrap); a slow crawl passes
     * through raw (k < 1 never captures). */
    CHECK(lk_cd_lock_step(3600, 60, 0) == 65536, "hover captures k=1");
    CHECK(lk_cd_lock_step(0, 60, 0) == 0, "dead rig steps nothing");
    CHECK(lk_cd_lock_step(3600, 0, 0) == 0, "zero eye rate steps nothing");
    CHECK(lk_cd_lock_step(100, 60, 0) == 1820, "slow crawl passes raw");
    CHECK(lk_cd_lock_step(3600, 60, 13107) == 65667,
          "drift detune creeps forward");
    CHECK(lk_cd_lock_step(3600, 60, -26214) == 64487,
          "reverse detune runs backward");
  }
  {
    /* Frozen-hover theorem: a whole-turn step is the identity rotation
     * (phase-locked display adv is invisible), so the k=1 capture
     * renders byte-identical to a parked disc. */
    lk_core *a = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
    lk_core *b = lk_init(g_arena2, sizeof(g_arena2), &LK_PROFILE_KIN_BASE);
    int same = 1;
    int k;
    CHECK(a != 0 && b != 0, "both arenas init");
    if (a != 0 && b != 0) {
      const uint8_t *fa, *fb;
      lk_cd_config(a, 1, 65536, 8192, 128, 0x17, 42);
      lk_cd_config(b, 1, 0, 8192, 128, 0x17, 42);
      for (i = 0; i < 10; i++) {
        lk_tick(a, 0, 0);
        lk_tick(b, 0, 0);
      }
      fa = lk_frame(a);
      fb = lk_frame(b);
      for (k = 0; k < LK_COLOR_FB_BYTES; k++) {
        if (fa[k] != fb[k]) {
          same = 0;
          break;
        }
      }
      CHECK(same, "whole-turn step == parked disc");
    }
  }
  {
    /* CD scenes cost real pixels: the spin frame must touch the disc
     * area, stay inside the audio sketch budget, and move with phase. */
    lk_core *c = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
    CHECK(c != 0, "lk_init accepts the full arena");
    if (c != 0) {
      uint64_t h1, h2;
      const lk_cost *k;
      core_scene_run(core_scene_index("cd_spin"), c);
      CHECK(lk_frame_stats(c).touched_pixels > 40000,
            "spin frame touches the disc area");
      h1 = lk_frame_hash(c);
      lk_tick(c, 0, 0);
      h2 = lk_frame_hash(c);
      CHECK(h1 != h2, "spin frame moves with phase");
      k = lk_cost(c);
      CHECK(k != 0, "cost report exists");
      if (k != 0)
        CHECK(k->audio_margin > 0, "cd keeps audio headroom");
    }
  }

  /* 4d. cover art (P1.2): binding, row band, draw hook, degenerate cases.
   *
   * The pixel contract these checks rely on is derived in cover_expect(): a
   * blitted RGB222 source byte round-trips to itself (low 6 bits) through
   * work -> c_quantize_frame, because lk_rgba_from222 only ever produces
   * exact quantiser levels and the dither snaps those. */
  {
    /* (2) A bound cover APPEARS on an art screen, with exact colours. */
    lk_core *ref = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
    lk_core *cov = lk_init(g_arena2, sizeof(g_arena2), &LK_PROFILE_KIN_BASE);
    uint64_t h_unbound = 0, h_bound = 0;
    CHECK(ref != 0 && cov != 0, "both arenas init for the bound-cover check");
    if (ref != 0 && cov != 0) {
      lk_screen_request(ref, LK_SCREEN_LIBRARY);
      lk_screen_request(cov, LK_SCREEN_LIBRARY);
      lk_tick(ref, 0, 0);
      lk_tick(cov, 0, 0);
      h_unbound = lk_frame_hash(ref);
      CHECK(lk_frame_hash(cov) == h_unbound,
            "unbound: the library screen alone moves no byte");
      lk_cover_bind(cov, g_cover, 240, 240);
      lk_tick(cov, 0, 0);
      h_bound = lk_frame_hash(cov);
      CHECK(h_bound != h_unbound, "a bound cover changes the library frame");
      {
        /* Pixels chosen well inside the round aperture (checked by hand:
         * dx^2 + dy^2 <= 120^2 for each). */
        static const int probes[4][2] = {
            {120, 120}, {100, 60}, {160, 180}, {60, 100}};
        const uint8_t *fb = lk_frame(cov);
        int p;
        for (p = 0; p < 4; p++) {
          int px = probes[p][0];
          int py = probes[p][1];
          CHECK(fb[py * 240 + px] == cover_expect(g_cover[py * 240 + px]),
                "cover pixel carries its source colour");
        }
      }
      /* HOME does NOT blit the full cover (the screen capability row says so),
       * but since the 2026-10-31 directives it paints the HUB with the WHOLE
       * cover SCALED into it (radial.c band_hub -> draw.c lk_cover_blit_hub;
       * nearest, edge to edge, sx = u*(240-1)/(2r)). So the frame moves INSIDE
       * the hub radius only, and every pixel outside it stays byte-identical:
       * the clip is the hub's circle, not a full-frame cover sneaking back in,
       * and the mapping is not a crop (the rim probes below say so). */
      {
        lk_core *hm = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
        lk_core *hr = lk_init(g_arena2, sizeof(g_arena2), &LK_PROFILE_KIN_BASE);
        CHECK(hm != 0 && hr != 0, "both arenas init for the home check");
        if (hm != 0 && hr != 0) {
          lk_screen_request(hm, LK_SCREEN_HOME);
          lk_screen_request(hr, LK_SCREEN_HOME);
          lk_cover_bind(hm, g_cover, 240, 240);
          lk_tick(hm, 0, 0);
          lk_tick(hr, 0, 0);
          CHECK(lk_frame_hash(hm) != lk_frame_hash(hr),
                "a bound cover paints the HOME hub");
          {
            const uint8_t *fm = lk_frame(hm);
            const uint8_t *fr = lk_frame(hr);
            int inside = 0;
            int outside = 0;
            int x, y;
            for (y = 0; y < 240; y++) {
              for (x = 0; x < 240; x++) {
                const int dx = x - 120;
                const int dy = y - 120;
                const int r2 = dx * dx + dy * dy;
                if (fm[y * 240 + x] == fr[y * 240 + x])
                  continue;
                if (r2 <= 46 * 46)
                  inside += 1;
                else
                  outside += 1;
              }
            }
            CHECK(inside > 0, "the HOME hub pixels carry the cover");
            CHECK(outside == 0,
                  "HOME's cover is the hub circle, not the whole frame");
            /* SCALED, not cropped: the hub's centre is the source's centre
             * texel floor((240-1)/2) = (119,119), and the hub's RIGHT RIM
             * (120+46) is the cover's LAST column — a 1:1 centre crop could
             * only ever reach source (166,120) there. */
            CHECK(fm[120 * 240 + 120] == cover_expect(g_cover[119 * 240 + 119]),
                  "the hub centre is the cover's centre texel (scaled)");
            CHECK(fm[120 * 240 + 166] == cover_expect(g_cover[119 * 240 + 239]),
                  "the hub's right rim is the cover's last column (scaled)");
          }
        }
      }
    }
  }
  {
    /* (3) THE ROW BAND IS EXACT. One row in, one dirty line, one changed
     * row; then a 40-row band and rows 0..199 untouched. */
    lk_core *ref = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
    lk_core *c = lk_init(g_arena2, sizeof(g_arena2), &LK_PROFILE_KIN_BASE);
    CHECK(ref != 0 && c != 0, "both arenas init for the row-band check");
    if (ref != 0 && c != 0) {
      const uint8_t *fref;
      const uint8_t *fcur;
      int r, x;
      lk_screen_request(ref, LK_SCREEN_LIBRARY);
      lk_screen_request(c, LK_SCREEN_LIBRARY);
      lk_tick(ref, 0, 0);
      lk_tick(c, 0, 0);
      CHECK(lk_frame_hash(ref) == lk_frame_hash(c),
            "row-band reference starts byte-identical");
      fref = lk_frame(ref);
      lk_cover_bind(c, g_cover, 240, 240);

      /* (3a) [100,101): exactly one dirty line, and only row 100 moves. */
      c_dirty_reset(&c->cc);
      CHECK(lk_cover_blit_rows(c, 0, 100, 100, 101) == 1,
            "a one-row band draws one row");
      CHECK(c_stats_get(&c->cc).dirty_lines == 1,
            "a one-row band marks exactly one dirty line");
      CHECK(c_stats_get(&c->cc).touched_pixels > 0,
            "the drawn row resolves pixels");
      c_quantize_frame(&c->cc, 1);
      fcur = lk_frame(c);
      {
        int changed_rows = 0;
        for (r = 0; r < 240; r++) {
          int differ = 0;
          for (x = 0; x < 240; x++) {
            if (fcur[r * 240 + x] != fref[r * 240 + x])
              differ++;
          }
          if (differ != 0)
            changed_rows++;
          if (r == 100)
            CHECK(differ > 0, "the requested row did change");
          else
            CHECK(differ == 0, "every row outside the band is byte-identical");
        }
        CHECK(changed_rows == 1, "exactly one frame row changed");
      }

      /* (3b) [200,240): rows 0..199 untouched, the high band changed. The
       * core is UNBOUND for the redraw so the reset frame is the plain
       * unbound frame (a bound cover redraws with the cover — by design). */
      lk_cover_clear(c);
      lk_tick(c, 0, 0); /* full redraw: back to the unbound frame */
      CHECK(lk_frame_hash(c) == lk_frame_hash(ref),
            "a redraw restores the unbound frame");
      lk_cover_bind(c, g_cover, 240, 240);
      c_dirty_reset(&c->cc);
      CHECK(lk_cover_blit_rows(c, 0, 200, 200, 240) == 40,
            "a 40-row band draws 40 rows");
      CHECK(c_stats_get(&c->cc).dirty_lines == 40,
            "a 40-row band marks exactly 40 dirty lines");
      c_quantize_frame(&c->cc, 1);
      fcur = lk_frame(c);
      {
        int low_differ = 0;
        int high_differ = 0;
        for (r = 0; r < 240; r++) {
          for (x = 0; x < 240; x++) {
            if (fcur[r * 240 + x] != fref[r * 240 + x]) {
              if (r < 200)
                low_differ++;
              else
                high_differ++;
            }
          }
        }
        CHECK(low_differ == 0, "rows 0..199 are untouched by a [200,240) band");
        CHECK(high_differ > 0, "rows 200..239 did change");
      }
    }
  }
  {
    /* (4) FAST-FORWARD IS POINTER ARITHMETIC, NOT A SCAN. The cover is bound
     * at the middle of a guard-padded buffer, and the cover's OWN first 200
     * rows are POISONED under ASan — the source is valid only from row 200
     * onward. Blitting rows [200,240) must read only
     * src + 200*240 .. src + 240*240; any implementation that starts at the
     * bound pointer and walks (a copy, or a scan from row 0) reads the poison
     * and ASan aborts the run. (Without ASan this still proves no crash; the
     * printed line says which guarantee the build carried.) */
    lk_core *c = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
    uint8_t *mid = g_cover_pad + 48000; /* 200 rows of guard BELOW the cover */
    int rows;
    CHECK(c != 0, "arena init for the fast-forward check");
    /* Only the rows the blit is allowed to read are initialised. */
    for (i = 200 * 240; i < 240 * 240; i++)
      mid[i] = g_cover[i];
    if (c != 0) {
      lk_screen_request(c, LK_SCREEN_LIBRARY);
      lk_tick(c, 0, 0);
      lk_cover_bind(c, mid, 240, 240);
#if LK_TEST_ASAN
      __asan_poison_memory_region(mid, (size_t)(200 * 240));
#endif
      c_dirty_reset(&c->cc);
      rows = lk_cover_blit_rows(c, 0, 200, 200, 240);
#if LK_TEST_ASAN
      __asan_unpoison_memory_region(mid, (size_t)(200 * 240));
#endif
      CHECK(rows == 40, "fast-forward blits the requested 40 rows");
      CHECK(c_stats_get(&c->cc).dirty_lines == 40,
            "fast-forward marks only the visible band");
      /* The blitted bytes are row 200's, not row 0's: source row 200 of the
       * pattern lands at panel row 200. */
      {
        const uint8_t *fb;
        c_quantize_frame(&c->cc, 1);
        fb = lk_frame(c);
        CHECK(fb[205 * 240 + 120] == cover_expect(g_cover[205 * 240 + 120]),
              "the high band carries the high source rows");
      }
      printf("COVER fast_forward rows=%d poisoned_rows=200 asan=%d\n", rows,
             LK_TEST_ASAN);
    }
  }
  {
    /* (5) DEGENERATE: nothing bound, an empty cover, inverted / off-panel
     * bands and fully off-panel origins all draw nothing and mark nothing. */
    lk_core *c = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
    uint64_t h0 = 0;
    CHECK(c != 0, "arena init for the degenerate-band check");
    if (c != 0) {
      lk_screen_request(c, LK_SCREEN_LIBRARY);
      lk_tick(c, 0, 0);
      h0 = lk_frame_hash(c);

      /* NULL binding (never bound at all). */
      lk_cover_clear(c);
      c_dirty_reset(&c->cc);
      CHECK(lk_cover_blit_rows(c, 0, 0, 0, 240) == 0,
            "unbound core draws nothing");
      CHECK(c_stats_get(&c->cc).dirty_lines == 0,
            "unbound core marks nothing dirty");

      /* Zero-height cover. */
      lk_cover_bind(c, g_cover, 240, 0);
      c_dirty_reset(&c->cc);
      CHECK(lk_cover_blit_rows(c, 0, 0, 0, 240) == 0,
            "zero-height cover draws nothing");
      CHECK(c_stats_get(&c->cc).dirty_lines == 0,
            "zero-height cover marks nothing dirty");

      /* Inverted and empty ranges. */
      lk_cover_bind(c, g_cover, 240, 240);
      c_dirty_reset(&c->cc);
      CHECK(lk_cover_blit_rows(c, 0, 0, 200, 100) == 0,
            "inverted range draws nothing");
      CHECK(lk_cover_blit_rows(c, 0, 0, 5, 5) == 0,
            "empty range draws nothing");
      CHECK(lk_cover_blit_rows(c, 0, 0, 240, 300) == 0,
            "a band past the source rows draws nothing");
      CHECK(c_stats_get(&c->cc).dirty_lines == 0,
            "inverted/empty bands mark nothing dirty");

      /* Vertically off the panel: the whole band, or one row, lands off. A
       * negative origin is rejected outright (partial visibility is a BAND,
       * not a clipped placement). */
      CHECK(lk_cover_blit_rows(c, 0, 240, 0, 240) == 0,
            "y past the panel draws nothing");
      CHECK(lk_cover_blit_rows(c, 0, -240, 0, 240) == 0,
            "y above the panel draws nothing");
      CHECK(lk_cover_blit_rows(c, 0, -1, 0, 1) == 0,
            "a negative y draws nothing");
      /* Horizontally off the panel. */
      CHECK(lk_cover_blit_rows(c, 240, 0, 0, 240) == 0,
            "x past the right edge draws nothing");
      CHECK(lk_cover_blit_rows(c, -1, 0, 0, 240) == 0,
            "a negative x draws nothing");
      CHECK(lk_cover_blit_rows(c, -240, 0, 0, 240) == 0,
            "x left of the panel draws nothing");
      CHECK(c_stats_get(&c->cc).dirty_lines == 0,
            "off-panel origins mark nothing dirty");
      CHECK(lk_frame_hash(c) == h0, "degenerate bands move no frame byte");

      /* Partial visibility is the BAND's job: a band shorter than the cover,
       * placed at the bottom, draws only the rows that fit and dirties only
       * their lines. */
      c_dirty_reset(&c->cc);
      CHECK(lk_cover_blit_rows(c, 0, 200, 0, 240) == 40,
            "a band running off the bottom draws only the rows that fit");
      CHECK(c_stats_get(&c->cc).dirty_lines == 40,
            "a band running off the bottom dirties only its rows");

      /* Unbind -> the next tick is the unbound frame again (byte-identical). */
      lk_cover_clear(c);
      lk_tick(c, 0, 0);
      CHECK(lk_frame_hash(c) == h0, "clearing restores the unbound frame");
    }
  }
  {
    /* (6) BIND REJECTIONS: each leaves the previous binding intact, and the
     * core's own limits differ from the wasm surface's on purpose (a taller
     * source is legal here and clipped by the draw; the wasm entry caps h to
     * keep a host from claiming an absurd row count). */
    lk_core *c = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
    CHECK(c != 0, "arena init for the bind-rejection check");
    if (c != 0) {
      lk_cover_bind(c, g_cover, 240, 240);
      lk_cover_bind(c, g_cover + 1, 239, 240); /* stride < 240 */
      CHECK(c->cover_src == g_cover && c->cover_stride == 240 &&
                c->cover_h == 240,
            "stride < 240 is rejected and the binding survives");
      lk_cover_bind(c, g_cover, 240, -1); /* negative row count */
      CHECK(c->cover_h == 240,
            "negative height is rejected and the binding survives");
      /* h past the panel is LEGAL: a taller source is clipped by the draw. */
      lk_cover_bind(c, g_cover, 240, 1000000);
      CHECK(c->cover_h == 1000000, "a taller-than-panel source binds");
      c_dirty_reset(&c->cc);
      CHECK(lk_cover_blit_rows(c, 0, 0, 0, 240) == 240,
            "a taller source draws the panel's rows");
      CHECK(c_stats_get(&c->cc).dirty_lines == 240,
            "the full panel band is dirty");
      /* NULL unbinds (the documented stop). */
      lk_cover_bind(c, 0, 0, 0);
      CHECK(c->cover_src == 0 && c->cover_stride == 0 && c->cover_h == 0,
            "NULL unbinds");
    }
  }
  {
    /* (7) DETERMINISM: the same bound cover over the same log is the same
     * frame twice, and it is NOT the unbound frame. */
    lk_core *a = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
    lk_core *b = lk_init(g_arena2, sizeof(g_arena2), &LK_PROFILE_KIN_BASE);
    int same = 1;
    int k;
    uint64_t hu = 0;
    CHECK(a != 0 && b != 0, "both arenas init for cover determinism");
    if (a != 0 && b != 0) {
      const uint8_t *fa, *fb;
      lk_screen_request(a, LK_SCREEN_NOWPLAY);
      lk_screen_request(b, LK_SCREEN_NOWPLAY);
      lk_cover_bind(a, g_cover, 240, 240);
      lk_cover_bind(b, g_cover, 240, 240);
      for (i = 0; i < 30; i++) {
        lk_tick(a, 0, 0);
        lk_tick(b, 0, 0);
      }
      CHECK(lk_frame_hash(a) == lk_frame_hash(b),
            "the same bound cover is deterministic across cores");
      fa = lk_frame(a);
      fb = lk_frame(b);
      for (k = 0; k < LK_COLOR_FB_BYTES; k++) {
        if (fa[k] != fb[k]) {
          same = 0;
          break;
        }
      }
      CHECK(same, "the same bound cover gives byte-identical frames");
      /* NOWPLAY unbound, same tick count, for the "not the unbound frame"
       * half (fresh core: the arena above was re-initialised). */
      {
        lk_core *u = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
        CHECK(u != 0, "unbound nowplay arena init");
        if (u != 0) {
          lk_screen_request(u, LK_SCREEN_NOWPLAY);
          for (i = 0; i < 30; i++)
            lk_tick(u, 0, 0);
          hu = lk_frame_hash(u);
          CHECK(hu != lk_frame_hash(b), "a bound cover is not the unbound frame");
        }
      }
      printf("COVER determinism frame=0x%016llx unbound=0x%016llx\n",
             (unsigned long long)lk_frame_hash(b), (unsigned long long)hu);
    }
  }

  /* 4b. TEXT LAYOUT (docs/GLYPH_RUN.md): the six glyph-run gates. No frame
   * is involved — layout draws nothing yet — so this sits beside the scene
   * checks rather than inside them. */
  check_text_layout();

  /* 5. two-buffer determinism (D5): re-run each scene aside and
   * compare every fb byte plus the counters. */
  for (i = 0; i < core_scene_total; i++) {
    lk_core *a = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
    lk_core *b = lk_init(g_arena2, sizeof(g_arena2), &LK_PROFILE_KIN_BASE);
    int same = 1;
    int k;
    const uint8_t *fa, *fb;
    gfx_stats sa, sb;
    CHECK(a != 0 && b != 0, "both arenas init");
    if (a == 0 || b == 0)
      continue;
    core_scene_run(i, a);
    core_scene_run(i, b);
    fa = lk_frame(a);
    fb = lk_frame(b);
    for (k = 0; k < LK_COLOR_FB_BYTES; k++) {
      if (fa[k] != fb[k]) {
        same = 0;
        break;
      }
    }
    if (!same) {
      printf("CHECK FAILED: redeterminism %s\n", core_scene_names[i]);
      g_failures++;
    }
    sa = lk_frame_stats(a);
    sb = lk_frame_stats(b);
    CHECK(sa.dirty_lines == sb.dirty_lines && sa.gfx_ops == sb.gfx_ops &&
              sa.touched_pixels == sb.touched_pixels,
          "redeterminism counters match");
  }

  /* 5b. polar two-buffer determinism (D5): same event log + flag toggles
   * render byte-identical frames across arenas, counters included. */
  for (i = 0; i < polar_scene_total; i++) {
    lk_core *a = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
    lk_core *b = lk_init(g_arena2, sizeof(g_arena2), &LK_PROFILE_KIN_BASE);
    int same = 1;
    int k;
    const uint8_t *fa, *fb;
    gfx_stats sa, sb;
    CHECK(a != 0 && b != 0, "both arenas init");
    if (a == 0 || b == 0)
      continue;
    polar_scene_run(i, a);
    polar_scene_run(i, b);
    fa = lk_frame(a);
    fb = lk_frame(b);
    for (k = 0; k < LK_COLOR_FB_BYTES; k++) {
      if (fa[k] != fb[k]) {
        same = 0;
        break;
      }
    }
    if (!same) {
      printf("CHECK FAILED: polar redeterminism %s\n", polar_scene_names[i]);
      g_failures++;
    }
    sa = lk_frame_stats(a);
    sb = lk_frame_stats(b);
    CHECK(sa.dirty_lines == sb.dirty_lines && sa.gfx_ops == sb.gfx_ops &&
              sa.touched_pixels == sb.touched_pixels,
          "polar redeterminism counters match");
  }

  if (g_failures != 0) {
    printf("FAILURES: %d\n", g_failures);
    return 1;
  }
  printf("OK %d cscenes\n", core_scene_total);
  return 0;
}
