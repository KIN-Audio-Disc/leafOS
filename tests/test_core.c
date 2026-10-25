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

/* The 14 frame hashes this tree printed BEFORE cover art existed. Twelve are
 * the one backdrop hash because the UX layers are still stubbed (only the two
 * CD scenes paint) — that IS the current committed look. A cover is additive:
 * with nothing bound lk_draw performs no canvas operation, so not one of these
 * may move. The two CD rows are skipped under LK_CD_PERTURB: that run is the
 * parity gate's negative control and is REQUIRED to move them. */
static const uint64_t k_unbound_core[10] = {
    0x33f026b5ba220c06ull, /* boot */
    0x33f026b5ba220c06ull, /* idle_60 */
    0x33f026b5ba220c06ull, /* rotate_cw */
    0x33f026b5ba220c06ull, /* rotate_seam */
    0x33f026b5ba220c06ull, /* tap_toggle */
    0x33f026b5ba220c06ull, /* to_library */
    0x33f026b5ba220c06ull, /* nowplay */
    0x33f026b5ba220c06ull, /* save_roundtrip */
    0xa1594f45da770baaull, /* cd_hover */
    0x7e112c379f8a7f00ull, /* cd_spin */
};
static const uint64_t k_unbound_polar[4] = {
    0x33f026b5ba220c06ull, /* polar_enable */
    0x33f026b5ba220c06ull, /* polar_rotate */
    0x33f026b5ba220c06ull, /* polar_settle */
    0x33f026b5ba220c06ull, /* polar_roundtrip */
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
    /* On-chip gestures still drain through the host shim, but the core
     * mapping is stubbed: screens and play state never move (the new
     * gesture meanings are designed in p5.js). Hold markers still tick
     * the held counter as timing infrastructure. */
    lk_core *c = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
    CHECK(c != 0, "lk_init accepts the full arena");
    if (c != 0) {
      lk_event out[2];
      lk_event hold;
      int n;
      CHECK(lk_screen(c) == 0, "gesture scene starts on home");
      n = lk_iqs_gesture((uint16_t)LK_IQS_GEST_SWIPE, out, 2);
      lk_tick(c, out, n);
      CHECK(lk_screen(c) == 0, "stubbed swipe leaves the screen put");
      n = lk_iqs_gesture((uint16_t)(LK_IQS_GEST_FLICK | LK_IQS_GEST_NEG), out,
                         2);
      lk_tick(c, out, n);
      CHECK(lk_screen(c) == 0, "stubbed flick leaves the screen put");
      n = lk_iqs_gesture((uint16_t)LK_IQS_GEST_TAP, out, 2);
      lk_tick(c, out, n);
      CHECK(lk_playing(c) == 1, "stubbed tap leaves play state put");
      hold = lk_iqs_hold(5);
      CHECK(hold.type == (uint16_t)LK_EV_TICK_HOLD && hold.a == 5,
            "short hold stays a hold marker");
      lk_tick(c, &hold, 1);
      hold = lk_iqs_hold(31);
      CHECK(hold.type == (uint16_t)LK_EV_LONGPRESS && hold.b == 31,
            "long hold becomes LONGPRESS");
      lk_tick(c, &hold, 1);
      CHECK(lk_playing(c) == 1 && lk_screen(c) == 0, "stubbed LONGPRESS parks nothing");
    }
  }

  /* 3b. polar mode exact checks (flag + API + input/tick contract). */
  {
    /* Flag defaults OFF; NULL-safe; toggle round-trips. */
    lk_core *c = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
    CHECK(c != 0, "lk_init accepts the full arena");
    if (c != 0) {
      CHECK(lk_menu_polar(c) == 0, "polar defaults OFF");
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
    /* Polar ROTATE on HOME bypasses the detent path: selection and
     * detent residue stay put while verbatim motion still audits. */
    lk_core *c = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
    CHECK(c != 0, "lk_init accepts the full arena");
    if (c != 0) {
      polar_scene_run(polar_scene_index("polar_rotate"), c);
      CHECK(lk_menu_polar(c) == 1, "rotate scene leaves polar on");
      CHECK(lk_motion_pos(c) == 48, "polar rotates stay verbatim (+48)");
      CHECK(lk_selection(c) == 0, "polar rotate skips the detent clamp");
    }
  }
  {
    /* Screen switching is stubbed, so TAP leaves HOME and the rotate below
     * runs the live polar path: verbatim motion, selection untouched. */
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
      CHECK(lk_screen(c) == 0, "stubbed tap stays on home");
      CHECK(lk_motion_pos(c) == 12, "polar rotate stays verbatim");
      CHECK(lk_selection(c) == 0, "polar rotate skips the detent clamp");
      CHECK(lk_menu_polar(c) == 1, "ticks keep the polar flag");
    }
  }
  {
    /* Disable round-trip renders byte-identical to idle_60: the mode
     * leaves no trace when off (same 60 ticks, same HOME state). */
    lk_core *a = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
    lk_core *b = lk_init(g_arena2, sizeof(g_arena2), &LK_PROFILE_KIN_BASE);
    CHECK(a != 0 && b != 0, "both arenas init");
    if (a != 0 && b != 0) {
      polar_scene_run(polar_scene_index("polar_roundtrip"), a);
      core_scene_run(core_scene_index("idle_60"), b);
      CHECK(lk_menu_polar(a) == 0, "roundtrip ends polar-off");
      CHECK(lk_frame_hash(a) == lk_frame_hash(b),
            "roundtrip frame == idle_60 frame");
    }
  }
  {
    /* Settle is exact and stable: +120 idle ticks past the rotate tail
     * agree with +600 (snapped, not creeping), and differ from the
     * mid-damp rotate frame (the damp actually travelled). */
    lk_core *a = lk_init(g_arena1, sizeof(g_arena1), &LK_PROFILE_KIN_BASE);
    lk_core *b = lk_init(g_arena2, sizeof(g_arena2), &LK_PROFILE_KIN_BASE);
    CHECK(a != 0 && b != 0, "both arenas init");
    if (a != 0 && b != 0) {
      lk_event e;
      uint64_t hs, hl;
      int i;
      polar_scene_run(polar_scene_index("polar_settle"), a);
      hs = lk_frame_hash(a);
      lk_menu_polar_set(b, 1);
      for (i = 0; i < 5; i++)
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
      /* Travelled-ness is unobservable with stubbed drawing (all frames
       * blank); the damp math itself is covered by nautilus/nt_polar. */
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
      /* The cover does NOT draw on HOME (the screen capability row says so):
       * binding alone cannot move that frame. */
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
          CHECK(lk_frame_hash(hm) == lk_frame_hash(hr),
                "home is not an art screen even with a cover bound");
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
