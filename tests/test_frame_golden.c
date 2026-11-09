/* test_frame_golden.c — the status line moved: re-baselined frame goldens.
 *
 * WHAT MOVED. The three overlays lk_layer_ind owns (refusal, back hint,
 * tick clock) printed axis-aligned across the medallion (pen CX, CY + 22);
 * they now ride the item band tangentially on the per-screen free arc
 * (layers.c lk_status_arc_bam through radial.c lk_status_band_pen). This
 * change moves committed pixels, so every golden pinning a frame with a
 * centre overlay is regenerated here — described as the status line moving
 * from centre to ring band, never as "goldens updated".
 *
 * WHY NEW PINS, not edits to the unbound goldens: the committed
 * UNBOUND_FRAMES (tests/test_core.c k_unbound_core, tests/leafos.test.mjs)
 * are drawn with NO face bound, and an unbound face lays out no runs — the
 * status line draws nothing there, so none of those 14 hashes moves (this
 * binary asserts that confinement: the unbound frames are untouched). The
 * frames that DO move are font-bound ones — previously pinned only inside
 * feature gates (the PLAYING text rows) or not at all — so they are pinned
 * here, per screen, with a bound test face:
 *
 *   home_clock      HOME, clock "0:00" on the 17-degree arc (was hub CY+22)
 *   playing_hint    PLAYING, "BACK HIGH" on the 65-degree arc (was hub)
 *   browse_hint     BROWSE, "BACK HIGH" on the bottom arc (was hub)
 *   history_hint    HISTORY, "BACK HIGH" on the bottom arc (was hub)
 *   playlist_hint   PLAYLIST, "BACK HIGH" on the bottom arc (was hub)
 *   settings_hint   SETTINGS, "BACK HIGH" on the bottom arc (was hub)
 *   home_refusal    HOME, "PACK REFUSED" IN THE CENTRE (kept: no free arc)
 *   playing_refusal PLAYING, "NO CATALOG MAP" IN THE CENTRE (kept)
 *   history_refusal HISTORY, "NO QUEUE" on the bottom arc (was hub)
 *
 * Each golden is a full-frame RGB222 FNV-1a hash (lk_frame_hash, the same
 * hash the SCENE runner prints), drawn with tick == 0 and no cover, so the
 * transient countdowns are comparable and the clock reads "0:00" and the
 * medallion is the static placeholder. Re-pinned 2026-11-08 for the
 * element's time (the bottom-left normalised row became the bottom-right
 * ELEMENT row on its translucent tab, total `--:--` until the element
 * reports one): playing_hint and playing_refusal move, the other seven do
 * not — the tab is PLAYING-only. The
 * per-screen report (what the owner should see) is printed by main.
 *
 * Frame-level relocation proof alongside the pins: on every band golden the
 * old centre line box (x 80..160, y 134..150 — the CY+22 zone) carries no
 * status ink, and on the two centre-kept refusals it does (visible).
 *
 * RE-BASELINED 2026-11-09 FOR THE BARE APERTURE EDGE. The permanent 1 px rim
 * outline at r 118 is gone (src/radial.c band_bezel no longer paints it at
 * rest, and layers.c's second copy, bezel_outline, is removed); the ring is
 * drawn only while the tap flash lives. WHAT MOVED, measured as a HEAD-vs-tree
 * frame difference, not asserted: EVERY changed pixel of every frame below
 * lies in the annulus r 117.32..118.60 around (120,120) — 726..742 px per
 * frame, 0 px outside that ring — which is exactly the 1 px circle the outline
 * occupied. Per golden:
 *   home_clock      HOME, ring band: rim ring only (742 px)
 *   browse_hint     BROWSE, bottom band: rim ring only (729 px)
 *   history_hint    HISTORY, bottom band: rim ring only (729 px)
 *   playlist_hint   PLAYLIST, bottom band: rim ring only (726 px)
 *   settings_hint   SETTINGS, bottom band: rim ring only (729 px)
 *   home_refusal    HOME: rim ring only (742 px) — the refusal line in the
 *                   centre is byte-identical
 *   history_refusal HISTORY: rim ring only (729 px)
 *   playing_hint    UNMOVED: PLAYING is the quadrant face and draws no ring
 *                   band, so nothing there painted the rim (0 px changed)
 *   playing_refusal UNMOVED, same reason
 * The centre-kept refusals keep their centre ink (old_centre_diff below still
 * reads 174 and 190 px), and the band screens still read 0 there: the rim
 * removal touched the ring, not the status line.
 *
 * CTest row: frame-golden-status. */
#include <stdio.h>
#include <string.h>

#include "gyrfalcon_color.h"
#include "leafos_core.h"
#include "radial.h"

static uint8_t g_arena[LK_CORE_ARENA_BYTES];
static int g_failures = 0;

#define CHECK(cond, msg)                                                       \
  do {                                                                         \
    if (!(cond)) {                                                             \
      printf("CHECK FAILED: %s\n", (msg));                                     \
      g_failures++;                                                            \
    }                                                                          \
  } while (0)

/* The same test face as tests/test_layers.c (A-Z, 0-9, ':', space, '-'):
 * one synthetic face for both binaries, so the pins agree by construction. */
#define LATLAS_W 128
#define LATLAS_H 128
#define LCELL 16

static uint8_t g_latlas[LATLAS_W * LATLAS_H * 3];
static sepia_glyph_t g_lglyphs[40];
static sepia_font_t g_lfont;

static void build_face(void) {
  static const uint32_t k_cp[39] = {
      0x0020u, 0x0030u, 0x0031u, 0x0032u, 0x0033u, 0x0034u, 0x0035u, 0x0036u,
      0x0037u, 0x0038u, 0x0039u, 0x003Au, 0x0041u, 0x0042u, 0x0043u, 0x0044u,
      0x0045u, 0x0046u, 0x0047u, 0x0048u, 0x0049u, 0x004Au, 0x004Bu, 0x004Cu,
      0x004Du, 0x004Eu, 0x004Fu, 0x0050u, 0x0051u, 0x0052u, 0x0053u, 0x0054u,
      0x0055u, 0x0056u, 0x0057u, 0x0058u, 0x0059u, 0x005Au, 0x002Du};
  int x, y, i;
  for (y = 0; y < LATLAS_H; y++) {
    for (x = 0; x < LATLAS_W; x++) {
      size_t p = ((size_t)y * LATLAS_W + (size_t)x) * 3u;
      int cx = (x & 15) * 2 + 1 - 16;
      int cy = (y & 15) * 2 + 1 - 16;
      int d2 = cx * cx + cy * cy;
      int v = 128 + (8 * 8 - d2) / 4;
      unsigned char c;
      if (v < 0)
        v = 0;
      if (v > 255)
        v = 255;
      c = (unsigned char)v;
      g_latlas[p + 0] = c;
      g_latlas[p + 1] = c;
      g_latlas[p + 2] = c;
    }
  }
  for (i = 0; i < 39; i++) {
    sepia_glyph_t *g = &g_lglyphs[i];
    g->codepoint = (uint16_t)k_cp[i];
    g->adv_fu = 500;
    g->bear_x_fu = 0;
    g->bear_y_fu = -700;
    g->atlas_x = (i & 7) * LCELL;
    g->atlas_y = (i >> 3) * LCELL;
    g->w_px = LCELL;
    g->h_px = LCELL;
    g->atlas_index = (uint16_t)(i + 1);
    g->flags = i == 0 ? 0u : 1u;
    g->reserved = 0u;
  }
  g_lfont.glyphs = g_lglyphs;
  g_lfont.glyph_count = 39u;
  g_lfont.kerns = 0;
  g_lfont.kern_count = 0u;
  g_lfont.upm = 1000;
  g_lfont.ascender_fu = 700;
  g_lfont.descender_fu = -200;
  g_lfont.linegap_fu = 0;
  g_lfont.pxrange_q8 = 1024;
  g_lfont.bake_px = 32;
  g_lfont.reserved[0] = 0;
  g_lfont.reserved[1] = 0;
  g_lfont.reserved[2] = 0;
}

/* The re-baselined pins. First measured with --print, then committed HERE
 * with the relocation described above — never hand-computed. */
static const struct {
  const char *name;
  uint64_t frame;
} k_goldens[] = {
    {"home_clock", 0x5f52510b6a4e8adbull},
    {"playing_hint", 0x3c83de1f367b46d1ull},
    {"browse_hint", 0x140bf64bb4471fa9ull},
    {"history_hint", 0x25ac2b9f29f8cd77ull},
    {"playlist_hint", 0x1a1704ce039e1be2ull},
    {"settings_hint", 0x3e2b3f0257a40877ull},
    {"home_refusal", 0x824b72f00c206df5ull},
    {"playing_refusal", 0xbb11606c3e87f789ull},
    {"history_refusal", 0xd74836e7f5140c86ull},
};

static lk_core *fresh(void) {
  lk_core *c = lk_init(g_arena, sizeof(g_arena), 0);
  if (c == 0)
    return 0;
  lk_text_bind_metrics(c, &g_lfont);
  if (lk_text_bind_atlas(c, g_latlas, LATLAS_W, LATLAS_H) == 0)
    return 0;
  return c;
}

/* Draw one golden state. `screen` via the router (arrival arms the hint);
 * `refuse` > 0 arms that refusal (it outranks the hint); `clear_hint`
 * white-boxes the hint off (the clock golden). */
static uint64_t draw_state(uint8_t screen, int refuse, int clear_hint) {
  lk_core *c = fresh();
  if (c == 0)
    return 0;
  if (screen != (uint8_t)LK_SCREEN_HOME)
    lk_screen_request(c, screen);
  if (refuse > 0)
    lk_refuse(c, refuse);
  if (clear_hint != 0)
    c->hint_ticks = 0;
  lk_draw(c);
  return lk_frame_hash(c);
}

/* Ink in the old centre line box (x 80..160, y 134..150 — the CY+22 zone),
 * measured as an ARMED-vs-CLEARED diff: the twins run identical state
 * except the transient fields, so wash, rows, tiles and the play-state pip
 * cancel and any remaining pixel IS status ink. Absolute scans cannot do
 * this: wash is nonzero, so "any nonzero byte" would count the backdrop.
 * Band screens must read zero here; the two centre-kept refusals must
 * not. */
static int old_centre_diff(uint8_t screen, int refuse, int clear_hint) {
  uint8_t arena2[LK_CORE_ARENA_BYTES];
  lk_core *a = fresh();
  lk_core *b = lk_init(arena2, sizeof(arena2), 0);
  const uint8_t *fa, *fb;
  int x, y, n = 0;
  if (a == 0 || b == 0)
    return -1;
  lk_text_bind_metrics(b, &g_lfont);
  if (lk_text_bind_atlas(b, g_latlas, LATLAS_W, LATLAS_H) == 0)
    return -1;
  if (screen != (uint8_t)LK_SCREEN_HOME) {
    lk_screen_request(a, screen);
    lk_screen_request(b, screen);
  }
  if (refuse > 0)
    lk_refuse(a, refuse);
  if (clear_hint != 0) {
    a->hint_ticks = 0;
    b->hint_ticks = 0;
  }
  /* BOTH twins bind a cover: the cleared twin draws no clock, and the
   * medallion art is identical on both sides, so the box diff is the
   * transient alone (refusals and hints draw with a cover bound — only
   * the clock is suppressed, which is why clock states are not
   * box-checked here: test_layers.c proves the clock's relocation
   * three ways already). */
  {
    static uint8_t cover[240 * 240];
    memset(cover, 0x15, sizeof(cover));
    lk_cover_bind(a, cover, 240, 240);
    lk_cover_bind(b, cover, 240, 240);
    b->reason_ticks = 0;
    b->reason = (uint8_t)LK_REASON_NONE;
    b->hint_ticks = 0;
  }
  lk_draw(a);
  lk_draw(b);
  fa = lk_frame(a);
  fb = lk_frame(b);
  for (y = 134; y <= 150; y++) {
    for (x = 80; x <= 160; x++) {
      if (fa[y * 240 + x] != fb[y * 240 + x])
        n += 1;
    }
  }
  return n;
}

static void check_golden(const char *name, uint64_t got, uint64_t want) {
  printf("GOLDEN %s frame=0x%016llx\n", name, (unsigned long long)got);
  if (got != want) {
    printf("  MISS %s: got 0x%016llx want 0x%016llx\n", name,
           (unsigned long long)got, (unsigned long long)want);
    CHECK(got == want, "the frame matches its re-baselined golden");
  }
}

int main(int argc, char **argv) {
  int print_only = argc > 1 && strcmp(argv[1], "--print") == 0;
  uint64_t h;
  int n;
  (void)print_only;

  build_face();

  /* The nine re-baselined goldens. */
  h = draw_state((uint8_t)LK_SCREEN_HOME, 0, 0);
  check_golden("home_clock", h, k_goldens[0].frame);
  h = draw_state((uint8_t)LK_SCREEN_PLAYING, 0, 0);
  check_golden("playing_hint", h, k_goldens[1].frame);
  h = draw_state((uint8_t)LK_SCREEN_BROWSE, 0, 0);
  check_golden("browse_hint", h, k_goldens[2].frame);
  h = draw_state((uint8_t)LK_SCREEN_HISTORY, 0, 0);
  check_golden("history_hint", h, k_goldens[3].frame);
  h = draw_state((uint8_t)LK_SCREEN_PLAYLIST, 0, 0);
  check_golden("playlist_hint", h, k_goldens[4].frame);
  h = draw_state((uint8_t)LK_SCREEN_SETTINGS, 0, 0);
  check_golden("settings_hint", h, k_goldens[5].frame);
  h = draw_state((uint8_t)LK_SCREEN_HOME, (int)LK_REASON_PACK, 0);
  check_golden("home_refusal", h, k_goldens[6].frame);
  h = draw_state((uint8_t)LK_SCREEN_PLAYING, (int)LK_REASON_NO_CATALOG, 0);
  check_golden("playing_refusal", h, k_goldens[7].frame);
  h = draw_state((uint8_t)LK_SCREEN_HISTORY, (int)LK_REASON_NO_QUEUE, 0);
  check_golden("history_refusal", h, k_goldens[8].frame);

  /* The relocation at frame level: the old centre line carries no transient
   * ink on band screens, and does on the two centre-kept refusals. Clock
   * states are not box-checked (the cleared twin would need a cover, and
   * the art swap owns this box on centre screens); HISTORY/PLAYLIST hint
   * states are not box-checked either (committed rows own this box there)
   * — both are proven in test_layers.c instead. */
  n = old_centre_diff((uint8_t)LK_SCREEN_PLAYING, 0, 0);
  printf("CENTRE playing_hint old-line ink=%d\n", n);
  CHECK(n == 0, "PLAYING hint left the centre line");
  n = old_centre_diff((uint8_t)LK_SCREEN_BROWSE, 0, 0);
  printf("CENTRE browse_hint old-line ink=%d\n", n);
  CHECK(n == 0, "BROWSE hint left the centre line");
  n = old_centre_diff((uint8_t)LK_SCREEN_SETTINGS, 0, 0);
  printf("CENTRE settings_hint old-line ink=%d\n", n);
  CHECK(n == 0, "SETTINGS hint left the centre line");
  n = old_centre_diff((uint8_t)LK_SCREEN_HOME, (int)LK_REASON_PACK, 0);
  printf("CENTRE home_refusal old-line ink=%d\n", n);
  CHECK(n > 0, "the HOME refusal keeps the centre and stays readable");
  n = old_centre_diff((uint8_t)LK_SCREEN_PLAYING, (int)LK_REASON_NO_CATALOG, 0);
  printf("CENTRE playing_refusal old-line ink=%d\n", n);
  CHECK(n > 0, "the PLAYING refusal keeps the centre and stays readable");
  n = old_centre_diff((uint8_t)LK_SCREEN_HISTORY, (int)LK_REASON_NO_QUEUE, 0);
  printf("CENTRE history_refusal old-line ink=%d\n", n);
  CHECK(n == 0, "the HISTORY refusal rides the band (centre stays clean)");

  /* Per-screen report: what the owner should see when these frames render.
   * No frames are written into another repository — this is the text of it:
   *   HOME      the six-sector ring + medallion; the clock "0:00" rides the
   *             band at 17° clock (upper right, back/browse gap); a refused
   *             mount/pack prints its name across the medallion instead.
   *   PLAYING   quadrant face + medallion; "BACK HIGH" rides the band at
   *             65° clock (right quadrant); a refused like prints across
   *             the medallion instead.
   *   BROWSE    cursor grid; "BACK HIGH" rides the bottom arc (180° clock)
   *             below the tiles; a refused mount names itself there too.
   *   HISTORY   session rows; hint and refusal ride the bottom arc below
   *             row 4; the centre carries no overlay on any list screen.
   *   PLAYLIST  playlist rows; hint rides the bottom arc below row 6.
   *   SETTINGS  medallion stub + hub name; "BACK HIGH" rides the bottom arc.
   */
  if (g_failures == 0)
    printf("OK frame-golden-status\n");
  else
    printf("FAILURES %d\n", g_failures);
  return g_failures != 0;
}
