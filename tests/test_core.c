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
#include "vfx/cd_effect.h"

/* Two full core arenas (struct + work + fb, see LK_CORE_ARENA_BYTES). */
static uint8_t g_arena1[LK_CORE_ARENA_BYTES];
static uint8_t g_arena2[LK_CORE_ARENA_BYTES];
static uint8_t g_blob[64];
static int g_failures = 0;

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

int main(void) {
  int i;

  /* Negative-control hook: LK_CD_PERTURB=1 shifts the Bruton input 1nm
   * (a deliberately different rounding in this build). The parity gate
   * runs the binary both ways and requires the CD frames to DIFFER —
   * proving the comparison has teeth rather than passing vacuously. */
  c_cd_perturb_set(getenv("LK_CD_PERTURB") != 0 ? 1 : 0);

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
