/* test_settings_parity.c — SETTINGS' OLD sequence and its NEW one draw(), on
 * the same core and the same picture, diffed pixel by pixel.
 *
 * WHY THIS FILE EXISTS. SETTINGS' row in src/screens/table.h moved from the
 * legacy passes (`menu: lk_settings_menu`, `ctrl: lk_settings_ctrl`, sequenced
 * by src/draw.c lk_draw) to ONE `draw` hook,
 * src/screens/settings/page.c lk_settings_page_draw. NOT ONE EMISSION CHANGED
 * SUBSTRATE in this port: the centre composer is still lk_medallion_draw
 * (src/layers.c), the name line is still lk_settings_ctrl's
 * lk_text_draw_styled run, and the chrome around them is the layout's wash,
 * cover site, scrim and status band. So the claim is narrow and it is
 * absolute: the FRAME DID NOT MOVE. A frame hash can only say "the frame
 * moved"; the way to check a claim about pixels is to run BOTH sequences over
 * the SAME model and diff them.
 *
 * ── WHAT SETTINGS ADDS TO THE FIVE PORTS THAT CAME BEFORE IT ─────────────
 *
 * This is the FIRST page whose frame carries a control ABOVE the scrim as well
 * as a face BELOW it, so this is the first parity row where the SCRIM's
 * position is part of the claim rather than a chrome verb both sides call in
 * the same place. `paint_old` assembles the legacy sequence exactly as
 * src/draw.c ran it for a SETTINGS core — and exactly as src/layers.c gated it:
 *
 *   wash, cover, lk_settings_menu under (layers[2].visible && menu_polar),
 *   scrim, lk_settings_ctrl under THE SAME two gates, band
 *
 * `paint_new` is the shipped lk_settings_page_draw. Both reset the dirty mask
 * exactly as lk_draw does, so the cost columns describe the same frame. The
 * `gfx` and `text` passes are absent from BOTH because SETTINGS' row named
 * neither and never did — that is the row's fact, not this file's omission.
 * `lk_layer_ind` is not a row hook either; it belongs to the layout
 * (src/screens/layout.c) and both sequences call it directly.
 *
 * WHY THE TOUCHED STATE IS THE ONE THAT MATTERS HERE, and what it costs to make
 * it mean something. lk_settings_ctrl returns EARLY when a 1:1 cover is bound
 * (the composer owns those pixels), and lk_text_draw_styled draws NOTHING
 * against an unbound face — so a touched frame with no art bound and no text
 * face would be a state in which the thing under test paints no ink at all.
 * This file therefore BINDS A TEXT FACE (a seven-glyph fixture, below) in every
 * state and keeps one state with NO art bound, which is the only state where
 * the name line is drawn at all. Arm 3 proves both halves of that: the name line
 * inks pixels in that state, and drawing it UNDER the scrim instead of over it
 * moves them. Without arm 3 the "touched frame" state would be a claim about a
 * verb that painted nothing.
 *
 * WHAT IS COMPARED. Over the RGB888 work buffer, the RGB222 panel bytes,
 * gfx_ops, touched_pixels, cycles_est and the frame hash, in six states:
 *
 *   settled       screen requested, five ticks, nothing bound — the composer's
 *                 unbound placeholder (rim, BASE disc, pip) plus the name line
 *   cover         a bound cover: the composer draws IT (`lk_pack_draw_medallion`
 *                 falls through to `lk_cover_blit_medallion`), and the name line
 *                 early-returns
 *   layers_off    the menu layer's visibility flag off: no composer, no name
 *                 line, the wash + scrim + band
 *   menu_off      the polar-menu switch off: the same frame, by the other gate
 *   scrim         no art, TOUCHED: the scrim lands at a non-zero alpha BETWEEN
 *                 the composer and the name line — the state that catches
 *                 drawing the name line under the scrim
 *   cover_scrim   a bound cover AND a touch: the scrim over the art, and no name
 *                 line to be on the wrong side of it
 *
 * WHAT IS NOT COMPARED, because it is not the same on both sides by
 * construction: nothing. The two painters differ only in which FUNCTION
 * sequences the calls.
 *
 * NOTHING IS GOLDEN HERE except the confinement pins in arm 5 and the readback
 * values in arm 4, which are other screens' frames / a frozen wire fact and
 * deliberately do not move when SETTINGS' frame does. Every SETTINGS number is
 * computed in this run from the shipped code on both sides, so this row cannot
 * be re-baselined into agreeing with itself.
 *
 * WHAT THIS ROW DOES NOT PROVE, stated rather than implied: the CENTRE
 * COMPOSER'S COVER / MEDALLION ART is still canvas paint inside
 * lk_medallion_draw — the pack's dithered blit, the cover's 176x176
 * area-averaged snapshot and the unbound placeholder's `pen_disc` ops — because
 * the resource store cannot hold a 61,952 B medallion against its 2,048 B LOD
 * window (`gyrfalcon.res-store-budget`); and the NAME LINE is
 * lk_text_draw_styled, the MSDF façade, which is `leafos.text-blit-on-wire`'s
 * fork to decide. Both are inside bodies this change CALLS and does not touch,
 * so nothing moved onto the wire: no new op, no opcode, no export.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "gyrfalcon_color.h" /* c_dirty_reset, c_quantize_frame, lk_color_quant_px */
#include "leafos_browse.h"   /* lk_browse_set: the BROWSE confinement frame */
#include "leafos_core.h"     /* lk_core, lk_init, lk_frame_hash, lk_cost, the
                              * text-bind verbs the name line needs */
#include "leafos_sketch.h"   /* lk_sketch_flush: the segment lk_draw closes */
#include "leafos_user.h"     /* lk_user_load (the HISTORY pin), lk_playlist_create */
#include "screens/layout.h"  /* the chrome verbs both sequences call */
#include "screens/table.h"   /* lk_page + lk_settings_page_draw's declaration */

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

/* ── THE TEXT FACE THE NAME LINE NEEDS ────────────────────────────────────
 *
 * lk_text_draw_styled refuses BEFORE laying out when the core has no atlas or
 * no metrics (src/text_raster.c), so a parity row that never binds a face would
 * compare two sequences in which lk_settings_ctrl paints nothing. That is not
 * this screen's frame — the shipped host binds the baked Book face — so this
 * fixture binds a face the shipped sampler accepts: a 64x64 atlas of 32x32
 * integer distance-field discs, built exactly as tests/test_core.c builds its
 * PLAYING face (the same ring construction, all three channels equal so the
 * median is identity), and a SEVEN-GLYPH metrics table for the letters the
 * screen's own name needs, in strictly ascending codepoint order (the binary
 * search's contract, include/leafos/lk_text_metrics.h).
 *
 * The glyphs are space, E, G, I, N, S, T — "SETTINGS" uppercased, and nothing
 * else. The advances are the Book's numbers as tests/test_core.c carries them,
 * with ONE exception stated rather than hidden: that 24-glyph subset has no
 * "T", so T's advance here is the width of its own 32 px cell class and NOT a
 * measurement of the Book. It cannot affect this row: both painters run over
 * THIS face, so the pixels are compared against pixels drawn with the same
 * numbers, and no frame hash is committed. */
#define SET_ATLAS_W 64
#define SET_ATLAS_H 64
#define SET_GLYPHS 7

static uint8_t g_atlas[SET_ATLAS_W * SET_ATLAS_H * 3];
static sepia_glyph_t g_glyphs[SET_GLYPHS];
static sepia_font_t g_font;
static int g_face_built = 0;

/* codepoint, advance (fu), ink-top (fu). Ascending by codepoint. */
static const int16_t k_adv[SET_GLYPHS][3] = {
    {0x0020, 219, 0},     /* space: no ink */
    {0x0045, 603, -715},  /* E */
    {0x0047, 729, -715},  /* G */
    {0x0049, 225, -715},  /* I */
    {0x004E, 703, -715},  /* N */
    {0x0053, 616, -715},  /* S */
    {0x0054, 620, -715},  /* T — see the note above */
};

static void text_face_build(void) {
  int x, y, i;
  if (g_face_built != 0)
    return;
  g_face_built = 1;
  for (y = 0; y < SET_ATLAS_H; y++) {
    for (x = 0; x < SET_ATLAS_W; x++) {
      size_t p = ((size_t)y * SET_ATLAS_W + (size_t)x) * 3u;
      int cx = (x & 31) * 2 + 1 - 32;
      int cy = (y & 31) * 2 + 1 - 32;
      int d2 = cx * cx + cy * cy;
      int r2 = 18 * 18;
      int ring = (d2 - r2) / 72;
      int v2 = 128 - ring * 32;
      unsigned char v;
      if (v2 < 0)
        v2 = 0;
      if (v2 > 255)
        v2 = 255;
      v = (unsigned char)v2;
      g_atlas[p + 0] = v;
      g_atlas[p + 1] = v;
      g_atlas[p + 2] = v;
    }
  }
  for (i = 0; i < SET_GLYPHS; i++) {
    sepia_glyph_t *g = &g_glyphs[i];
    g->codepoint = (uint16_t)k_adv[i][0];
    g->adv_fu = k_adv[i][1];
    g->bear_x_fu = 0;
    g->bear_y_fu = k_adv[i][2];
    g->atlas_x = 0;
    g->atlas_y = 0;
    g->w_px = 32;
    g->h_px = 32;
    g->atlas_index = (uint16_t)(i + 1);
    g->flags = i == 0 ? 0u : 1u; /* the space has no ink */
    g->reserved = 0u;
  }
  g_font.glyphs = g_glyphs;
  g_font.glyph_count = (uint32_t)SET_GLYPHS;
  g_font.kerns = 0;
  g_font.kern_count = 0u;
  g_font.upm = 1000;
  g_font.ascender_fu = 958;
  g_font.descender_fu = -242;
  g_font.linegap_fu = 0;
  g_font.pxrange_q8 = 1024;
  g_font.bake_px = 32;
  g_font.reserved[0] = 0;
  g_font.reserved[1] = 0;
  g_font.reserved[2] = 0;
}

/* Bind the fixture face. Same table, same atlas buffer, on BOTH cores: the
 * buffers are read-only to the sampler and the two cores must see one face or
 * the comparison would be about the face and not about the frame. */
static void text_bind(lk_core *c) {
  text_face_build();
  lk_text_bind_metrics(c, &g_font);
  CHECK(lk_text_bind_atlas(c, g_atlas, SET_ATLAS_W, SET_ATLAS_H) != 0,
        "the seven-glyph fixture face must bind (the name line needs it)");
}

/* ── THE TWO SEQUENCES ────────────────────────────────────────────────────
 *
 * paint_old is src/draw.c's legacy arm for a SETTINGS core: wash, cover, the
 * composer under the two gates lk_layer_menu applied, the scrim, the name line
 * under the same two gates lk_layer_ctrl applied, the band. paint_new is the
 * one hook the row names now. */
static int halves_on(const lk_core *c) {
  return c->reg.layers[2].visible != 0 && c->menu_polar != 0;
}

static void paint_old(lk_core *c) {
  c_dirty_reset(&c->cc);
  lk_layout_wash(c);
  lk_layout_cover(c);
  if (halves_on(c))
    lk_settings_menu(c); /* the composer: below the scrim */
  lk_layout_scrim(c);
  if (halves_on(c))
    lk_settings_ctrl(c); /* the name line: above the scrim */
  lk_layer_ind(c);
  (void)lk_sketch_flush(c);
}

static void paint_new(lk_core *c) {
  c_dirty_reset(&c->cc);
  lk_settings_page_draw(c);
  (void)lk_sketch_flush(c);
}

/* ── THE STATES ───────────────────────────────────────────────────────────
 *
 * One function per picture SETTINGS can be. They are built from the model's own
 * verbs (lk_screen_request, lk_cover_bind, lk_menu_polar_set, lk_tick), never
 * by writing pixels or a selection field, so the two painters see the same core
 * state by construction. Every state goes through the screen first and then
 * ticks, so the status band's clock and its hint are the tick's answer on both
 * cores rather than a coincidence of construction order. */
static void go(lk_core *c) {
  int i;
  text_bind(c);
  lk_screen_request(c, (uint8_t)LK_SCREEN_SETTINGS);
  for (i = 0; i < 5; i++)
    lk_tick(c, 0, 0);
}

/* A cover the composer can resample: one byte per pixel, the same synthetic
 * ramp tests/test_playing_parity.c binds. Bind through the core's own verb so
 * the snapshot, the stride and the height are the shipped ones. */
static void bind_cover(lk_core *c) {
  static uint8_t cover[LK_COLOR_W * LK_COLOR_H];
  int i;
  for (i = 0; i < (int)sizeof(cover); i++)
    cover[i] = (uint8_t)((i * 7) & 0xFF);
  lk_cover_bind(c, cover, LK_COLOR_W, LK_COLOR_H);
}

/* The unbound picture: the composer's rim + BASE disc + pip, and the name line
 * over the hub. */
static void st_settled(lk_core *c) { go(c); }

/* A bound cover: the composer draws IT (pack -> cover -> placeholder order, see
 * lk_medallion_draw) and lk_settings_ctrl early-returns, so this picture has no
 * name line at all. */
static void st_cover(lk_core *c) {
  int i;
  go(c);
  bind_cover(c);
  for (i = 0; i < 2; i++)
    lk_tick(c, 0, 0);
}

static void st_layers_off(lk_core *c) {
  go(c);
  c->reg.layers[2].visible = 0;
  lk_tick(c, 0, 0);
}

static void st_menu_off(lk_core *c) {
  go(c);
  lk_menu_polar_set(c, 0);
  lk_tick(c, 0, 0);
}

/* A touched frame with NO art bound: the scrim paints at a non-zero alpha
 * exactly where the name line will land, on the far side of the seam from the
 * composer. The stamp is the shipped one (touch at tick + 1, so age 0 on the
 * frame drawn at `tick`), which is alpha 32 — non-zero, and small enough that
 * getting the order WRONG is still a difference rather than a coincidence. */
static void st_scrim(lk_core *c) {
  go(c);
  c->scrim_touch = c->tick + 1u;
  lk_tick(c, 0, 0);
}

/* A bound cover AND a touch: the scrim over the art, with no name line for the
 * seam to be on the wrong side of. */
static void st_cover_scrim(lk_core *c) {
  go(c);
  bind_cover(c);
  c->scrim_touch = c->tick + 1u;
  lk_tick(c, 0, 0);
}

static const struct {
  const char *name;
  void (*setup)(lk_core *);
} k_states[] = {
    {"settled", st_settled},   {"cover", st_cover},
    {"layers_off", st_layers_off}, {"menu_off", st_menu_off},
    {"scrim", st_scrim},       {"cover_scrim", st_cover_scrim},
};

/* ── ARM 1: THE WHOLE FRAME ───────────────────────────────────────────────
 *
 * Pixel by pixel over the work buffer, then the same walk over the RGB222 bytes
 * the quantiser would send, then the four identity columns. A differing pixel is
 * printed with its address and both triples, so a red says WHERE the picture
 * moved instead of that it did. */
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
      qa = lk_color_quant_px(pa[0], pa[1], pa[2], x, y, 1);
      qb = lk_color_quant_px(pb[0], pb[1], pb[2], x, y, 1);
      if (qa != qb)
        out->panel_diff += 1;
      if (pa[0] == pb[0] && pa[1] == pb[1] && pa[2] == pb[2])
        continue;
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
    const lk_cost *ka;
    const lk_cost *kb;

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
    /* The cost report of the frame just painted, on both sides, through the
     * shipped estimator — the same three numbers lk_tick publishes. */
    lk_cost_fill(a);
    lk_cost_fill(b);
    ka = lk_cost(a);
    kb = lk_cost(b);

    printf("SETTINGSPARITY %-12s work_diff=%d panel_diff=%d ops=%d/%d "
           "touched=%d/%d cycles=%d/%d frame=%016llx/%016llx\n",
           k_states[s].name, d.work_diff, d.panel_diff, a->cc.gfx_ops,
           b->cc.gfx_ops, a->cc.touched_pixels, b->cc.touched_pixels,
           ka != 0 ? ka->cycles_est : -1, kb != 0 ? kb->cycles_est : -1,
           (unsigned long long)ha, (unsigned long long)hb);

    CHECK(d.work_diff == 0,
          "%s: the new draw must paint the pixels the old sequence painted — "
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
    CHECK(ka != 0 && kb != 0 && ka->cycles_est == kb->cycles_est,
          "%s: cycles_est moved %d -> %d", k_states[s].name,
          ka != 0 ? ka->cycles_est : -1, kb != 0 ? kb->cycles_est : -1);
    total += d.work_diff;
  }
  printf("SETTINGSPARITYTOTAL states=%d differing_work_positions=%d\n", states,
         total);
  CHECK(total == 0, "the port moved %d work-buffer position(s) in total", total);
}

/* ── ARM 2: THE TWO GATES ARE THE ONLY THING THE PAGE DECIDES ─────────────
 *
 * lk_layer_menu refused twice before it called the composer
 * (layers[2].visible, then menu_polar) and lk_layer_ctrl refused twice with the
 * same two, because SETTINGS' row declares LK_PAGE_FACE_MENU. The page kept
 * both, as one expression, and this arm pins what "off" means: the frame is
 * EXACTLY the chrome the page still owes every screen — wash, cover site,
 * scrim, band — on both switches. If the page ever drew either half
 * unconditionally, or skipped a chrome verb when the halves were hidden, this
 * arm is the one that says so by pixels rather than by reading the source.
 *
 * It is stronger on this row than on the four before it: the states it runs have
 * a bound text face and NO art, so the half above the scrim is INK here. */
static void paint_chrome_only(lk_core *c) {
  c_dirty_reset(&c->cc);
  lk_layout_wash(c);
  lk_layout_cover(c);
  lk_layout_scrim(c);
  lk_layer_ind(c);
  (void)lk_sketch_flush(c);
}

static void one_gate(const char *name, void (*setup)(lk_core *)) {
  lk_core *a;
  lk_core *b;
  struct framecmp d;

  memset(arena_ref, 0, sizeof(arena_ref));
  memset(arena_new, 0, sizeof(arena_new));
  a = lk_init(arena_ref, sizeof(arena_ref), &LK_PROFILE_KIN_BASE);
  b = lk_init(arena_new, sizeof(arena_new), &LK_PROFILE_KIN_BASE);
  CHECK(a != 0 && b != 0, "%s: both arenas init", name);
  if (a == 0 || b == 0)
    return;
  setup(a);
  setup(b);
  paint_chrome_only(a);
  paint_new(b);
  frame_cmp(a, b, &d);
  printf("SETTINGSGATE %-12s halves_off_work_diff=%d panel_diff=%d ops=%d/%d "
         "touched=%d/%d\n",
         name, d.work_diff, d.panel_diff, a->cc.gfx_ops, b->cc.gfx_ops,
         a->cc.touched_pixels, b->cc.touched_pixels);
  CHECK(d.work_diff == 0,
        "%s: with both halves gated off the page must paint the chrome and "
        "nothing else — %d work-buffer position(s) differ",
        name, d.work_diff);
  CHECK(d.panel_diff == 0, "%s: %d RGB222 panel byte(s) differ", name,
        d.panel_diff);
  CHECK(a->cc.gfx_ops == b->cc.gfx_ops, "%s: gfx_ops moved %d -> %d", name,
        a->cc.gfx_ops, b->cc.gfx_ops);
  CHECK(a->cc.touched_pixels == b->cc.touched_pixels,
        "%s: touched_pixels moved %d -> %d", name, a->cc.touched_pixels,
        b->cc.touched_pixels);
}

static void gate_two_switches(void) {
  one_gate("layers_off", st_layers_off);
  one_gate("menu_off", st_menu_off);
}

/* ── ARM 3: THE SCRIM SITS BETWEEN THE TWO HALVES, MEASURED ───────────────
 *
 * This is the claim no earlier port had to express, and "the name line is above
 * the scrim" is a statement about ORDER, which only pixels can check. Three
 * measurements, all on the touched no-art state (the only state where the name
 * line is drawn at all — lk_settings_ctrl early-returns with art bound, and
 * lk_text_draw_styled draws nothing against an unbound face):
 *
 *   1. THE HALVES ARE INK. The page's frame differs from the chrome-only
 *      reference in the SETTLED state, so the composer and the name line are
 *      really painted and arms 1 and 2 are not comparing two blank frames.
 *   2. THE NAME LINE IS INK ON ITS OWN. Drop only the `ctrl` call from the
 *      sequence and the frame moves: a state whose control half painted nothing
 *      would make the next measurement vacuous.
 *   3. THE ORDER IS OBSERVABLE. Paint the SAME shapes with the name line UNDER
 *      the scrim (wash, cover, composer, name line, scrim, band) and the frame
 *      moves. That is the defect the page's order exists to prevent, measured:
 *      if this arm ever reads 0, the touched state has stopped discriminating
 *      and the parity claim above has lost its teeth.
 */
static void paint_no_ctrl(lk_core *c) {
  c_dirty_reset(&c->cc);
  lk_layout_wash(c);
  lk_layout_cover(c);
  if (halves_on(c))
    lk_settings_menu(c);
  lk_layout_scrim(c);
  lk_layer_ind(c);
  (void)lk_sketch_flush(c);
}

/* The SAME five calls, with the name line on the wrong side of the scrim. */
static void paint_name_under_scrim(lk_core *c) {
  c_dirty_reset(&c->cc);
  lk_layout_wash(c);
  lk_layout_cover(c);
  if (halves_on(c)) {
    lk_settings_menu(c);
    lk_settings_ctrl(c); /* UNDER the scrim — the defect, not the page */
  }
  lk_layout_scrim(c);
  lk_layer_ind(c);
  (void)lk_sketch_flush(c);
}

static void gate_scrim_between(void) {
  lk_core *a;
  lk_core *b;
  struct framecmp d;

  /* 1. THE HALVES ARE INK: the settled frame against the chrome-only
   * reference. Both halves are on (the gates are the model's defaults). */
  memset(arena_ref, 0, sizeof(arena_ref));
  memset(arena_new, 0, sizeof(arena_new));
  a = lk_init(arena_ref, sizeof(arena_ref), &LK_PROFILE_KIN_BASE);
  b = lk_init(arena_new, sizeof(arena_new), &LK_PROFILE_KIN_BASE);
  CHECK(a != 0 && b != 0, "scrim: the settled arenas init");
  if (a == 0 || b == 0)
    return;
  st_settled(a);
  st_settled(b);
  paint_chrome_only(a);
  paint_new(b);
  frame_cmp(a, b, &d);
  printf("SETTINGSINK halves settled_ink=%d ops=%d/%d\n", d.work_diff,
         a->cc.gfx_ops, b->cc.gfx_ops);
  CHECK(d.work_diff > 0,
        "the composer and the name line must paint SOMETHING on a settled "
        "frame, or this row compares two blank pictures (got %d differing "
        "position(s))",
        d.work_diff);

  /* 2. THE NAME LINE IS INK ON ITS OWN: the touched state with the `ctrl` call
   * dropped. */
  memset(arena_ref, 0, sizeof(arena_ref));
  memset(arena_new, 0, sizeof(arena_new));
  a = lk_init(arena_ref, sizeof(arena_ref), &LK_PROFILE_KIN_BASE);
  b = lk_init(arena_new, sizeof(arena_new), &LK_PROFILE_KIN_BASE);
  CHECK(a != 0 && b != 0, "scrim: the touched arenas init");
  if (a == 0 || b == 0)
    return;
  st_scrim(a);
  st_scrim(b);
  paint_no_ctrl(a);
  paint_new(b);
  frame_cmp(a, b, &d);
  printf("SETTINGSINK name_line touched_ink=%d\n", d.work_diff);
  CHECK(d.work_diff > 0,
        "the name line must ink pixels in the touched no-art state, or the "
        "order arm below proves nothing (got %d differing position(s))",
        d.work_diff);

  /* 3. THE ORDER IS OBSERVABLE: the same shapes, name line under the scrim. */
  memset(arena_ref, 0, sizeof(arena_ref));
  memset(arena_new, 0, sizeof(arena_new));
  a = lk_init(arena_ref, sizeof(arena_ref), &LK_PROFILE_KIN_BASE);
  b = lk_init(arena_new, sizeof(arena_new), &LK_PROFILE_KIN_BASE);
  CHECK(a != 0 && b != 0, "scrim: the order arenas init");
  if (a == 0 || b == 0)
    return;
  st_scrim(a);
  st_scrim(b);
  paint_name_under_scrim(a);
  paint_new(b);
  frame_cmp(a, b, &d);
  printf("SETTINGSINK order scrim_drift=%d first=(%d,%d)\n", d.work_diff,
         d.first_x, d.first_y);
  CHECK(d.work_diff > 0,
        "drawing the name line UNDER the scrim must move pixels; this arm "
        "reading 0 means the touched state no longer discriminates (got %d)",
        d.work_diff);

  /* The scrim's alpha in that state, stated: the arm above is measured at a
   * non-zero alpha and not at a no-op. */
  printf("SETTINGSINK scrim_alpha=%d\n", lk_scrim_alpha(b));
  CHECK(lk_scrim_alpha(b) > 0,
        "the touched state must paint the scrim at a non-zero alpha (got %d)",
        lk_scrim_alpha(b));
}

/* ── ARM 4: THE LEGACY SELECTION INT DOES NOT MOVE ────────────────────────
 *
 * SETTINGS declares LK_PARAM_NONE, so `c->selection` is the third of the three
 * encodings — the shared screen-selection int — and this page neither reads nor
 * writes it. What the readback answers is therefore a frozen fact, and this arm
 * pins it: the int AS STORED, negative values included (a readback that
 * "tidied" itself into a clamp would fail here). The table's `cursor` slot
 * still names the same function. */
static void gate_cursor_encoding(void) {
  lk_core *c;
  static const int32_t k_stored[] = {0, 2, 5, -1};
  size_t i;

  memset(arena_ref, 0, sizeof(arena_ref));
  c = lk_init(arena_ref, sizeof(arena_ref), &LK_PROFILE_KIN_BASE);
  CHECK(c != 0, "cursor: the arena init");
  if (c == 0)
    return;
  st_settled(c);
  CHECK(c->screen == (uint8_t)LK_SCREEN_SETTINGS,
        "cursor: the core is on SETTINGS (got %d)", (int)c->screen);
  for (i = 0; i < sizeof(k_stored) / sizeof(k_stored[0]); i++) {
    c->selection = k_stored[i];
    printf("SETTINGSCURSOR selection=%d readback=%d\n", (int)c->selection,
           (int)lk_settings_cursor_readback(c));
    CHECK(lk_settings_cursor_readback(c) == k_stored[i],
          "the readback is the int as stored, never a decode (%d -> %d)",
          (int)k_stored[i], (int)lk_settings_cursor_readback(c));
  }
  /* The seam the wasm export uses answers the same function. */
  c->selection = 3;
  CHECK(lk_screen_cursor(c) == 3,
        "the cursor seam must answer the legacy int as stored");
  {
    const lk_screen_page *p = lk_page((uint8_t)LK_SCREEN_SETTINGS);
    CHECK(p != 0 && p->cursor == lk_settings_cursor_readback,
          "SETTINGS' readback moved: the legacy selection int is not this "
          "change's");
  }
}

/* ── ARM 5: THE CONFINEMENT ───────────────────────────────────────────────
 *
 * The lock: no other screen moved. HOME, PLAYING, BROWSE, PLAYLIST and HISTORY
 * are the five finished ports, so they are the leak detectors — their frames,
 * gfx_ops and touched_pixels are pinned BY VALUE here, and (HOME also carries
 * the cycles_est its own row pins). Every number is read from the table through
 * its one accessor (`lk_page`), never from a second copy of the table, and
 * every value is one the tree has already committed for these screens: HOME's,
 * PLAYING's, BROWSE's and PLAYLIST's are the same numbers
 * tests/test_playing_parity.c, tests/test_browse_parity.c,
 * tests/test_playlist_parity.c and tests/test_history_parity.c pin, and
 * HISTORY's is the empty-history frame that row's own output prints
 * (tests/test_history_parity.c's `empty` state, which needs no fixture).
 *
 * AND THE ROW LIST IS NOW EMPTY, so it is not written as one. Every earlier
 * port's confinement arm ended with a `k_legacy[]` array naming the rows still
 * on the five passes; SETTINGS was the last name in all four of those arrays,
 * and this change is what empties them. The replacement walks EVERY
 * LK_SCREEN_* id and asserts the row names `draw` and NO legacy hook — which is
 * the same claim `k_legacy[]` made for the other rows, stated for all six so
 * there is no list left to be short of. tests/test_screen_table.c's rule 4 is
 * the same fact from the direction of the struct. */
static void gate_confinement(void) {
  lk_core *h;
  const lk_cost *k;
  int i;

  /* HOME: the boot frame — a fresh core, one tick, nothing bound, no text face
   * (HOME's frame does not read one, and binding one would change the band's
   * clock, which is a different change). */
  memset(arena_ref, 0, sizeof(arena_ref));
  h = lk_init(arena_ref, sizeof(arena_ref), &LK_PROFILE_KIN_BASE);
  CHECK(h != 0, "confinement: the arena init");
  if (h == 0)
    return;
  lk_tick(h, 0, 0);
  lk_cost_fill(h);
  k = lk_cost(h);
  printf("SETTINGSHOME boot frame=%016llx ops=%d touched=%d cycles=%d\n",
         (unsigned long long)lk_frame_hash(h), h->cc.gfx_ops,
         h->cc.touched_pixels, k != 0 ? k->cycles_est : -1);
  CHECK(lk_frame_hash(h) == 0x1cc201b9395554f7ull,
        "HOME's boot frame moved: the SETTINGS port leaked into another page");
  CHECK(h->cc.gfx_ops == 18, "HOME's gfx_ops moved from 18 (got %d)",
        h->cc.gfx_ops);
  CHECK(h->cc.touched_pixels == 120177,
        "HOME's touched_pixels moved from 120177 (got %d)",
        h->cc.touched_pixels);
  CHECK(k != 0 && k->cycles_est == 726682,
        "HOME's cycles_est moved from 726682 (got %d)",
        k != 0 ? k->cycles_est : -1);

  /* PLAYING: settled — the transport screen after forty ticks, PLAYING on,
   * seek 0, nothing bound. */
  lk_screen_request(h, (uint8_t)LK_SCREEN_PLAYING);
  for (i = 0; i < 40; i++)
    lk_tick(h, 0, 0);
  lk_cost_fill(h);
  k = lk_cost(h);
  printf("SETTINGSPLAYING settled frame=%016llx ops=%d touched=%d cycles=%d\n",
         (unsigned long long)lk_frame_hash(h), h->cc.gfx_ops,
         h->cc.touched_pixels, k != 0 ? k->cycles_est : -1);
  /* 0x444d03a30920cae5 is ALSO the committed PLAYING placeholder pin in
   * tests/test_pack_bind.c (PLAYING_PLACEHOLDER) — an independent witness that
   * this frame is the tree's, not this test's invention. */
  CHECK(lk_frame_hash(h) == 0x444d03a30920cae5ull,
        "PLAYING's settled frame moved: the SETTINGS port leaked into the "
        "second port");
  CHECK(h->cc.gfx_ops == 72, "PLAYING's gfx_ops moved from 72 (got %d)",
        h->cc.gfx_ops);
  CHECK(h->cc.touched_pixels == 98129,
        "PLAYING's touched_pixels moved from 98129 (got %d)",
        h->cc.touched_pixels);

  /* BROWSE: twelve crate items, cursor on the first cell, five ticks — the
   * state tests/test_browse_parity.c calls `twelve`. */
  memset(arena_ref, 0, sizeof(arena_ref));
  h = lk_init(arena_ref, sizeof(arena_ref), &LK_PROFILE_KIN_BASE);
  CHECK(h != 0, "confinement: the second arena init");
  if (h == 0)
    return;
  {
    int j;
    h->reg.crate.count = 12u;
    for (j = 0; j < 12; j++) {
      char *id = h->reg.crate.ids[j];
      id[0] = 'R';
      id[1] = 'E';
      id[2] = 'L';
      id[3] = (char)('0' + (j / 10) % 10);
      id[4] = (char)('0' + j % 10);
      id[5] = '\0';
    }
    for (; j < LK_CRATE_MAX; j++)
      h->reg.crate.ids[j][0] = '\0';
  }
  lk_screen_request(h, (uint8_t)LK_SCREEN_BROWSE);
  lk_browse_set(&h->browse, 0);
  for (i = 0; i < 5; i++)
    lk_tick(h, 0, 0);
  lk_cost_fill(h);
  k = lk_cost(h);
  printf("SETTINGSBROWSE twelve frame=%016llx ops=%d touched=%d cycles=%d\n",
         (unsigned long long)lk_frame_hash(h), h->cc.gfx_ops,
         h->cc.touched_pixels, k != 0 ? k->cycles_est : -1);
  CHECK(lk_frame_hash(h) == 0x637faa5bdf71e718ull,
        "BROWSE's twelve-item frame moved: the SETTINGS port leaked into the "
        "third port (got %016llx)",
        (unsigned long long)lk_frame_hash(h));
  CHECK(h->cc.gfx_ops == 14, "BROWSE's gfx_ops moved from 14 (got %d)",
        h->cc.gfx_ops);
  CHECK(h->cc.touched_pixels == 67787,
        "BROWSE's touched_pixels moved from 67787 (got %d)",
        h->cc.touched_pixels);

  /* PLAYLIST: eight live playlists, the cursor stepped eight rows down so the
   * six-row window follows — tests/test_playlist_parity.c's `many_rows`. */
  memset(arena_ref, 0, sizeof(arena_ref));
  h = lk_init(arena_ref, sizeof(arena_ref), &LK_PROFILE_KIN_BASE);
  CHECK(h != 0, "confinement: the third arena init");
  if (h == 0)
    return;
  {
    int j;
    for (j = 0; j < 8; j++) {
      char name[8];
      name[0] = 'M';
      name[1] = 'I';
      name[2] = 'X';
      name[3] = ' ';
      name[4] = (char)('1' + j);
      name[5] = '\0';
      /* It returns the SLOT index it claimed (0..), not LK_USER_OK. */
      CHECK(lk_playlist_create(h, name, 5) >= 0,
            "confinement: playlist %d is created", j);
    }
  }
  lk_screen_request(h, (uint8_t)LK_SCREEN_PLAYLIST);
  for (i = 0; i < 5; i++)
    lk_tick(h, 0, 0);
  (void)lk_playlist_step(h, 8);
  lk_tick(h, 0, 0);
  lk_cost_fill(h);
  k = lk_cost(h);
  printf("SETTINGSPLAYLIST many_rows frame=%016llx ops=%d touched=%d "
         "cycles=%d\n",
         (unsigned long long)lk_frame_hash(h), h->cc.gfx_ops,
         h->cc.touched_pixels, k != 0 ? k->cycles_est : -1);
  CHECK(lk_frame_hash(h) == 0xc783bd0667e09bd0ull,
        "PLAYLIST's eight-row frame moved: the SETTINGS port leaked into the "
        "fourth port (got %016llx)",
        (unsigned long long)lk_frame_hash(h));
  CHECK(h->cc.gfx_ops == 16, "PLAYLIST's gfx_ops moved from 16 (got %d)",
        h->cc.gfx_ops);
  CHECK(h->cc.touched_pixels == 45320,
        "PLAYLIST's touched_pixels moved from 45320 (got %d)",
        h->cc.touched_pixels);

  /* HISTORY: the EMPTY timeline — screen requested, five ticks, nothing loaded.
   * The seven-session fixture state lives in tests/test_history_parity.c (which
   * bakes the fixture's path at configure time); this pin is the same screen's
   * frame without needing that file, and it is the value that row's own output
   * prints for `empty`. */
  memset(arena_ref, 0, sizeof(arena_ref));
  h = lk_init(arena_ref, sizeof(arena_ref), &LK_PROFILE_KIN_BASE);
  CHECK(h != 0, "confinement: the fourth arena init");
  if (h == 0)
    return;
  lk_screen_request(h, (uint8_t)LK_SCREEN_HISTORY);
  for (i = 0; i < 5; i++)
    lk_tick(h, 0, 0);
  lk_cost_fill(h);
  k = lk_cost(h);
  printf("SETTINGSHISTORY empty frame=%016llx ops=%d touched=%d cycles=%d\n",
         (unsigned long long)lk_frame_hash(h), h->cc.gfx_ops,
         h->cc.touched_pixels, k != 0 ? k->cycles_est : -1);
  CHECK(lk_frame_hash(h) == 0x1575bfa9ad6e1f75ull,
        "HISTORY's empty frame moved: the SETTINGS port leaked into the fifth "
        "port (got %016llx)",
        (unsigned long long)lk_frame_hash(h));
  CHECK(h->cc.gfx_ops == 5, "HISTORY's gfx_ops moved from 5 (got %d)",
        h->cc.gfx_ops);
  CHECK(h->cc.touched_pixels == 45287,
        "HISTORY's touched_pixels moved from 45287 (got %d)",
        h->cc.touched_pixels);

  /* THE ROW LIST IS EMPTY, AND IT IS ASSERTED AS A WALK RATHER THAN AS AN
   * ARRAY WITH NO ELEMENTS. Every row names `draw` and none names a legacy
   * hook: SETTINGS was the last name in the four earlier arms' k_legacy[], and
   * this is the claim that replaces that list. */
  for (i = 0; i < (int)LK_SCREEN_COUNT; i++) {
    const lk_screen_page *p = lk_page((uint8_t)i);
    CHECK(p != 0, "screen %d has no row", i);
    if (p == 0)
      continue;
    CHECK(p->draw != 0,
          "screen %d (%s) names no `draw` hook: the table must be all on the "
          "whole-frame arm now",
          i, p->name != 0 ? p->name : "?");
    CHECK(p->gfx == 0 && p->menu == 0 && p->ctrl == 0 && p->text == 0,
          "screen %d (%s) still names a legacy pass; lk_draw runs one arm or "
          "the other, so one of them would be dead",
          i, p->name != 0 ? p->name : "?");
    if (p->draw != 0 && p->name != 0)
      printf("SETTINGSROW id=%d name=%s draw=yes legacy=none\n", i, p->name);
  }

  /* SETTINGS' own row: the page's hook, not either frozen body, and the
   * legacy columns empty. */
  {
    const lk_screen_page *p = lk_page((uint8_t)LK_SCREEN_SETTINGS);
    CHECK(p != 0 && p->draw == lk_settings_page_draw,
          "SETTINGS' row must name the page's draw hook");
    CHECK(p != 0 && p->menu == 0 && p->ctrl == 0,
          "SETTINGS' row still names `menu` or `ctrl`: the table would draw the "
          "page twice, or never");
    CHECK(p != 0 && p->gfx == 0 && p->text == 0,
          "SETTINGS' row names a pass it never had");
    CHECK(p != 0 && p->draw != lk_settings_menu && p->draw != lk_settings_ctrl,
          "SETTINGS' row must name the FRAME, not a half of it: "
          "lk_settings_menu and lk_settings_ctrl are the bodies the page calls");
    /* That the two frozen bodies still PAINT their half, now that no row names
     * them, is arm 3's measurement rather than a tautological non-NULL check
     * here: the settled frame differs from the name-line-less one and the
     * touched frame differs from both. */
  }
}

int main(void) {
  gate_frame_parity();
  gate_two_switches();
  gate_scrim_between();
  gate_cursor_encoding();
  gate_confinement();
  if (failures != 0) {
    printf("settings-parity: FAIL (%d check(s))\n", failures);
    return 1;
  }
  printf("settings-parity: OK (the legacy sequence and lk_settings_page_draw "
         "agree on every pixel of every SETTINGS state, the scrim sits between "
         "the composer and the name line by measurement, the legacy selection "
         "int did not move, every row names one draw and no legacy hook, and "
         "HOME, PLAYING, BROWSE, PLAYLIST and HISTORY did not)\n");
  return 0;
}
