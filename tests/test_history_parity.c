/* test_history_parity.c — HISTORY's OLD sequence and its NEW one draw(), on the
 * same core and the same timeline, diffed pixel by pixel.
 *
 * WHY THIS FILE EXISTS. HISTORY's row in src/screens/table.h moved from the
 * legacy passes (`menu: lk_history_draw`, sequenced by src/draw.c lk_draw) to
 * ONE `draw` hook, src/screens/history/page.c lk_history_page_draw. NOT ONE
 * EMISSION CHANGED SUBSTRATE in this port: the timeline is still the exported
 * painter lk_history_draw in src/screens_history.c, called and not rewritten
 * (its title, its four rows, its 1 px separator rules, its 3 px accent bar, its
 * stamps — every one of them byte-identical), and the chrome around it is the
 * layout's wash, cover site, scrim and status band — the same four calls, in
 * the same order. So the claim is narrow and it is absolute: the FRAME DID NOT
 * MOVE. A frame hash can only say "the frame moved"; the way to check a claim
 * about pixels is to run BOTH sequences over the SAME model and diff them.
 *
 * WHAT IS COMPARED. `paint_old` assembles the legacy sequence exactly as
 * src/draw.c ran it for a HISTORY core:
 *
 *   wash, cover, lk_history_draw under (layers[2].visible && menu_polar),
 *   scrim, band
 *
 * — the two gates are src/layers.c lk_layer_menu's, which is where the timeline
 * face used to be called. `paint_new` is the shipped lk_history_page_draw. Both
 * reset the dirty mask exactly as lk_draw does, so the cost columns describe the
 * same frame. The `gfx`, `ctrl` and `text` passes are absent from BOTH because
 * HISTORY's row names none of them and never did — that is the row's fact, not
 * this file's omission.
 *
 * WHAT THE TWO SEQUENCES MAY DISAGREE ABOUT: NOTHING. Zero differing pixels is
 * the claim, over the RGB888 work buffer (finer than the panel: a difference the
 * dithered RGB222 quantiser would swallow is visible there) AND over the RGB222
 * panel bytes, across every timeline state the picture has: an empty history,
 * the SEVEN-SESSION COMMITTED FIXTURE loaded through the core's own lk_user_load
 * (four rows and their four separator rules in view), a session MID-RUN (an open
 * session is not yet a row, so the picture is the title and no rows), the cursor
 * moved to the last row so the viewport FOLLOWS and the fixture's one UNTIMED
 * session scrolls into view, the menu layer hidden, the polar-menu switch off,
 * and a touched frame so the SCRIM is exercised at a non-zero alpha rather than
 * skipped as a no-op. The four identity columns (gfx_ops, touched_pixels,
 * cycles_est and the RGB222 frame hash) are compared too, so a port that moved no
 * pixel but changed the cost or the panel bytes fails.
 *
 * WHY THE COMMITTED FIXTURE IS ONE OF THE STATES. The picture this screen ships
 * is seven fabricated sessions whose BYTES were written by driving the pinned
 * wasm module through tools/make-history-fixture.mjs (see
 * tests/fixtures/history.synthetic.json): the UNTIMED flag, the 24-byte record,
 * the ring's age order and the newest-first read are all exercised by that blob
 * and by nothing this file could invent as convincingly. It is loaded THROUGH
 * lk_user_load, so the parse is the shipped one, and it is never regenerated or
 * re-baselined here — tests/fixtures/history.synthetic.bin is TEST ONLY and this
 * row reads it, it does not write it.
 *
 * WHY "NOTHING" IS A REAL CLAIM AND NOT AN ASPIRATION. The page's body is the
 * four chrome calls and one gated call to the timeline painter; it re-spells no
 * emission of the timeline's, so the only way this frame could move is if the
 * page (a) called the chrome verbs in another order, (b) applied the wrong gate,
 * or (c) left a sketch segment open that the legacy arm did not. Each is
 * measured here rather than argued: the whole-frame arm catches (a) and (b) in
 * pixels, the gates arm pins (b) against a hand-built chrome-only reference, and
 * the ops/touched columns catch (c) — the band closes its own segment inside
 * lk_layer_ind, and the timeline is immediate canvas paint (c_line for the rules
 * and the cursor bar, lk_text_draw_styled for every glyph run), so no segment
 * exists for this page to leave open.
 *
 * WHAT IS *NOT* PROVED HERE, stated rather than implied: this row is about the
 * SEQUENCE. The FOUR 1 px SEPARATOR RULES and the 3 px SELECTION cursor bar are
 * still `c_line` on the canvas — the wire's only line verb (`line`, op 5)
 * carries a frozen RGB565 colour word and no alpha, so the SELECTION token
 * (80,140,255) would land as its round trip (82,142,255), which is the
 * PLAYING-divider argument and its teeth arm measures the drift
 * (tests/test_playing_parity.c). The title, the stamps (including UNTIMED) and
 * the "R<id>T<n>" entry handles are `lk_text_draw_styled`, the MSDF façade,
 * which is `leafos.text-blit-on-wire`'s fork to decide. All of them are inside
 * lk_history_draw, which this change does not touch, so nothing moved onto the
 * wire: no new op, no opcode, no export.
 *
 * THE CURSOR ENCODING DOES NOT MOVE (arm 4). `c->selection` is a plain ROW index
 * on this screen — the third of its three encodings — and `lk_history_cursor_readback`
 * still answers the int as stored, NOT clamped (the readback reports what is
 * stored while lk_history_cursor clamps what it draws). That distinction is
 * pinned by value on both sides of the range, so a port that "tidied" the
 * readback into a clamp would fail this row.
 *
 * THE CONFINEMENT (arm 5). The lock on this change is that no other screen
 * moved. HOME, PLAYING, BROWSE and PLAYLIST are the four finished ports, so they
 * are the leak detectors: their frames, gfx_ops and touched_pixels are pinned
 * here BY VALUE (HOME also carries the cycles_est the other rows pin), and
 * SETTINGS — the only row left on the legacy passes — is checked to still name
 * no `draw`. Every number is read from the table through its one accessor
 * (`lk_page`), never from a second copy of the table.
 *
 * NOTHING IS GOLDEN HERE except those confinement pins and the readback values,
 * which are another screen's frames / a frozen wire fact and deliberately do not
 * move when HISTORY's frame does. Every HISTORY number is computed in this run
 * from the shipped code on both sides, so this row cannot be re-baselined into
 * agreeing with itself.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "gyrfalcon_color.h" /* c_dirty_reset, c_quantize_frame, lk_color_quant_px */
#include "leafos_browse.h"   /* lk_browse_set: the BROWSE confinement frame */
#include "leafos_core.h"     /* lk_core, lk_init, lk_frame_hash, lk_cost */
#include "leafos_sketch.h"   /* lk_sketch_flush: the segment lk_draw closes */
#include "leafos_user.h"     /* lk_user_load, lk_history_*, LK_USER_IMAGE_BYTES */
#include "screens/layout.h"  /* the chrome verbs both sequences call */
#include "screens/table.h"   /* lk_page + lk_history_page_draw's declaration */

/* THE COMMITTED FIXTURE, located the way the other fixture-reading tests
 * locate theirs: the source root is baked in at configure time
 * (LEAFOS_SRCDIR, CMakeLists), so the binary works from any working directory
 * and ctest can run it from the build tree. The fallback keeps a plain `cc`
 * build meaningful from the repo root. */
#ifndef LEAFOS_SRCDIR
#define LEAFOS_SRCDIR "."
#endif
#define HISTORY_FIXTURE LEAFOS_SRCDIR "/tests/fixtures/history.synthetic.bin"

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

/* The fixture image, read once. LK_USER_IMAGE_BYTES is the whole LU01 image
 * (4814 B) and lk_user_load refuses a length that disagrees with its own
 * header, so the size is the type's and not a number this file chose. */
static uint8_t g_image[LK_USER_IMAGE_BYTES];
static int g_image_ok = 0;

static const uint8_t *at(const uint8_t *plane, int x, int y) {
  return plane + ((size_t)y * LK_COLOR_STRIDE + (size_t)x) * 3u;
}

static int load_fixture(void) {
  FILE *f;
  size_t n;
  if (g_image_ok > 0)
    return 1;
  if (g_image_ok < 0)
    return 0;
  f = fopen(HISTORY_FIXTURE, "rb");
  if (f == 0) {
    printf("CHECK FAILED: cannot open the committed history fixture %s\n",
           HISTORY_FIXTURE);
    g_image_ok = -1;
    return 0;
  }
  n = fread(g_image, 1, sizeof(g_image), f);
  fclose(f);
  if (n != sizeof(g_image)) {
    printf("CHECK FAILED: %s is %u bytes, LK_USER_IMAGE_BYTES is %u\n",
           HISTORY_FIXTURE, (unsigned)n, (unsigned)sizeof(g_image));
    g_image_ok = -1;
    return 0;
  }
  g_image_ok = 1;
  return 1;
}

/* ── THE TWO SEQUENCES ────────────────────────────────────────────────────
 *
 * paint_old is src/draw.c's legacy arm for a HISTORY core: wash, cover, the
 * timeline face under the two gates lk_layer_menu applied, the scrim, the band.
 * paint_new is the one hook the row names now. */
static void paint_old(lk_core *c) {
  c_dirty_reset(&c->cc);
  lk_layout_wash(c);
  lk_layout_cover(c);
  if (c->reg.layers[2].visible != 0 && c->menu_polar != 0)
    lk_history_draw(c);
  lk_layout_scrim(c);
  lk_layer_ind(c);
  (void)lk_sketch_flush(c);
}

static void paint_new(lk_core *c) {
  c_dirty_reset(&c->cc);
  lk_history_page_draw(c);
  (void)lk_sketch_flush(c);
}

/* ── THE STATES ───────────────────────────────────────────────────────────
 *
 * One function per picture HISTORY can be. They are built from the model's own
 * verbs (lk_screen_request, lk_user_load, lk_playback_advance, lk_menu_polar_set,
 * lk_tick), never by writing pixels or a selection field, so the two painters
 * see the same core state by construction.
 *
 * Every state goes through the screen first and then ticks, so the status band's
 * clock and any refusal line are the tick's answer on both cores rather than a
 * coincidence of construction order. */
static void go(lk_core *c) {
  int i;
  lk_screen_request(c, (uint8_t)LK_SCREEN_HISTORY);
  for (i = 0; i < 5; i++)
    lk_tick(c, 0, 0);
}

/* THE COMMITTED SEVEN-SESSION IMAGE, through the shipped parser. */
static void load_committed(lk_core *c) {
  int32_t rc;
  if (!load_fixture())
    return;
  rc = lk_user_load(c, g_image, (uint32_t)sizeof(g_image));
  CHECK(rc == LK_USER_OK, "the committed history fixture must LOAD (got %d)",
        (int)rc);
}

/* No sessions at all: the title and four separator rules with no row under
 * them. */
static void st_empty(lk_core *c) { go(c); }

/* The fixture: seven sessions, newest first, cursor on row 0 — so rows 0..3
 * are in the four-row window and each one paints its own 1 px rule. */
static void st_fixture(lk_core *c) {
  load_committed(c);
  go(c);
}

/* A session MID-RUN: a playback advance opens one, and it is not a row until
 * the 30-minute gap closes it (leafos_user.h, lk_history_count). Zero rows. */
static void st_mid_run(lk_core *c) {
  go(c);
  CHECK(lk_playback_advance(c, 5u, 2u) == LK_USER_OK,
        "mid_run: the session opens");
  CHECK(lk_history_rows(c) == 0, "mid_run: an OPEN session is not a row yet");
  lk_tick(c, 0, 0);
}

/* The fixture with the cursor on its LAST row (row 6, the oldest): the
 * viewport follows (`first = cursor - 3`), so rows 3..6 are shown and the
 * fixture's ONE UNTIMED session scrolls into view. */
static void st_cursor_moved(lk_core *c) {
  load_committed(c);
  go(c);
  (void)lk_history_step(c, 99); /* clamps to the last row */
  lk_tick(c, 0, 0);
}

static void st_layers_off(lk_core *c) {
  load_committed(c);
  go(c);
  c->reg.layers[2].visible = 0;
  lk_tick(c, 0, 0);
}

static void st_menu_off(lk_core *c) {
  load_committed(c);
  go(c);
  lk_menu_polar_set(c, 0);
  lk_tick(c, 0, 0);
}

/* A touched frame: the scrim paints at a non-zero alpha, so the verb between the
 * face and the band is compared as paint and not as a no-op. The stamp is the
 * shipped one (touch at tick + 1, so age 0 on the frame drawn at `tick`). */
static void st_scrim(lk_core *c) {
  load_committed(c);
  go(c);
  c->scrim_touch = c->tick + 1u;
  lk_tick(c, 0, 0);
}

static const struct {
  const char *name;
  void (*setup)(lk_core *);
} k_states[] = {
    {"empty", st_empty},
    {"fixture", st_fixture},
    {"mid_run", st_mid_run},
    {"cursor_moved", st_cursor_moved},
    {"layers_off", st_layers_off},
    {"menu_off", st_menu_off},
    {"scrim", st_scrim},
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

    printf("HISTORYPARITY %-14s work_diff=%d panel_diff=%d ops=%d/%d "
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
  printf("HISTORYPARITYTOTAL states=%d differing_work_positions=%d\n", states,
         total);
  CHECK(total == 0, "the port moved %d work-buffer position(s) in total", total);
}

/* ── ARM 2: THE TWO GATES ARE THE ONLY THING THE PAGE DECIDES ─────────────
 *
 * lk_layer_menu refused twice before it called the timeline (layers[2].visible,
 * then menu_polar). The page kept both, in that order, and this arm pins what
 * "off" means: the frame is EXACTLY the chrome the page still owes every screen
 * — wash, scrim, band — on both switches and on both sequences. If the page ever
 * drew the timeline unconditionally, or skipped a chrome verb when the face was
 * hidden, this arm is the one that says so by pixels rather than by reading the
 * source. */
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
  printf("HISTORYGATE %-12s face_off_work_diff=%d panel_diff=%d ops=%d/%d "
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

/* ── ARM 3: WHAT IS IN VIEW, MEASURED IN THE PIXELS ──────────────────────
 *
 * The four 1 px separator rules and the UNTIMED stamp are the two facts this
 * screen exists for (docs/RADIAL_OS.md §14, src/screens_history.c's header), and
 * a parity row that compared two identical sequences over an empty picture would
 * prove the port and nothing about the screen. So this arm reads the frame the
 * PAGE painted and checks that the fixture's own content is on it:
 *
 *   - row 0 is the newest session and row 6 the oldest, read through the model's
 *     own newest-first accessor;
 *   - the ONE UNTIMED session is row 6, and it is NOT in the four-row window at
 *     cursor 0 but IS after the cursor moves to the last row — so the "cursor
 *     moved" state is the one that puts the UNTIMED stamp in view;
 *   - each of the four visible rows paints ink across its rule line (x 26..214
 *     at y = the row's top), measured as pixels that differ from the wash;
 *   - the 3 px SELECTION accent bar is on the cursor row and on no other.
 *
 * The wash is the frame's own: every chrome verb and the timeline paint inside
 * the panel, so the pixel at (0,0) is the BASE wash and "differs from the wash"
 * is a fact about the frame, not a constant copied out of a palette. */
#define HI_ROW_TOP 48
#define HI_ROW_STEP 30
#define HI_RULE_X0 26
#define HI_RULE_X1 214
#define HI_BAR_X 20

static int rule_ink(const lk_core *c, int y) {
  const uint8_t *wash = at(c->cc.work, 0, 0);
  int x, n = 0;
  for (x = HI_RULE_X0; x <= HI_RULE_X1; x++) {
    const uint8_t *p = at(c->cc.work, x, y);
    if (p[0] != wash[0] || p[1] != wash[1] || p[2] != wash[2])
      n++;
  }
  return n;
}

static int bar_ink(const lk_core *c, int top) {
  const uint8_t *wash = at(c->cc.work, 0, 0);
  int y, n = 0;
  for (y = top + 5; y < top + 16; y++) {
    int x;
    for (x = HI_BAR_X; x <= HI_BAR_X + 2; x++) {
      const uint8_t *p = at(c->cc.work, x, y);
      if (p[0] != wash[0] || p[1] != wash[1] || p[2] != wash[2])
        n++;
    }
  }
  return n;
}

static void gate_what_is_in_view(void) {
  lk_core *c;
  lk_user_session_t s;
  char stamp[17];
  int32_t n, i;

  memset(arena_new, 0, sizeof(arena_new));
  c = lk_init(arena_new, sizeof(arena_new), &LK_PROFILE_KIN_BASE);
  CHECK(c != 0, "in-view: the arena init");
  if (c == 0)
    return;
  st_fixture(c);
  paint_new(c);

  CHECK(lk_history_rows(c) == 7, "the fixture carries SEVEN sessions (got %d)",
        (int)lk_history_rows(c));
  CHECK(lk_history_get_recent(c, 0, &s) == LK_USER_OK,
        "in-view: row 0 reads back");
  n = lk_history_stamp(&s, stamp, (int32_t)sizeof(stamp));
  printf("HISTORYVIEW newest stamp=%s untimed=%u\n", stamp,
         (unsigned)s.untimed);
  CHECK(n == 16 && strcmp(stamp, "2026-01-11 01:00") == 0,
        "row 0 is the newest session, stamped by the fixture's own json (got "
        "\"%s\")",
        stamp);

  /* The UNTIMED session is the OLDEST, row 6 — out of the window at cursor 0 and
   * in it once the cursor is on the last row. This is the whole reason the
   * "cursor moved" state exists. */
  CHECK(lk_history_get_recent(c, 6, &s) == LK_USER_OK,
        "in-view: row 6 reads back");
  n = lk_history_stamp(&s, stamp, (int32_t)sizeof(stamp));
  printf("HISTORYVIEW oldest stamp=%s untimed=%u\n", stamp, (unsigned)s.untimed);
  CHECK(n == 7 && strcmp(stamp, "UNTIMED") == 0,
        "the oldest session is the fixture's ONE UNTIMED row (got \"%s\")",
        stamp);
  CHECK(s.untimed == 1u && s.start_s == 0u && s.end_s == 0u,
        "and it says so with the flag and 0/0, never a fabricated 00:00");

  /* Four rows fit, each 30 px tall: four separator rules, in the frame. */
  for (i = 0; i < 4; i++) {
    int y = HI_ROW_TOP + i * HI_ROW_STEP;
    int ink = rule_ink(c, y);
    printf("HISTORYVIEW rule row=%d y=%d ink=%d/%d\n", (int)i, y, ink,
           HI_RULE_X1 - HI_RULE_X0 + 1);
    CHECK(ink >= 180,
          "row %d's separator rule must be painted across the inscribed square "
          "(y=%d, %d of %d positions differ from the wash)",
          (int)i, y, ink, HI_RULE_X1 - HI_RULE_X0 + 1);
  }
  /* The 3 px accent bar: on the cursor row, and on no other row. */
  {
    int on_cursor = bar_ink(c, HI_ROW_TOP);
    int off_cursor = bar_ink(c, HI_ROW_TOP + HI_ROW_STEP);
    printf("HISTORYVIEW bar cursor_row_ink=%d next_row_ink=%d\n", on_cursor,
           off_cursor);
    CHECK(on_cursor >= 30,
          "the cursor row's 3 px bar must be painted (3 x 11 = 33 positions, "
          "got %d)",
          on_cursor);
    CHECK(off_cursor == 0,
          "and no other row may carry it (row 1 carries %d)", off_cursor);
  }

  /* The viewport follows the cursor: at row 6 the window is 3..6, and the
   * UNTIMED row is one of them — so the stamp is in view. */
  memset(arena_ref, 0, sizeof(arena_ref));
  c = lk_init(arena_ref, sizeof(arena_ref), &LK_PROFILE_KIN_BASE);
  CHECK(c != 0, "in-view: the second arena init");
  if (c == 0)
    return;
  st_cursor_moved(c);
  CHECK(lk_history_cursor(c) == 6, "the cursor clamps to the last row (got %d)",
        (int)lk_history_cursor(c));
  CHECK(lk_history_get_recent(c, 6, &s) == LK_USER_OK && s.untimed == 1u,
        "and the row under it is the UNTIMED session, which is therefore in the "
        "four-row window the draw paints");
  paint_new(c);
  {
    int ink = 0;
    for (i = 0; i < 4; i++)
      ink += rule_ink(c, HI_ROW_TOP + i * HI_ROW_STEP);
    printf("HISTORYVIEW cursor_moved rules_total_ink=%d\n", ink);
    CHECK(ink >= 4 * 180,
          "all four rules are painted after the cursor moved (%d ink positions)",
          ink);
  }
}

/* ── ARM 4: THE ROW-INDEX CURSOR ENCODING DOES NOT MOVE ──────────────────
 *
 * `c->selection` is a plain ROW index here and the page neither reads nor writes
 * it. What the readback answers is therefore a frozen wire fact, and this arm
 * pins it: it returns the int AS STORED, including a value outside [0, rows) —
 * the readback reports what is stored while lk_history_cursor clamps what it
 * draws, and that distinction is the reason the two functions exist separately.
 * The table's `cursor` slot answers through the same function. */
static void gate_cursor_encoding(void) {
  lk_core *c;
  static const int32_t k_stored[] = {0, 3, 6, 11};
  size_t i;

  memset(arena_ref, 0, sizeof(arena_ref));
  c = lk_init(arena_ref, sizeof(arena_ref), &LK_PROFILE_KIN_BASE);
  CHECK(c != 0, "cursor: the arena init");
  if (c == 0)
    return;
  st_fixture(c);
  CHECK(lk_history_rows(c) == 7, "cursor: the fixture is loaded");
  /* A value INSIDE the range: the readback and the renderer agree. */
  c->selection = 3;
  CHECK(lk_history_cursor_readback(c) == 3,
        "an in-range row must read back AS STORED (got %d)",
        (int)lk_history_cursor_readback(c));
  CHECK(lk_history_cursor(c) == 3, "and the renderer agrees (got %d)",
        (int)lk_history_cursor(c));
  /* A value PAST the range: the readback still reports it, the renderer clamps.
   * This is the pair a "tidied" clamp would collapse. */
  c->selection = 11;
  CHECK(lk_history_cursor_readback(c) == 11,
        "an out-of-range row must read back AS STORED, unclamped (got %d)",
        (int)lk_history_cursor_readback(c));
  CHECK(lk_history_cursor(c) == 6,
        "while the renderer clamps it to the last row (got %d)",
        (int)lk_history_cursor(c));
  /* A negative value: the same pair, on the other side. */
  c->selection = -4;
  CHECK(lk_history_cursor_readback(c) == -4,
        "a negative row must read back AS STORED (got %d)",
        (int)lk_history_cursor_readback(c));
  CHECK(lk_history_cursor(c) == 0, "while the renderer clamps to 0 (got %d)",
        (int)lk_history_cursor(c));

  for (i = 0; i < sizeof(k_stored) / sizeof(k_stored[0]); i++) {
    c->selection = k_stored[i];
    printf("HISTORYCURSOR selection=%d readback=%d\n", (int)c->selection,
           (int)lk_history_cursor_readback(c));
    CHECK(lk_history_cursor_readback(c) == k_stored[i],
          "the readback is the int as stored, never a decode (%d -> %d)",
          (int)k_stored[i], (int)lk_history_cursor_readback(c));
  }
  /* The seam the wasm export uses answers the same function, and the table's
   * `cursor` slot still names it. */
  c->selection = 5;
  CHECK(lk_screen_cursor(c) == 5,
        "the cursor seam must answer the row index as stored");
  {
    const lk_screen_page *p = lk_page((uint8_t)LK_SCREEN_HISTORY);
    CHECK(p != 0 && p->cursor == lk_history_cursor_readback,
          "HISTORY's readback moved: the row-index encoding is not this "
          "change's");
  }
}

/* ── ARM 5: THE CONFINEMENT ───────────────────────────────────────────────
 *
 * The lock: no other screen moved. HOME, PLAYING, BROWSE and PLAYLIST are the
 * four finished ports, so they are the leak detectors — their frames and
 * counters are pinned BY VALUE here, and SETTINGS, the one row left on the
 * legacy passes, must still name no `draw`. The values are what the tree has
 * committed for those four screens (the same numbers tests/test_playing_parity.c,
 * tests/test_browse_parity.c and tests/test_playlist_parity.c pin), so a red here
 * means this port — or a later one — reached them. */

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
  printf("HISTORYHOME boot frame=%016llx ops=%d touched=%d cycles=%d\n",
         (unsigned long long)lk_frame_hash(h), h->cc.gfx_ops,
         h->cc.touched_pixels, k != 0 ? k->cycles_est : -1);
  CHECK(lk_frame_hash(h) == 0x1cc201b9395554f7ull,
        "HOME's boot frame moved: the HISTORY port leaked into another page");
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
  printf("HISTORYPLAYING settled frame=%016llx ops=%d touched=%d cycles=%d\n",
         (unsigned long long)lk_frame_hash(h), h->cc.gfx_ops,
         h->cc.touched_pixels, k != 0 ? k->cycles_est : -1);
  /* 0x444d03a30920cae5 is ALSO the committed PLAYING placeholder pin in
   * tests/test_pack_bind.c (PLAYING_PLACEHOLDER) and PLAYING's settled pin in
   * tests/test_browse_parity.c and tests/test_playlist_parity.c — a fourth,
   * independent witness that this frame is the tree's, not this test's
   * invention. */
  CHECK(lk_frame_hash(h) == 0x444d03a30920cae5ull,
        "PLAYING's settled frame moved: the HISTORY port leaked into the second "
        "port");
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
  printf("HISTORYBROWSE twelve frame=%016llx ops=%d touched=%d cycles=%d\n",
         (unsigned long long)lk_frame_hash(h), h->cc.gfx_ops,
         h->cc.touched_pixels, k != 0 ? k->cycles_est : -1);
  CHECK(lk_frame_hash(h) == 0x637faa5bdf71e718ull,
        "BROWSE's twelve-item frame moved: the HISTORY port leaked into the "
        "third port (got %016llx)",
        (unsigned long long)lk_frame_hash(h));
  CHECK(h->cc.gfx_ops == 14, "BROWSE's gfx_ops moved from 14 (got %d)",
        h->cc.gfx_ops);
  CHECK(h->cc.touched_pixels == 67787,
        "BROWSE's touched_pixels moved from 67787 (got %d)",
        h->cc.touched_pixels);

  /* PLAYLIST: eight live playlists, the cursor stepped eight rows down so the
   * six-row window follows — the state tests/test_playlist_parity.c calls
   * `many_rows`, whose frame is visibly not the empty one (a picture the empty
   * image happens to share a hash with would be a weak leak detector). */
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
  printf("HISTORYPLAYLIST many_rows frame=%016llx ops=%d touched=%d "
         "cycles=%d\n",
         (unsigned long long)lk_frame_hash(h), h->cc.gfx_ops,
         h->cc.touched_pixels, k != 0 ? k->cycles_est : -1);
  CHECK(lk_frame_hash(h) == 0xc783bd0667e09bd0ull,
        "PLAYLIST's eight-row frame moved: the HISTORY port leaked into the "
        "fourth port (got %016llx)",
        (unsigned long long)lk_frame_hash(h));
  CHECK(h->cc.gfx_ops == 16, "PLAYLIST's gfx_ops moved from 16 (got %d)",
        h->cc.gfx_ops);
  CHECK(h->cc.touched_pixels == 45320,
        "PLAYLIST's touched_pixels moved from 45320 (got %d)",
        h->cc.touched_pixels);

  /* THE LIST IS EMPTY, so it is not written as one. Every earlier port's
   * confinement arm ended with a `k_legacy[]` array naming the rows still on
   * the five passes, and SETTINGS was the last name in this file's copy of it.
   * The port that took SETTINGS onto `draw` (src/screens/settings/page.c,
   * lk_settings_page_draw) emptied that array, so the claim is a WALK now: every
   * LK_SCREEN_* id names `draw` and no legacy hook, which is what `k_legacy[]`
   * said about the other rows, stated for all six so there is no list left to
   * be short of. tests/test_screen_table.c rule 4 is the same fact from the
   * struct's side, and tests/test_settings_parity.c owns SETTINGS' own parity
   * and confinement arms. */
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
  /* And HISTORY's row is the one that moved: `draw`, and none of the legacy
   * passes. The slots are read through the table's one accessor, so this is the
   * row the frame runs and not a second copy of it. */
  {
    const lk_screen_page *p = lk_page((uint8_t)LK_SCREEN_HISTORY);
    CHECK(p != 0 && p->draw == lk_history_page_draw,
          "HISTORY's row must name the page's draw hook");
    CHECK(p != 0 && p->gfx == 0 && p->ctrl == 0 && p->text == 0 &&
              p->menu == 0,
          "HISTORY's row still names a legacy pass: the table would draw it "
          "twice, or never");
    CHECK(p != 0 && p->cursor == lk_history_cursor_readback,
          "HISTORY's cursor readback moved: it is not this change's to move");
    /* The face is still the exported painter, and nothing renamed it. */
    CHECK(p != 0 && p->draw != lk_history_draw,
          "HISTORY's row must name the FRAME, not the face: lk_history_draw is "
          "the exported painter the page calls");
  }
}

int main(void) {
  gate_frame_parity();
  gate_two_switches();
  gate_what_is_in_view();
  gate_cursor_encoding();
  gate_confinement();
  if (failures != 0) {
    printf("history-parity: FAIL (%d check(s))\n", failures);
    return 1;
  }
  printf("history-parity: OK (the legacy sequence and lk_history_page_draw "
         "agree on every pixel of every HISTORY state including the committed "
         "seven-session fixture, the two menu gates are the only thing the page "
         "decides, the row-index cursor encoding did not move, and HOME, "
         "PLAYING, BROWSE and PLAYLIST did not)\n");
  return 0;
}
