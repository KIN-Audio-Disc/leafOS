/* test_playing_parity.c — PLAYING's OLD painter and its NEW one draw(), on the
 * same core and the same model, diffed pixel by pixel.
 *
 * WHY THIS FILE EXISTS. PLAYING's row in src/screens/table.h moved from the
 * five legacy passes (`gfx` + `ctrl` + `text`, sequenced by src/draw.c lk_draw)
 * to ONE `draw` hook, src/screens/playing/page.c lk_playing_draw. Three of that
 * page's emissions changed substrate on the way — the panel rim from c_ring to
 * lk_stroke + lk_ring, the glyph bars and the LIKED pip from c_rect to lk_fill +
 * lk_box — and one whole face (the CD plate) moved from a canvas call to op 11
 * of the wire (src/cd.c lk_cd_draw → lk_cd_disc). A frame hash can only say
 * "the frame moved"; the claim here is that it did NOT, and the way to check a
 * claim about pixels is to run BOTH painters over the SAME model and diff them.
 *
 * WHAT IS COMPARED. `paint_old` is the SHIPPED reference — the bodies PLAYING
 * shipped, still in the tree, still callable for exactly this comparison
 * (lk_playing_gfx / lk_playing_ctrl / lk_playing_text, whose row names none of
 * them any more). `paint_new` is the shipped lk_playing_draw. Neither is
 * re-spelled here: this file assembles the two sequences and reads bytes.
 *
 * WHAT THE TWO PAINTERS MAY DISAGREE ABOUT: NOTHING. Zero differing pixels is
 * the claim, over the RGB888 work buffer (finer than the panel: a difference
 * the dithered RGB222 quantiser would swallow is visible there), across every
 * state the picture has: at rest, paused, a fresh touch (the accent glyph), a
 * scrub with the CD plate armed, a liked record, each layer switch off, the
 * menu switch off, and a bound cover. The four counter/identity columns
 * (gfx_ops, touched_pixels, cycles, the RGB222 frame hash) are compared too, so
 * a port that moved no pixel but changed the cost or the panel bytes fails.
 *
 * WHY "NOTHING" IS A REAL CLAIM AND NOT AN ASPIRATION, emission by emission:
 *
 *   the rim    c_ring(r 119, t 2, SELECTION @ 96) → `stroke` (73) + `pen_rgb888`
 *              (83) + `pen_alpha` (80) + `ring` (75). The enable's RGB565 half is
 *              lossy, and op 83 OVERWRITES it with the exact 8-bit triple (the
 *              pin's own rule, gyrfalcon ops.json pen_rgb888), so the executor's
 *              pen_paint builds the paint lk_cpaint_solid built and c_ring is
 *              the same rasteriser either way.
 *   the rects  c_rect(x,y,w,h,ink) → `fill` + `pen_rgb888` + `pen_alpha` +
 *              `pen_rect` (81). Same pen, same arithmetic, and pen_rect calls
 *              c_rect — the op's coverage rule is fill_rect's, not a second span
 *              loop's.
 *   the plate  c_cd_disc(cx,cy,r,phase,light,gain,flags,seed) → `cd_disc` (11)
 *              with the same eight values, which the executor hands to the same
 *              c_cd_disc. Arm 2 measures that on the plate's own disc, with the
 *              eight arguments pinned by value rather than by reading the
 *              driver's state twice.
 *   the rest   NOT rewritten, and that is why they cannot differ: the dividers,
 *              the glyph marks and the text rows are the SAME bodies both
 *              painters call. They are the part of the picture this change did
 *              not move, and page.c's header says what is owed for each.
 *
 * THE TEETH (arm 3). A parity test that cannot fail proves nothing, so the one
 * migration this port REFUSED is measured here: the twelve divider lines drawn
 * through `lk_line` (op 5) instead of c_line. Op 5 is colour-bearing with a
 * frozen RGB565 payload and no alpha, so the SELECTION token (80,140,255) lands
 * as its round trip (82,142,255) — and this arm asserts that it does, channel by
 * channel, that every differing pixel is exactly that round trip, and that the
 * count is NOT zero. If a future wire gives `line` an 8-bit ink, this arm goes
 * red and the dividers can move; if the numbers move for any other reason, the
 * sentence in page.c is stale.
 *
 * THE CONFINEMENT (arm 4). The lock on this change is that no other screen
 * moved. HOME is the one screen already on a `draw` hook, so it is the leak
 * detector: its boot frame, its counters and its cost are pinned here BY VALUE
 * (0x1cc201b9395554f7, 18 ops, 120,177 touched, 726,682 cycles), and the rows
 * that still name no `draw` are checked to keep naming none (BROWSE left this
 * list when it became the third port, and PLAYLIST when it became the fourth;
 * tests/test_browse_parity.c and tests/test_playlist_parity.c hold them now).
 *
 * NOTHING IS GOLDEN HERE. Every number is computed in this run from the shipped
 * code on both sides, so this row cannot be re-baselined into agreeing. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "gyrfalcon_color.h" /* c_clear, c_dirty_reset, c_cd_disc, lk_ccanvas */
#include "gyrfalcon_ops.h"   /* gfx_rgb565_from_rgba/to_rgba: the arm-3 prediction */
#include "cd.h"              /* LK_CD_CX/CY/SCRUB_R, lk_cd_draw, lk_cd_field */
#include "leafos_core.h"     /* lk_core, lk_init, LK_CORE_ARENA_BYTES */
#include "leafos_sketch.h"   /* lk_cd_disc, lk_line, lk_sketch_flush, lk_sketch_frame */
#include "leafos_user.h"     /* lk_record_current, lk_liked_toggle */
#include "radial.h"          /* LK_RADIAL_CX/CY/BEZEL_OUT */
#include "screens/layout.h"  /* the chrome verbs both sequences call */
#include "screens/table.h"   /* lk_page: the leak check's read side */

/* The shipped page bodies. Declared here rather than through a header: the two
 * legacy hooks are no longer in the row (docs/SCREEN.md, 'the interface, one
 * struct'), so table.h does not carry them any more — and a page body is not
 * library surface, which is the same reason tests/test_home_band_parity.c
 * declares lk_home_ring itself. */
void lk_playing_draw(lk_core *c);
void lk_playing_gfx(lk_core *c);
void lk_playing_ctrl(lk_core *c);
void lk_playing_text(lk_core *c);

static int failures = 0;

#define CHECK(cond, ...)                                                           \
  do {                                                                             \
    if (!(cond)) {                                                                 \
      failures++;                                                                  \
      printf("CHECK FAILED: ");                                                    \
      printf(__VA_ARGS__);                                                         \
      printf("\n");                                                                \
    }                                                                              \
  } while (0)

static uint8_t arena_old[LK_CORE_ARENA_BYTES];
static uint8_t arena_new[LK_CORE_ARENA_BYTES];
static uint8_t arena_ref[LK_CORE_ARENA_BYTES];

static const uint8_t *at(const uint8_t *plane, int x, int y) {
  return plane + ((size_t)y * LK_COLOR_STRIDE + (size_t)x) * 3u;
}

/* ── THE TWO PAINTERS ─────────────────────────────────────────────────────
 *
 * paint_old is src/draw.c's legacy arm for a PLAYING core, assembled from the
 * shipped hooks in the order lk_draw ran them: wash, cover, gfx, (no menu hook
 * on this row), scrim, ctrl, text, the status band. paint_new is the one hook
 * the row names now. Both reset the dirty mask exactly as lk_draw does, so the
 * cost columns describe the same frame. */
static void paint_old(lk_core *c) {
  c_dirty_reset(&c->cc);
  lk_layout_wash(c);
  lk_layout_cover(c);
  if (c->reg.layers[0].visible != 0)
    lk_playing_gfx(c);
  lk_layout_scrim(c);
  if (c->reg.layers[0].visible != 0)
    lk_playing_ctrl(c);
  if (c->reg.layers[1].visible != 0)
    lk_playing_text(c);
  lk_layer_ind(c);
  (void)lk_sketch_flush(c);
}

static void paint_new(lk_core *c) {
  c_dirty_reset(&c->cc);
  lk_playing_draw(c);
  (void)lk_sketch_flush(c);
}

/* ── THE STATES ───────────────────────────────────────────────────────────
 *
 * One function per picture PLAYING can be. They are all built from the model's
 * own verbs (lk_screen_request, lk_tick with an event, lk_cd_apply_preset,
 * lk_liked_toggle, the layer flags), never by writing pixels, so the two
 * painters see the same core state by construction. */
static void st_rest(lk_core *c) {
  int i;
  lk_screen_request(c, (uint8_t)LK_SCREEN_PLAYING);
  for (i = 0; i < 40; i++)
    lk_tick(c, 0, 0);
}

static void st_paused(lk_core *c) {
  st_rest(c);
  c->playing = 0;
}

/* A long press on NEXT: the scrub window arms, the accent lands on the right
 * quadrant's glyph, and the CD plate replaces the cover in the centre. */
static void st_scrub_cd(lk_core *c) {
  lk_event hold;
  int i;
  lk_screen_request(c, (uint8_t)LK_SCREEN_PLAYING);
  lk_cd_apply_preset(c, LK_CD_HOVER, 128, 0x17, 42);
  for (i = 0; i < 5; i++)
    lk_tick(c, 0, 0);
  hold.type = (uint16_t)LK_EV_LONGPRESS;
  hold.a = 16384; /* the right quadrant, clock BAM */
  hold.b = 100;
  hold.c = 0;
  lk_tick(c, &hold, 1);
  for (i = 0; i < 10; i++)
    lk_tick(c, 0, 0);
}

/* The same hold with the plate PARKED, so the scrub's rim + hub + accent are
 * compared without the effect op on top of them. */
static void st_scrub_no_cd(lk_core *c) {
  lk_event hold;
  int i;
  lk_screen_request(c, (uint8_t)LK_SCREEN_PLAYING);
  for (i = 0; i < 5; i++)
    lk_tick(c, 0, 0);
  hold.type = (uint16_t)LK_EV_LONGPRESS;
  hold.a = 16384;
  hold.b = 100;
  hold.c = 0;
  lk_tick(c, &hold, 1);
  for (i = 0; i < 3; i++)
    lk_tick(c, 0, 0);
}

static void st_liked(lk_core *c) {
  int32_t rec;
  st_rest(c);
  rec = lk_record_current(c);
  if (rec >= 0)
    (void)lk_liked_toggle(c, rec);
}

static void st_no_face(lk_core *c) {
  st_rest(c);
  c->reg.layers[0].visible = 0;
}

static void st_no_rows(lk_core *c) {
  st_rest(c);
  c->reg.layers[1].visible = 0;
}

static void st_menu_off(lk_core *c) {
  lk_screen_request(c, (uint8_t)LK_SCREEN_PLAYING);
  lk_menu_polar_set(c, 0);
  lk_tick(c, 0, 0);
}

static void st_cover(lk_core *c) {
  static uint8_t cover[LK_COLOR_W * LK_COLOR_H];
  int i;
  for (i = 0; i < (int)sizeof(cover); i++)
    cover[i] = (uint8_t)((i * 7) & 0xFF);
  lk_screen_request(c, (uint8_t)LK_SCREEN_PLAYING);
  lk_cover_bind(c, cover, LK_COLOR_W, LK_COLOR_H);
  for (i = 0; i < 40; i++)
    lk_tick(c, 0, 0);
}

static const struct {
  const char *name;
  void (*setup)(lk_core *);
} k_states[] = {
    {"rest", st_rest},
    {"paused", st_paused},
    {"scrub_cd", st_scrub_cd},
    {"scrub_no_cd", st_scrub_no_cd},
    {"liked", st_liked},
    {"no_face", st_no_face},
    {"no_rows", st_no_rows},
    {"menu_off", st_menu_off},
    {"cover", st_cover},
};

/* ── ARM 1: THE WHOLE FRAME ───────────────────────────────────────────────
 *
 * Pixel by pixel over the work buffer, then the four identity columns. A
 * differing pixel is printed with its address and both triples, so a red says
 * WHERE the picture moved instead of that it did. */
struct framecmp {
  int work_diff;
  int panel_diff;
  int first_x, first_y;
  uint8_t old_px[3], new_px[3];
};

static void frame_cmp(lk_core *a, lk_core *b, struct framecmp *out) {
  int x, y;
  memset(out, 0, sizeof(*out));
  out->first_x = -1;
  for (y = 0; y < LK_COLOR_H; y++) {
    for (x = 0; x < LK_COLOR_W; x++) {
      const uint8_t *pa = at(a->cc.work, x, y);
      const uint8_t *pb = at(b->cc.work, x, y);
      uint8_t qa, qb;
      if (pa[0] == pb[0] && pa[1] == pb[1] && pa[2] == pb[2]) {
        qa = lk_color_quant_px(pa[0], pa[1], pa[2], x, y, 1);
        qb = lk_color_quant_px(pb[0], pb[1], pb[2], x, y, 1);
        if (qa != qb)
          out->panel_diff += 1;
        continue;
      }
      out->work_diff += 1;
      if (out->first_x < 0) {
        out->first_x = x;
        out->first_y = y;
        out->old_px[0] = pa[0];
        out->old_px[1] = pa[1];
        out->old_px[2] = pa[2];
        out->new_px[0] = pb[0];
        out->new_px[1] = pb[1];
        out->new_px[2] = pb[2];
      }
      qa = lk_color_quant_px(pa[0], pa[1], pa[2], x, y, 1);
      qb = lk_color_quant_px(pb[0], pb[1], pb[2], x, y, 1);
      if (qa != qb)
        out->panel_diff += 1;
    }
  }
}

static void gate_frame_parity(void) {
  size_t s;
  int total = 0;
  int states = (int)(sizeof(k_states) / sizeof(k_states[0]));

  for (s = 0; s < sizeof(k_states) / sizeof(k_states[0]); s++) {
    lk_core *a;
    lk_core *b;
    struct framecmp d;
    uint64_t ha, hb;
    int ops, touched, cycles;

    memset(arena_old, 0, sizeof(arena_old));
    memset(arena_new, 0, sizeof(arena_new));
    a = lk_init(arena_old, sizeof(arena_old), &LK_PROFILE_KIN_BASE);
    b = lk_init(arena_new, sizeof(arena_new), &LK_PROFILE_KIN_BASE);
    CHECK(a != 0 && b != 0, "%s: both arenas init", k_states[s].name);
    if (a == 0 || b == 0)
      continue;
    k_states[s].setup(a);
    k_states[s].setup(b);

    paint_old(a);
    paint_new(b);
    frame_cmp(a, b, &d);
    c_quantize_frame(&a->cc, a->reg.tokens.dither != 0 ? 1 : 0);
    c_quantize_frame(&b->cc, b->reg.tokens.dither != 0 ? 1 : 0);
    ha = lk_frame_hash(a);
    hb = lk_frame_hash(b);
    ops = a->cc.gfx_ops;
    touched = a->cc.touched_pixels;
    cycles = 4000 + touched * 6 + ops * 90;

    printf("PLAYINGPARITY %-12s work_diff=%d panel_diff=%d ops=%d/%d "
           "touched=%d/%d cycles=%d/%d frame=%016llx/%016llx\n",
           k_states[s].name, d.work_diff, d.panel_diff, a->cc.gfx_ops,
           b->cc.gfx_ops, a->cc.touched_pixels, b->cc.touched_pixels, cycles,
           4000 + b->cc.touched_pixels * 6 + b->cc.gfx_ops * 90,
           (unsigned long long)ha, (unsigned long long)hb);

    CHECK(d.work_diff == 0,
          "%s: the new draw must paint the pixels the old painter painted — "
          "%d work-buffer position(s) differ, first at (%d,%d) old=%02x%02x%02x "
          "new=%02x%02x%02x",
          k_states[s].name, d.work_diff, d.first_x, d.first_y, d.old_px[0],
          d.old_px[1], d.old_px[2], d.new_px[0], d.new_px[1], d.new_px[2]);
    CHECK(d.panel_diff == 0, "%s: %d RGB222 panel byte(s) differ",
          k_states[s].name, d.panel_diff);
    CHECK(ha == hb, "%s: frame hash moved %016llx -> %016llx", k_states[s].name,
          (unsigned long long)ha, (unsigned long long)hb);
    CHECK(a->cc.gfx_ops == b->cc.gfx_ops,
          "%s: gfx_ops moved %d -> %d (the port must not add or drop a draw)",
          k_states[s].name, a->cc.gfx_ops, b->cc.gfx_ops);
    CHECK(a->cc.touched_pixels == b->cc.touched_pixels,
          "%s: touched_pixels moved %d -> %d", k_states[s].name,
          a->cc.touched_pixels, b->cc.touched_pixels);
    total += d.work_diff;
  }
  printf("PLAYINGPARITYTOTAL states=%d differing_work_positions=%d\n", states,
         total);
}

/* ── ARM 2: THE CD FACE IS ONE OP ─────────────────────────────────────────
 *
 * The plate is the only face in the product whose every pixel is an EFFECT's
 * arithmetic, and it moved from a canvas call to op 11. Two claims, both
 * measured on the plate's own disc, in a cleared work plane:
 *
 *   2a  the VERB's eight arguments are the canvas call's eight, in the same
 *       order — `lk_cd_disc(cx,cy,r,phase,light,gain,flags,seed)` through the
 *       real executor against `c_cd_disc` called directly with those values.
 *       Each value is chosen distinctively so a transposition shows.
 *   2b  the ADAPTER emits the driver's state: `lk_cd_draw` (the shipped path,
 *       which reads morpho's state) against a direct call built from
 *       lk_cd_field's readback — the reader cd.h documents as the honest mirror
 *       of what the device is running.
 */
static void paint_cd_reference(lk_core *c, int32_t phase, int32_t light,
                               int32_t gain, int32_t flags, int32_t seed) {
  c_dirty_reset(&c->cc);
  c_clear(&c->cc, (lk_rgba){0u, 0u, 0u, 255u});
  c_cd_disc(&c->cc, LK_CD_CX, LK_CD_CY, LK_CD_SCRUB_R, (int)phase, (int)light,
            (int)gain, (int)flags, (int)seed);
}

static int disc_cmp(const lk_core *a, const lk_core *b) {
  int x, y;
  int n = 0;
  for (y = LK_CD_CY - LK_CD_SCRUB_R; y <= LK_CD_CY + LK_CD_SCRUB_R; y++) {
    for (x = LK_CD_CX - LK_CD_SCRUB_R; x <= LK_CD_CX + LK_CD_SCRUB_R; x++) {
      const uint8_t *pa = at(a->cc.work, x, y);
      const uint8_t *pb = at(b->cc.work, x, y);
      if (pa[0] != pb[0] || pa[1] != pb[1] || pa[2] != pb[2])
        n += 1;
    }
  }
  return n;
}

static void gate_cd_op(void) {
  /* Distinctive values: phase crosses the BAM16 half, light sits in another
   * quadrant, gain is not 128, flags is the documented packed word and seed is
   * not zero — a swap of any two of them paints a different disc. */
  const int32_t phase = 0x8000;
  const int32_t light = 0x2000;
  const int32_t gain = 200;
  const int32_t flags = 0x2B;
  const int32_t seed = 9;
  lk_core *a;
  lk_core *b;

  memset(arena_ref, 0, sizeof(arena_ref));
  memset(arena_new, 0, sizeof(arena_new));
  a = lk_init(arena_ref, sizeof(arena_ref), &LK_PROFILE_KIN_BASE);
  b = lk_init(arena_new, sizeof(arena_new), &LK_PROFILE_KIN_BASE);
  CHECK(a != 0 && b != 0, "cd: both arenas init");
  if (a == 0 || b == 0)
    return;

  /* 2a: the verb, in the documented order. */
  paint_cd_reference(a, phase, light, gain, flags, seed);
  c_dirty_reset(&b->cc);
  c_clear(&b->cc, (lk_rgba){0u, 0u, 0u, 255u});
  (void)lk_cd_disc(b, (int16_t)LK_CD_CX, (int16_t)LK_CD_CY,
                   (uint16_t)LK_CD_SCRUB_R, (uint16_t)phase, (uint16_t)light,
                   (uint8_t)gain, (uint8_t)flags, (uint8_t)seed);
  (void)lk_sketch_flush(b);
  {
    int n = disc_cmp(a, b);
    printf("PLAYINGCD verb phase=%d light=%d gain=%d flags=%d seed=%d "
           "differing=%d\n",
           (int)phase, (int)light, (int)gain, (int)flags, (int)seed, n);
    CHECK(n == 0,
          "cd_disc (op 11) must paint what c_cd_disc paints for the same eight "
          "arguments — %d pixel(s) of the plate differ",
          n);
  }

  /* 2b: the adapter, from the driver's own state. */
  lk_cd_reset(b);
  lk_cd_apply_preset(b, LK_CD_DRIFT, 190, 0x2A, 11);
  {
    int i;
    for (i = 0; i < 7; i++)
      lk_tick(b, 0, 0);
  }
  paint_cd_reference(a, lk_cd_field(b, 1), lk_cd_field(b, 3),
                     lk_cd_field(b, 4), lk_cd_field(b, 5), lk_cd_field(b, 6));
  c_dirty_reset(&b->cc);
  c_clear(&b->cc, (lk_rgba){0u, 0u, 0u, 255u});
  lk_cd_draw(b);
  {
    int n = disc_cmp(a, b);
    printf("PLAYINGCD adapter phase=%d light=%d gain=%d flags=%d seed=%d "
           "differing=%d\n",
           (int)lk_cd_field(b, 1), (int)lk_cd_field(b, 3),
           (int)lk_cd_field(b, 4), (int)lk_cd_field(b, 5),
           (int)lk_cd_field(b, 6), n);
    CHECK(n == 0,
          "lk_cd_draw must emit the driver's state as one op — %d pixel(s) of "
          "the plate differ",
          n);
  }

  /* 2c: a PARKED face draws nothing and emits nothing. Both sides are FRESH
   * cores, so "nothing was emitted" is a claim about this call and not about a
   * segment an earlier arm happened to leave closed. */
  {
    lk_core *ref;
    size_t len_before = 0;
    size_t len_after = 0;
    int n;
    memset(arena_old, 0, sizeof(arena_old));
    memset(arena_new, 0, sizeof(arena_new));
    ref = lk_init(arena_old, sizeof(arena_old), &LK_PROFILE_KIN_BASE);
    b = lk_init(arena_new, sizeof(arena_new), &LK_PROFILE_KIN_BASE);
    CHECK(ref != 0 && b != 0, "cd parked: both arenas init");
    if (ref != 0 && b != 0) {
      lk_cd_reset(b); /* the parked defaults: enabled 0 */
      c_dirty_reset(&ref->cc);
      c_clear(&ref->cc, (lk_rgba){0u, 0u, 0u, 255u});
      c_dirty_reset(&b->cc);
      c_clear(&b->cc, (lk_rgba){0u, 0u, 0u, 255u});
      /* lk_init draws a frame of its own, so "emitted nothing" is a claim
       * about THIS call: the closed segment is the same bytes before and after. */
      (void)lk_sketch_frame(b, &len_before);
      lk_cd_draw(b);
      (void)lk_sketch_frame(b, &len_after);
      n = disc_cmp(ref, b);
      printf("PLAYINGCD parked differing=%d closed=%zu->%zu ops=%d/%d\n", n,
             len_before, len_after, ref->cc.gfx_ops, b->cc.gfx_ops);
      CHECK(n == 0, "a parked CD face must paint nothing (%d differ)", n);
      CHECK(len_after == len_before,
            "a parked CD face must close no segment (%zu -> %zu bytes)",
            len_before, len_after);
      CHECK(b->cc.gfx_ops == ref->cc.gfx_ops,
            "a parked CD face must issue no draw call (%d vs %d)",
            b->cc.gfx_ops, ref->cc.gfx_ops);
    }
  }
}

/* ── ARM 3: THE TEETH — THE MIGRATION THIS PORT REFUSED ───────────────────
 *
 * The twelve dividers through `lk_line` (op 5) instead of c_line, on the same
 * core and the same coordinates. Every differing pixel must be the exact token
 * on the old side and its RGB565 round trip on the new side, the count must be
 * non-zero, and the panel must move too — because that is the sentence in
 * page.c that keeps those twelve lines on the canvas. */
static void gate_divider_teeth(void) {
  static const int8_t k_dir[4][2] = {{1, -1}, {1, 1}, {-1, 1}, {-1, -1}};
  lk_core *a;
  lk_core *b;
  lk_rgba ink;
  lk_rgba trip;
  int q, w;
  int work_diff = 0;
  int panel_diff = 0;
  int unexplained = 0;

  memset(arena_ref, 0, sizeof(arena_ref));
  memset(arena_new, 0, sizeof(arena_new));
  a = lk_init(arena_ref, sizeof(arena_ref), &LK_PROFILE_KIN_BASE);
  b = lk_init(arena_new, sizeof(arena_new), &LK_PROFILE_KIN_BASE);
  CHECK(a != 0 && b != 0, "teeth: both arenas init");
  if (a == 0 || b == 0)
    return;

  ink.a = (uint8_t)LEAFOS_STYLE_ACCENT_ALPHA;
  ink.r = a->reg.tokens.ac_r;
  ink.g = a->reg.tokens.ac_g;
  ink.b = a->reg.tokens.ac_b;
  trip = gfx_rgb565_to_rgba(gfx_rgb565_from_rgba(ink));

  c_dirty_reset(&a->cc);
  c_clear(&a->cc, (lk_rgba){0u, 0u, 0u, 255u});
  c_dirty_reset(&b->cc);
  c_clear(&b->cc, (lk_rgba){0u, 0u, 0u, 255u});
  for (q = 0; q < 4; q++) {
    int dx = (int)k_dir[q][0];
    int dy = (int)k_dir[q][1];
    for (w = 0; w < 3; w++) {
      const int16_t x0 = (int16_t)(LK_RADIAL_CX + dx * 63 + w);
      const int16_t y0 = (int16_t)(LK_RADIAL_CY + dy * 63);
      const int16_t x1 = (int16_t)(LK_RADIAL_CX + dx * 83 + w);
      const int16_t y1 = (int16_t)(LK_RADIAL_CY + dy * 83);
      c_line(&a->cc, x0, y0, x1, y1, lk_cpaint_solid(ink));
      (void)lk_line(b, x0, y0, x1, y1, 1u, ink);
    }
  }
  (void)lk_sketch_flush(b);

  {
    int x, y;
    for (y = 0; y < LK_COLOR_H; y++) {
      for (x = 0; x < LK_COLOR_W; x++) {
        const uint8_t *pa = at(a->cc.work, x, y);
        const uint8_t *pb = at(b->cc.work, x, y);
        if (pa[0] == pb[0] && pa[1] == pb[1] && pa[2] == pb[2]) {
          if (lk_color_quant_px(pa[0], pa[1], pa[2], x, y, 1) !=
              lk_color_quant_px(pb[0], pb[1], pb[2], x, y, 1))
            panel_diff += 1;
          continue;
        }
        work_diff += 1;
        if (pa[0] != ink.r || pa[1] != ink.g || pa[2] != ink.b ||
            pb[0] != trip.r || pb[1] != trip.g || pb[2] != trip.b)
          unexplained += 1;
        if (lk_color_quant_px(pa[0], pa[1], pa[2], x, y, 1) !=
            lk_color_quant_px(pb[0], pb[1], pb[2], x, y, 1))
          panel_diff += 1;
      }
    }
  }

  printf("PLAYINGTEETH token=%02x%02x%02x roundtrip=%02x%02x%02x "
         "work_diff=%d panel_diff=%d unexplained=%d\n",
         ink.r, ink.g, ink.b, trip.r, trip.g, trip.b, work_diff, panel_diff,
         unexplained);
  CHECK(unexplained == 0,
        "the only difference a `line` migration may make is the token's RGB565 "
        "round trip — %d pixel(s) differ for another reason",
        unexplained);
  CHECK(work_diff > 0,
        "the divider drift has stopped happening (%d differing positions): the "
        "sentence in page.c that keeps the dividers on the canvas is stale, and "
        "they can move to the wire",
        work_diff);
  CHECK(panel_diff > 0,
        "the drift does not reach the panel (%d bytes): re-measure page.c's "
        "claim, which says it does",
        panel_diff);
}

/* ── ARM 4: THE CONFINEMENT ───────────────────────────────────────────────
 *
 * The lock: no other screen moved, and HOME must be exactly what it was. HOME
 * is the only other page on a `draw` hook, so it is the leak detector — and
 * SETTINGS, the one row still on the legacy arm, must still name no `draw`. */
static void gate_confinement(void) {
  lk_core *h;
  const lk_cost *k;
  memset(arena_ref, 0, sizeof(arena_ref));
  h = lk_init(arena_ref, sizeof(arena_ref), &LK_PROFILE_KIN_BASE);
  CHECK(h != 0, "confinement: the arena init");
  if (h == 0)
    return;
  lk_tick(h, 0, 0); /* the boot frame: HOME, menu on, nothing bound */
  k = lk_cost(h);
  printf("PLAYINGHOME frame=%016llx ops=%d touched=%d cycles=%d\n",
         (unsigned long long)lk_frame_hash(h), h->cc.gfx_ops,
         h->cc.touched_pixels, k != 0 ? k->cycles_est : -1);
  CHECK(lk_frame_hash(h) == 0x1cc201b9395554f7ull,
        "HOME's frame moved: the PLAYING port leaked into another page");
  CHECK(h->cc.gfx_ops == 18, "HOME's gfx_ops moved from 18 (got %d)",
        h->cc.gfx_ops);
  CHECK(h->cc.touched_pixels == 120177,
        "HOME's touched_pixels moved from 120177 (got %d)",
        h->cc.touched_pixels);
  CHECK(k != 0 && k->cycles_est == 726682,
        "HOME's cycles_est moved from 726682 (got %d)",
        k != 0 ? k->cycles_est : -1);

  /* THE LIST IS EMPTY, so it is not written as one. Every earlier port's
   * confinement arm ended with a `k_legacy[]` array naming the rows still on
   * the five passes, and SETTINGS was the last name in this file's copy of it.
   * The port that took SETTINGS onto `draw` (src/screens/settings/page.c,
   * lk_settings_page_draw) emptied that array, so the claim is a WALK now: every
   * LK_SCREEN_* id names `draw` and no legacy hook. HOME, pinned here BY VALUE,
   * is this port's leak detector; BROWSE, PLAYLIST and HISTORY left this list in
   * their own changes (src/screens/browse/page.c, playlist/page.c,
   * history/page.c) and tests/test_browse_parity.c, tests/test_playlist_parity.c
   * and tests/test_history_parity.c own those screens' parity and confinement
   * arms. */
  {
    int sid;
    for (sid = 0; sid < (int)LK_SCREEN_COUNT; sid++) {
      const lk_screen_page *p = lk_page((uint8_t)sid);
      CHECK(p != 0 && p->draw != 0,
            "screen %d names no `draw` hook: every row is on the whole-frame "
            "arm now (SETTINGS was the last one on the legacy passes)",
            sid);
      CHECK(p != 0 && p->gfx == 0 && p->menu == 0 && p->ctrl == 0 &&
                p->text == 0,
            "screen %d still names a legacy pass: lk_draw runs one arm or the "
            "other, so one of them would be dead",
            sid);
    }
  }
  /* And PLAYING's row is the one that moved: `draw`, and none of the five. */
  {
    const lk_screen_page *p = lk_page((uint8_t)LK_SCREEN_PLAYING);
    CHECK(p != 0 && p->draw == lk_playing_draw,
          "PLAYING's row must name the page's draw hook");
    CHECK(p != 0 && p->gfx == 0 && p->ctrl == 0 && p->text == 0 && p->menu == 0,
          "PLAYING's row still names a legacy pass: the table would draw it "
          "twice, or never");
  }
}

int main(void) {
  gate_frame_parity();
  gate_cd_op();
  gate_divider_teeth();
  gate_confinement();
  if (failures != 0) {
    printf("playing-parity: FAIL (%d check(s))\n", failures);
    return 1;
  }
  printf("playing-parity: OK (the old painter and lk_playing_draw agree on "
         "every pixel of every PLAYING state, the CD plate is one op, and the "
         "divider drift is measured rather than assumed)\n");
  return 0;
}
