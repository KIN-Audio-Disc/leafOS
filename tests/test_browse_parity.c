/* test_browse_parity.c — BROWSE's OLD sequence and its NEW one draw(), on the
 * same core and the same grid, diffed pixel by pixel.
 *
 * WHY THIS FILE EXISTS. BROWSE's row in src/screens/table.h moved from the
 * legacy passes (`menu: lk_browse_draw`, sequenced by src/draw.c lk_draw) to
 * ONE `draw` hook, src/screens/browse/page.c lk_browse_page_draw. NOT ONE
 * EMISSION CHANGED SUBSTRATE in this port: the grid is still the exported
 * painter lk_browse_draw in src/browse.c, called and not rewritten, and the
 * chrome around it is the layout's wash, cover site, scrim and status band —
 * the same four calls, in the same order. So the claim is narrow and it is
 * absolute: the FRAME DID NOT MOVE. A frame hash can only say "the frame
 * moved"; the way to check a claim about pixels is to run BOTH sequences over
 * the SAME model and diff them.
 *
 * WHAT IS COMPARED. `paint_old` assembles the legacy sequence exactly as
 * src/draw.c ran it for a BROWSE core:
 *
 *   wash, cover, lk_browse_draw under (layers[2].visible && menu_polar),
 *   scrim, band
 *
 * — the two gates are src/layers.c lk_layer_menu's, which is where the grid
 * face used to be called. `paint_new` is the shipped lk_browse_page_draw. Both
 * reset the dirty mask exactly as lk_draw does, so the cost columns describe
 * the same frame.
 *
 * WHAT THE TWO SEQUENCES MAY DISAGREE ABOUT: NOTHING. Zero differing pixels is
 * the claim, over the RGB888 work buffer (finer than the panel: a difference
 * the dithered RGB222 quantiser would swallow is visible there) AND over the
 * RGB222 panel bytes, across every grid state the picture has: an empty grid,
 * one item, twelve items, a cursor moved off the first row, the filter off,
 * the filter on, the cursor on the last item, the menu layer hidden, and the
 * polar-menu switch off — plus a touched frame, so the SCRIM is exercised at a
 * non-zero alpha rather than skipped as a no-op. The four identity columns
 * (gfx_ops, touched_pixels, cycles_est and the RGB222 frame hash) are compared
 * too, so a port that moved no pixel but changed the cost or the panel bytes
 * fails.
 *
 * WHY "NOTHING" IS A REAL CLAIM AND NOT AN ASPIRATION. The page's body is the
 * four chrome calls and one gated call to the grid painter; it re-spells no
 * emission of the grid's, so the only way this frame could move is if the page
 * (a) called the chrome verbs in another order, (b) applied the wrong gate, or
 * (c) left a sketch segment open that the legacy arm did not. Each is measured
 * here rather than argued: the whole-frame arm catches (a) and (b) in pixels,
 * the gates arm pins (b) against a hand-built chrome-only reference, and the
 * ops/touched columns catch (c) — the band closes its own segment inside
 * lk_layer_ind, and the grid is immediate canvas paint, so no segment exists
 * for this page to leave open.
 *
 * WHAT IS *NOT* PROVED HERE, stated rather than implied: this row is about the
 * SEQUENCE. The pack tile art (lk_pack_draw_tile), the 52 px placeholder tiles
 * and cursor frame (c_rect / c_rect_outline) and the captions and crate
 * identity handles (lk_text_draw_styled, the MSDF façade) are all still canvas
 * paint and all still inside lk_browse_draw, which this change does not touch
 * — nothing moved onto the wire. The MOUNTED pack's BROWSE frame is pinned by
 * value in tests/test_pack_bind.c (BROWSE_PLACEHOLDER and the mounted-frames
 * gate), and those pins are unchanged by this port: that is the proof for the
 * tile-art path, and it is a stronger one than a second parity arm would be.
 *
 * THE CONFINEMENT (arm 3). The lock on this change is that no other screen
 * moved. HOME and PLAYING are the two finished ports, so they are the leak
 * detectors: their frames, gfx_ops, touched_pixels and — for HOME — cycles_est
 * are pinned here BY VALUE, and SETTINGS is checked to still name no `draw`.
 * (PLAYLIST and HISTORY left that list in their own changes, the fourth and
 * fifth ports; each is pinned by value in its own parity row's confinement arm
 * now.) Every number is read from the table through its one accessor
 * (`lk_page`), never from a second copy of the table.
 *
 * NOTHING IS GOLDEN HERE except those confinement pins, which are another
 * screen's frames and deliberately do not move when BROWSE's does. Every
 * BROWSE number is computed in this run from the shipped code on both sides,
 * so this row cannot be re-baselined into agreeing with itself.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "gyrfalcon_color.h" /* c_dirty_reset, c_clear, c_quantize_frame */
#include "leafos_browse.h"   /* the grid model: lk_browse_set/step/filter_set */
#include "leafos_core.h"     /* lk_core, lk_init, lk_frame_hash, lk_cost */
#include "leafos_sketch.h"   /* lk_sketch_flush: the segment lk_draw closes */
#include "screens/layout.h"  /* the chrome verbs both sequences call */
#include "screens/table.h"   /* lk_page + lk_browse_page_draw's declaration */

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

/* ── THE TWO SEQUENCES ────────────────────────────────────────────────────
 *
 * paint_old is src/draw.c's legacy arm for a BROWSE core: wash, cover, the
 * grid face under the two gates lk_layer_menu applied, the scrim, the band.
 * The `gfx`, `ctrl` and `text` passes are absent because BROWSE's row names
 * none of them and never did — that is the row's fact, not this file's
 * omission. paint_new is the one hook the row names now. */
static void paint_old(lk_core *c) {
  c_dirty_reset(&c->cc);
  lk_layout_wash(c);
  lk_layout_cover(c);
  if (c->reg.layers[2].visible != 0 && c->menu_polar != 0)
    lk_browse_draw(c);
  lk_layout_scrim(c);
  lk_layer_ind(c);
  (void)lk_sketch_flush(c);
}

static void paint_new(lk_core *c) {
  c_dirty_reset(&c->cc);
  lk_browse_page_draw(c);
  (void)lk_sketch_flush(c);
}

/* ── THE STATES ───────────────────────────────────────────────────────────
 *
 * One function per picture BROWSE can be. They are built from the model's own
 * verbs (lk_screen_request, lk_browse_set/_step/_filter_set, lk_menu_polar_set,
 * lk_tick) and from the registry row the host fills (crate.count + ids), never
 * by writing pixels, so the two painters see the same core state by
 * construction. The grid's item source with no pack mounted is the crate's
 * count (src/browse.c:330), which is what these states arm. */
static void crate_fill(lk_core *c, uint8_t count) {
  static const char k_prefix[] = "REL";
  int i;
  c->reg.crate.count = count;
  for (i = 0; i < (int)count; i++) {
    char *id = c->reg.crate.ids[i];
    id[0] = k_prefix[0];
    id[1] = k_prefix[1];
    id[2] = k_prefix[2];
    id[3] = (char)('0' + (i / 10) % 10);
    id[4] = (char)('0' + i % 10);
    id[5] = '\0';
  }
  for (; i < LK_CRATE_MAX; i++)
    c->reg.crate.ids[i][0] = '\0';
}

/* The common half: put the core on BROWSE with `count` items and settle it, so
 * the status band's clock and the medallion's angle are the tick's answer on
 * both cores rather than a coincidence of construction order. */
static void st_grid(lk_core *c, uint8_t count, int32_t cursor) {
  int i;
  lk_screen_request(c, (uint8_t)LK_SCREEN_BROWSE);
  crate_fill(c, count);
  lk_browse_set(&c->browse, cursor);
  for (i = 0; i < 5; i++)
    lk_tick(c, 0, 0);
}

static void st_empty(lk_core *c) { st_grid(c, 0u, 0); }

static void st_one(lk_core *c) { st_grid(c, 1u, 0); }

static void st_twelve(lk_core *c) { st_grid(c, 12u, 0); }

/* Off the first row: the cursor's accent leaves cell 0, and it is still inside
 * the first three rows so the viewport does NOT follow yet. */
static void st_cursor_moved(lk_core *c) {
  st_grid(c, 12u, 0);
  lk_browse_move(&c->browse, 1, 1);
  lk_tick(c, 0, 0);
}

static void st_filter_off(lk_core *c) {
  st_grid(c, 12u, 2);
  lk_browse_filter_set(&c->browse, 0);
  lk_tick(c, 0, 0);
}

/* The filter is armed and NO cell is known to be liked — which is the shipped
 * answer (src/browse.c: the cell mask is 0, because the LIKED store is keyed
 * by RECORD and a cell is a RELEASE). Every cell is an honest hole. */
static void st_filter_on(lk_core *c) {
  st_grid(c, 12u, 2);
  lk_browse_filter_set(&c->browse, 1);
  lk_tick(c, 0, 0);
}

/* The last item: the cursor leaves the first three rows, so the viewport
 * follows with one row of context above (lk_browse_view_row -> row - 1) and
 * the top visible row is a hole. */
static void st_last_item(lk_core *c) {
  st_grid(c, 12u, 0);
  (void)lk_browse_step(&c->browse, 11, 12);
  lk_tick(c, 0, 0);
}

static void st_layers_off(lk_core *c) {
  st_grid(c, 12u, 1);
  c->reg.layers[2].visible = 0;
  lk_tick(c, 0, 0);
}

static void st_menu_off(lk_core *c) {
  st_grid(c, 12u, 1);
  lk_menu_polar_set(c, 0);
  lk_tick(c, 0, 0);
}

/* A touched frame: the scrim paints at a non-zero alpha, so the verb between
 * the face and the band is compared as paint and not as a no-op. The stamp is
 * the shipped one (touch at tick + 1, so age 0 on the frame drawn at `tick`). */
static void st_scrim(lk_core *c) {
  st_grid(c, 12u, 4);
  c->scrim_touch = c->tick + 1u;
  lk_tick(c, 0, 0);
}

static const struct {
  const char *name;
  void (*setup)(lk_core *);
} k_states[] = {
    {"empty", st_empty},         {"one", st_one},
    {"twelve", st_twelve},       {"cursor_moved", st_cursor_moved},
    {"filter_off", st_filter_off}, {"filter_on", st_filter_on},
    {"last_item", st_last_item}, {"layers_off", st_layers_off},
    {"menu_off", st_menu_off},   {"scrim", st_scrim},
};

/* ── ARM 1: THE WHOLE FRAME ───────────────────────────────────────────────
 *
 * Pixel by pixel over the work buffer, then the same walk over the RGB222
 * bytes the quantiser would send, then the four identity columns. A differing
 * pixel is printed with its address and both triples, so a red says WHERE the
 * picture moved instead of that it did. */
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

    printf("BROWSEPARITY %-13s work_diff=%d panel_diff=%d ops=%d/%d "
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
  printf("BROWSEPARITYTOTAL states=%d differing_work_positions=%d\n", states,
         total);
  CHECK(total == 0, "the port moved %d work-buffer position(s) in total", total);
}

/* ── ARM 2: THE TWO GATES ARE THE ONLY THING THE PAGE DECIDES ─────────────
 *
 * lk_layer_menu refused twice before it called the grid (layers[2].visible,
 * then menu_polar). The page kept both, in that order, and this arm pins what
 * "off" means: the frame is EXACTLY the chrome the page still owes every
 * screen — wash, scrim, band — on both switches and on both cores. If the page
 * ever drew the grid unconditionally, or skipped a chrome verb when the face
 * was hidden, this arm is the one that says so by pixels rather than by
 * reading the source. */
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
  printf("BROWSEGATE %-10s face_off_work_diff=%d panel_diff=%d ops=%d/%d "
         "touched=%d/%d\n",
         name, d.work_diff, d.panel_diff, a->cc.gfx_ops, b->cc.gfx_ops,
         a->cc.touched_pixels, b->cc.touched_pixels);
  CHECK(d.work_diff == 0,
        "%s: with the face gated off the page must paint the chrome and nothing "
        "else — %d work-buffer position(s) differ",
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

/* ── ARM 3: THE CONFINEMENT ───────────────────────────────────────────────
 *
 * The lock: no other screen moved. HOME and PLAYING are the two finished
 * ports, so they are the leak detectors — their frames and counters are pinned
 * BY VALUE here, and the three rows that have not moved must still name no
 * `draw`. The values are read from the shipped code in this run; the constants
 * are what the tree has committed for those two screens, so a red means this
 * port (or a later one) reached them. */
static void gate_confinement(void) {
  lk_core *h;
  const lk_cost *k;
  int i;

  /* HOME: the boot frame — a fresh core, one tick, nothing bound. */
  memset(arena_ref, 0, sizeof(arena_ref));
  h = lk_init(arena_ref, sizeof(arena_ref), &LK_PROFILE_KIN_BASE);
  CHECK(h != 0, "confinement: the arena init");
  if (h == 0)
    return;
  lk_tick(h, 0, 0);
  lk_cost_fill(h);
  k = lk_cost(h);
  printf("BROWSEHOME boot frame=%016llx ops=%d touched=%d cycles=%d\n",
         (unsigned long long)lk_frame_hash(h), h->cc.gfx_ops,
         h->cc.touched_pixels, k != 0 ? k->cycles_est : -1);
  CHECK(lk_frame_hash(h) == 0x1cc201b9395554f7ull,
        "HOME's boot frame moved: the BROWSE port leaked into another page");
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
  printf("BROWSEPLAYING settled frame=%016llx ops=%d touched=%d cycles=%d\n",
         (unsigned long long)lk_frame_hash(h), h->cc.gfx_ops,
         h->cc.touched_pixels, k != 0 ? k->cycles_est : -1);
  /* 0x444d03a30920cae5 is ALSO the committed PLAYING placeholder pin in
   * tests/test_pack_bind.c (PLAYING_PLACEHOLDER) — a second, independent
   * witness that this frame is the tree's, not this test's invention. */
  CHECK(lk_frame_hash(h) == 0x444d03a30920cae5ull,
        "PLAYING's settled frame moved: the BROWSE port leaked into the second "
        "port");
  CHECK(h->cc.gfx_ops == 72, "PLAYING's gfx_ops moved from 72 (got %d)",
        h->cc.gfx_ops);
  CHECK(h->cc.touched_pixels == 98129,
        "PLAYING's touched_pixels moved from 98129 (got %d)",
        h->cc.touched_pixels);

  /* THE LIST IS EMPTY, so it is not written as one. Every earlier port's
   * confinement arm ended with a `k_legacy[]` array naming the rows still on
   * the five passes, and SETTINGS was the last name in this file's copy of it.
   * The port that took SETTINGS onto `draw` (src/screens/settings/page.c,
   * lk_settings_page_draw) emptied that array, so the claim is a WALK now: every
   * LK_SCREEN_* id names `draw` and no legacy hook. HOME and PLAYING, pinned BY
   * VALUE above, are this port's leak detectors; this walk is the row-level
   * statement, and tests/test_settings_parity.c owns SETTINGS' own parity and
   * confinement arms. */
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
  /* And BROWSE's row is the one that moved: `draw`, and none of the legacy
   * passes. The five slots are read through the table's one accessor, so this
   * is the row the frame runs and not a second copy of it. */
  {
    const lk_screen_page *p = lk_page((uint8_t)LK_SCREEN_BROWSE);
    CHECK(p != 0 && p->draw == lk_browse_page_draw,
          "BROWSE's row must name the page's draw hook");
    CHECK(p != 0 && p->gfx == 0 && p->ctrl == 0 && p->text == 0 &&
              p->menu == 0,
          "BROWSE's row still names a legacy pass: the table would draw it "
          "twice, or never");
    CHECK(p != 0 && p->cursor == lk_browse_cursor_readback,
          "BROWSE's cursor readback moved: it is not this change's to move");
  }
}

int main(void) {
  gate_frame_parity();
  gate_two_switches();
  gate_confinement();
  if (failures != 0) {
    printf("browse-parity: FAIL (%d check(s))\n", failures);
    return 1;
  }
  printf("browse-parity: OK (the legacy sequence and lk_browse_page_draw agree "
         "on every pixel of every BROWSE state, the two menu gates are the only "
         "thing the page decides, and HOME and PLAYING did not move)\n");
  return 0;
}
