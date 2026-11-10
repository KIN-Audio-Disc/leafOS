/* test_frame_golden.c — what a settled frame must SATISFY, and two coarse
 * pins kept for the drift no property list anticipates.
 *
 * THE COMPLAINT THIS FILE ANSWERS. Until this change every screen in this
 * file was pinned as a full-frame RGB222 FNV-1a hash compiled in as a
 * constant (`GOLDEN <name> frame=0x%016llx`). A full-frame hash is maximal
 * coupling — any pixel anywhere fails it — with minimal information: the
 * diagnostic is 16 hex digits, so a designer transcribes opaque numbers and a
 * reviewer cannot see what moved. The owner's words: goldens "aren't very
 * useful as we're doing UI work". That is structural, not attitudinal, and
 * the previous re-baseline proved it: the honest description of that work was
 * a separate measurement (every changed pixel in the annulus r 117.32..118.60)
 * because the hashes themselves said nothing at all.
 *
 * SO: the things that ACTUALLY MATTER and churn constantly are stated as
 * PROPERTIES over the framebuffer these tests already build. measure() below
 * is the one instrument; every property reads it, and none of them pins a
 * pixel coordinate of the shipped composition (the radii come from radial.h,
 * the ground is read back off the frame itself).
 *
 *   NO PRINTED CIRCLE     the annulus r 117..119 — the bezel outline's own
 *   AT THE APERTURE EDGE  radius, LK_RADIAL_BEZEL_OUT +- 1 — carries no
 *                         CIRCLE at rest on any settled ring-band screen.
 *                         "Circle" is measured as: how many of the 24 clock
 *                         buckets (15 deg each, 0 = 12 o'clock) hold ink
 *                         anywhere in that annulus. The status band's
 *                         volume/battery arcs live in the annulus and sweep at
 *                         most three quarters of the turn (180 + 90 deg), so
 *                         20 of 24 buckets is the ceiling (18 swept + one
 *                         bucket at each end for the endpoints' rounding);
 *                         today's frames measure 13. A printed outline is 24.
 *                         NOTE the honest name: this is NOT "the rim is empty".
 *                         It is empty of a CIRCLE, which is what the removed
 *                         permanent outline was and what an arc, a glyph, a row
 *                         or a divider can never be.
 *   THE ONE EXCEPTION     PLAYING draws a documented panel silhouette (a 2 px
 *                         ring at r 118..119, layers.c lk_playing_face). It is
 *                         asserted BY NAME here instead of being smuggled into
 *                         a loosened threshold: PLAYING's rim must hold all 24
 *                         buckets, and the other five screens must not hold
 *                         more than 20. THIS IS A FINDING THE PROPERTY MAKES
 *                         VISIBLE: "the ring is drawn only while the tap flash
 *                         lives" is true of the MENU's outline and false of
 *                         PLAYING, which keeps a permanent circle at r 118..119
 *                         on every frame.
 *   FLUSH AT THE EDGE     two measurements, because one alone can be fooled:
 *                         (i) the outermost lit pixel is at r >=
 *                         LK_RADIAL_RING_OUT (116) on every settled screen —
 *                         the composition uses the round panel to its edge;
 *                         (ii) on HOME, the screen with an ITEM RING, the
 *                         band's own outer two pixels (r 114..116) are lit in
 *                         every one of the 24 clock buckets — the ring reaches
 *                         the bezel all the way round instead of stopping
 *                         short. (ii) is what makes "the ring is flush"
 *                         falsifiable: (i) alone is answered by the status
 *                         band's arcs on every screen.
 *   THE APERTURE          no byte outside r 120 is nonzero, in any state
 *                         (gyrfalcon writes aperture-outside pixels 0; this
 *                         asserts leafos's frame path never bypasses that
 *                         writer). Paired with the ground-coverage check so
 *                         "lit" cannot degenerate into "everything".
 *   THE TAP FLASH IS      a tap arms flash_ticks and the frame MOVES that tick
 *   TRANSIENT (two-sided) (PLAYING's touched quadrant takes the accent), the
 *                         moved pixels are inside the touched quadrant, and
 *                         once the countdown expires the frame is
 *                         byte-identical to the same frame drawn with the
 *                         flash never armed. Both halves or neither: "nothing
 *                         is lit" alone would also be true of a flash that
 *                         never fired.
 *   DETERMINISM           the same op sequence on two independent cores is the
 *                         same frame, byte for byte (memcmp of 57600 B, not
 *                         just an equal hash).
 *
 * WHAT IS *NOT* ASSERTED HERE, AND WHY (a finding, not a loosening): the rim
 * is not where the shipped tap flash shows, and the annulus r 117..119 is not
 * empty on any screen. The transient ring lives in src/radial.c band_bezel,
 * and no shipped screen reaches it — lk_radial_active() returns NULL in the
 * kestrel era, so the ring band is composed only by tools/radialpreview and
 * src/radial_wasm.c. Measured on this tree: the annulus holds the status
 * band's volume and battery arcs on EVERY screen — 212..229 lit px spread over
 * 13 of the 24 clock buckets (the volume arc 0..~90 deg clockwise, the battery
 * arc ~255..360 deg counter-clockwise) — so "no lit pixel in r 117..119" is
 * FALSE today, on every screen, and asserting it would need a src/ change
 * (layers.c moving the arcs out of that annulus) that this change is not
 * allowed to make. What is asserted instead is the carrier of the question:
 * is the edge a PRINTED CIRCLE? The shipped flash's own visible surface is the
 * two-sided property above, and the bezel ring's own bare/transient pair is
 * measured where it IS reachable: tests/test_radial.c
 * (radial-frame-determinism, the "RDLEDGE" lines).
 *
 * EACH PROPERTY HAS BEEN SEEN FAILING, one at a time, by breaking the thing it
 * names and watching THIS assertion — and not the others — report it (the
 * mutation was reverted in every case; src/ carries none of it):
 *
 *   NO PRINTED CIRCLE   layers.c lk_layer_ind: the removed permanent rim
 *                       outline re-added at r 118 -> 24/24 buckets on the 12
 *                       ring-band states, PLAYING still 24/24 (unchanged), the
 *                       flush/aperture properties unaffected.
 *   THE SILHOUETTE      (same mutation's other half: PLAYING was never the
 *                       screen that answered, which is what makes the exception
 *                       a named one and not a threshold).
 *   FLUSH (ii)          layers.c home_ring_face: the ring's outer radius 116 ->
 *                       100 -> edge_buckets 24/24 -> 13/24 on the 3 HOME
 *                       states, rim and aperture unaffected.
 *   THE APERTURE        one byte written outside r 120 in the frame copy ->
 *                       outside=1 on the BROWSE states only. (The engine clips
 *                       and zeroes that border, so this one cannot be reached
 *                       through the drawing API: the check guards the frame
 *                       PATH against bypassing gyrfalcon's writer.)
 *   THE TAP FLASH       tick.c: the flash countdown removed -> "the flash
 *                       expires on its own" and the byte-identical-after
 *                       assertion fail; the visible-half assertions still pass,
 *                       which is exactly why both halves are asserted.
 *   DETERMINISM         layers.c lk_layer_ind: a draw-order-dependent pixel ->
 *                       the two cores' 57600-byte frames differ. (Any such
 *                       mutation also perturbs the flash twin's comparison —
 *                       that is the same defect seen twice, not a false alarm.)
 *   LABELS ON THEIR     radial.c lk_radial_label_pen: a 6 px lateral offset ->
 *   BISECTOR            tests/test_radial.c radial-labels-rotated reports 216
 *                       off-ray pens while the RUN-ANGLE check (the pre-existing
 *                       one) stays green: the new property catches what the old
 *                       one could not.
 *   THE EDGE, BOTH      radial.c band_bezel: the flash guard removed -> both
 *   HALVES              "at rest the bezel annulus is bare" and "when the flash
 *                       countdown reaches 0 the edge is bare again" fail while
 *                       the "a live flash paints the whole ring" half still
 *                       passes — the permanent outline is what the two zeros
 *                       are for.
 *
 * The two surviving pins are coarse on purpose. `home_clock` is UNCHANGED by
 * the phantom-volume-arc change (HOME declares LK_ARC_VOLUME and keeps its
 * arc), and `playing_refusal` was RE-BASELINED by it, for the one reason
 * step 3's wiring half exists: PLAYING declares `arc = LK_ARC_SEEK`, so the
 * band stops painting the volume under it. Measured against HEAD by
 * differencing the two frames: 350 B differ, every one in the annulus
 * r 115.4..117.6 around (120,120), 0 B anywhere else — the centre refusal, the
 * rows, the glyphs and the battery arc are byte-identical.
 *   home_clock       HOME with the clock on the 17-degree arc — the only HOME
 *                    string, and the frame that carries the ring band, the
 *                    medallion placeholder and the status arc together.
 *   playing_refusal  PLAYING with "NO CATALOG MAP" in the centre — the densest
 *                    text frame and the centre-kept refusal.
 * Everything the other seven hashes covered that the properties above do NOT
 * cover (the exact glyph placement of each status line) is pinned where it
 * belongs and is unchanged by this change: tests/test_layers.c
 * (status-band-placement: the free arc per screen, the placed strings' runs,
 * band/disc/row disjointness, armed-vs-cleared wiring) and the centre-line
 * diffs at the bottom of this file, which are ARMED-vs-CLEARED diffs rather
 * than pins.
 *
 * CTest row: frame-golden-status. */
#include <stdio.h>
#include <string.h>

#include "gyrfalcon_color.h"
#include "design_goldens.h"
#include "leafos_core.h"
#include "leafos_math.h"
#include "radial.h"

static uint8_t g_arena[LK_CORE_ARENA_BYTES];
static int g_failures = 0;
/* How many DESIGN goldens the switch excused this run (tests/design_goldens.h).
 * Counted so the summary line can never say 0 while a pin is off. */
static int g_design_skipped = 0;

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

/* ── The two coarse pins (values NOT touched by this change) ─────────────
 *
 * THESE TWO ARE THE ONLY DESIGN GOLDENS IN THIS FILE, and the only assertions
 * here that the design-goldens switch (tests/design_goldens.h) may excuse.
 * Everything else below — the properties, the tap flash's two halves, the
 * determinism memcmp, the centre-line diffs — is CORRECTNESS and stays
 * enforced in every mode. Re-baselining these two is a deliberate act in the
 * commit that changes the design, with the before/after shown; the switch
 * exists so a redesign can see the other 26 assertions go green first. */
static const struct {
  const char *name;
  uint64_t frame;
} k_goldens[] = {
    {"home_clock", 0x5f52510b6a4e8adbull},
    {"playing_refusal", 0x289fc7fd4cc2bb03ull},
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

/* Draw one pinned state. `screen` via the router (arrival arms the hint);
 * `refuse` > 0 arms that refusal (it outranks the hint); `clear_hint`
 * white-boxes the hint off (the clock state). */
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

/* THE TWO COARSE PINS, one of them switchable — see the header comment above
 * `k_goldens`. The frame is still drawn and still printed either way; only the
 * COMPARISON against the compiled-in constant is switched off, by name, and
 * the run says so twice (this line and the summary in main). Nothing here is
 * deleted: clear LEAFOS_DESIGN_GOLDENS and the assertion is back, unchanged. */
static void check_golden(const char *name, uint64_t got, uint64_t want) {
  printf("GOLDEN %s frame=0x%016llx\n", name, (unsigned long long)got);
  if (!lk_design_goldens_enabled()) {
    if (got != want) {
      printf("  MISS %s: got 0x%016llx want 0x%016llx\n", name,
             (unsigned long long)got, (unsigned long long)want);
      CHECK(got == want, "the frame matches its coarse pin");
    }
  } else {
    lk_design_goldens_skip(name);
    g_design_skipped++;
  }
}

/* ══ THE INSTRUMENT ══════════════════════════════════════════════════════
 *
 * One measurement of one frame, in the round panel's own coordinates. The
 * radii are radial.h's and the palette ground is read back OFF THE FRAME (its
 * modal byte), so a palette change moves the ground with the picture and
 * "lit" keeps meaning "not the ground" instead of "not black".
 *
 * A CLOCK BUCKET is 15 degrees, 0 = 12 o'clock, clockwise — the same clock
 * frame the rest of the product reads (kestrel_sector_angles,
 * lk_status_band_pen). The RIM is the annulus around the bezel outline's own
 * radius (LK_RADIAL_BEZEL_OUT +- 1): that is where a permanent outline is
 * printed, so that is where "is there a circle?" is asked. Counting BUCKETS
 * and not pixels is what makes the answer survive a redesign: a moved arc
 * changes the count by a few, a printed ring takes it to 24. */
#define F_W LK_COLOR_W
#define F_H LK_COLOR_H
#define F_CX LK_RADIAL_CX
#define F_CY LK_RADIAL_CY
#define F_AP_R LK_RADIAL_APERTURE_R
#define F_BUCKETS 24
#define F_RIM_IN (LK_RADIAL_BEZEL_OUT - 1) /* 117 */
#define F_RIM_OUT (LK_RADIAL_BEZEL_OUT + 1) /* 119 */
/* The item band's OWN outer edge: the last two pixels before the bezel. This is
 * where "the ring is flush" is measured, because it is the only radius at which
 * the ring's ink and the status band's arcs do not share the same annulus. */
#define F_EDGE_IN (LK_RADIAL_RING_OUT - 2) /* 114 */

/* The status band's two arcs (layers.c lk_layer_ind) grow from 12 o'clock in
 * opposite directions: volume a half turn clockwise, battery a quarter turn
 * counter-clockwise. Three quarters of the turn (18 buckets) is the most they
 * can sweep, and an endpoint that lands mid-bucket lights the bucket it ends
 * in — one more at each end, so 20 of 24. Derived from the arcs' own contract,
 * not measured off a golden; a printed outline is 24. */
#define F_RIM_MAX_BUCKETS (((F_BUCKETS * 3) / 4) + 2)

typedef struct {
  uint8_t ground;      /* the frame's modal byte (the ground it is drawn on) */
  int ground_px;       /* aperture pixels carrying the ground */
  int aperture_px;     /* pixels inside r <= 120 (the visible disc) */
  int outside_nonzero; /* bytes outside r 120 that are not the zeroed border */
  int lit;             /* aperture pixels that are not the ground */
  int lit_104_119;     /* ink in the annulus 104..119 (ring + status band) */
  int max_lit_r2;      /* squared radius of the outermost lit pixel, 0 none */
  int rim_buckets;     /* of 24 clock buckets holding ink in r 117..119 */
  int rim_lit;         /* lit pixels in that annulus */
  int band_max_r2;     /* outermost lit pixel INSIDE the item band */
  int edge_buckets;    /* of 24 clock buckets lit at the item band's edge */
} frame_props;

static void measure(const uint8_t *f, frame_props *p) {
  int hist[256];
  uint32_t rim, edge;
  int x, y, i, best;

  memset(p, 0, sizeof(*p));
  memset(hist, 0, sizeof(hist));
  rim = 0u;
  edge = 0u;

  /* Pass 1: the ground. The backdrop dominates a 240 px disc by construction
   * (lk_draw paints it over the whole panel before anything else), so the
   * modal byte IS the ground; a CHECK below requires it to actually dominate,
   * so a frame that makes this definition meaningless fails instead of
   * passing trivially. */
  for (y = 0; y < F_H; y++) {
    for (x = 0; x < F_W; x++) {
      int dx = x - F_CX;
      int dy = y - F_CY;
      uint8_t v = f[y * F_W + x];
      if (dx * dx + dy * dy > F_AP_R * F_AP_R) {
        if (v != 0u)
          p->outside_nonzero++;
        continue;
      }
      p->aperture_px++;
      hist[v]++;
    }
  }
  best = 0;
  for (i = 1; i < 256; i++)
    if (hist[i] > hist[best])
      best = i;
  p->ground = (uint8_t)best;
  p->ground_px = hist[best];

  /* Pass 2: the ink. */
  for (y = 0; y < F_H; y++) {
    for (x = 0; x < F_W; x++) {
      int dx, dy, r2, clock, bucket;
      uint8_t v = f[y * F_W + x];
      if (v == p->ground)
        continue;
      dx = x - F_CX;
      dy = y - F_CY;
      r2 = dx * dx + dy * dy;
      if (r2 > F_AP_R * F_AP_R)
        continue; /* counted as outside_nonzero above, never as ink */
      if (dx == 0 && dy == 0)
        continue; /* the centre has no direction, hence no bucket */
      p->lit++;
      if (r2 > p->max_lit_r2)
        p->max_lit_r2 = r2;
      if (r2 >= 104 * 104 && r2 <= F_RIM_OUT * F_RIM_OUT)
        p->lit_104_119++;
      if (r2 <= (int)(LK_RADIAL_RING_OUT * LK_RADIAL_RING_OUT) &&
          r2 > p->band_max_r2)
        p->band_max_r2 = r2;
      /* Panel BAM -> clock BAM (0 = 12 o'clock, clockwise) -> 15 deg bucket.
       * INTEGER only, through the core's one atan2 (leafos_math.h). */
      clock = (int)((lk_atan2_bam((int32_t)dy, (int32_t)dx) +
                     (int32_t)(LK_TURN / 4)) &
                    (int32_t)(LK_TURN - 1));
      bucket = (clock * F_BUCKETS) / (int)LK_TURN;
      if (r2 >= F_RIM_IN * F_RIM_IN && r2 <= F_RIM_OUT * F_RIM_OUT) {
        p->rim_lit++;
        rim |= (uint32_t)1u << (uint32_t)bucket;
      }
      if (r2 >= F_EDGE_IN * F_EDGE_IN &&
          r2 <= (int)(LK_RADIAL_RING_OUT * LK_RADIAL_RING_OUT))
        edge |= (uint32_t)1u << (uint32_t)bucket;
    }
  }
  for (i = 0; i < F_BUCKETS; i++) {
    if ((rim & ((uint32_t)1u << (uint32_t)i)) != 0u)
      p->rim_buckets++;
    if ((edge & ((uint32_t)1u << (uint32_t)i)) != 0u)
      p->edge_buckets++;
  }
}

/* One settled state of the shipped composition, drawn exactly the way the
 * coarse pins are drawn (tick 0, no cover, the path's own transients armed or
 * cleared as named). */
typedef struct {
  const char *name;
  uint8_t screen;
  int refuse;
  int clear_hint;
} frame_state;

static const frame_state k_states[] = {
    {"home_hint", LK_SCREEN_HOME, 0, 0},
    {"home_clock", LK_SCREEN_HOME, 0, 1},
    {"playing_hint", LK_SCREEN_PLAYING, 0, 0},
    {"playing_clock", LK_SCREEN_PLAYING, 0, 1},
    {"browse_hint", LK_SCREEN_BROWSE, 0, 0},
    {"browse_clock", LK_SCREEN_BROWSE, 0, 1},
    {"history_hint", LK_SCREEN_HISTORY, 0, 0},
    {"history_clock", LK_SCREEN_HISTORY, 0, 1},
    {"playlist_hint", LK_SCREEN_PLAYLIST, 0, 0},
    {"playlist_clock", LK_SCREEN_PLAYLIST, 0, 1},
    {"settings_hint", LK_SCREEN_SETTINGS, 0, 0},
    {"settings_clock", LK_SCREEN_SETTINGS, 0, 1},
    {"home_refusal", LK_SCREEN_HOME, (int)LK_REASON_PACK, 0},
    {"playing_refusal", LK_SCREEN_PLAYING, (int)LK_REASON_NO_CATALOG, 0},
    {"history_refusal", LK_SCREEN_HISTORY, (int)LK_REASON_NO_QUEUE, 0},
};

#define K_STATE_COUNT (int)(sizeof(k_states) / sizeof(k_states[0]))

static uint8_t g_frame_a[F_W * F_H];

static void draw_into(const frame_state *st, uint8_t *out) {
  lk_core *c = fresh();
  if (c == 0) {
    memset(out, 0xFF, (size_t)F_W * F_H);
    return;
  }
  if (st->screen != (uint8_t)LK_SCREEN_HOME)
    lk_screen_request(c, st->screen);
  if (st->refuse > 0)
    lk_refuse(c, st->refuse);
  if (st->clear_hint != 0)
    c->hint_ticks = 0;
  lk_draw(c);
  memcpy(out, lk_frame(c), (size_t)F_W * F_H);
}

/* ── RIM BARE AT REST, FLUSH AT THE EDGE, THE APERTURE ─────────────────── */
static void check_frame_properties(void) {
  int i;
  for (i = 0; i < K_STATE_COUNT; i++) {
    const frame_state *st = &k_states[i];
    frame_props p;
    draw_into(st, g_frame_a);
    measure(g_frame_a, &p);
    printf("FRAMEPROP %-16s ground=%3d share=%5d/%5d lit=%5d "
           "lit_104_119=%4d max_r2=%5d band_max_r2=%5d edge_buckets=%2d/24 "
           "rim_lit=%3d rim_buckets=%2d/24 outside=%d\n",
           st->name, (int)p.ground, p.ground_px, p.aperture_px, p.lit,
           p.lit_104_119, p.max_lit_r2, p.band_max_r2, p.edge_buckets,
           p.rim_lit, p.rim_buckets, p.outside_nonzero);

    /* The instrument's own precondition: "lit" means "not the ground", and it
     * is only a meaningful word if there IS a ground. */
    CHECK(p.ground_px * 5 >= p.aperture_px * 2,
          "the frame has a ground covering >= 40% of the aperture, so ink is "
          "measurable against it");
    /* THE APERTURE: the visible disc is 45223 px of 57600; the rest is the
     * border gyrfalcon writes 0 (gyrfalcon_color.h). */
    CHECK(p.outside_nonzero == 0,
          "nothing is painted outside the 240 px aperture");
    CHECK(p.max_lit_r2 >= (int)(LK_RADIAL_RING_OUT * LK_RADIAL_RING_OUT),
          "the composition is flush at the display edge: the outermost lit "
          "pixel is at r >= the item ring's outer radius");
    if (st->screen == (uint8_t)LK_SCREEN_HOME) {
      /* HOME is the screen with an ITEM RING (layers.c home_ring_face) — every
       * state in k_states draws with the menu ON (the ring), so the "flush"
       * claim below is about the ring and not about the status band's arcs:
       * the ring must reach the bezel all the way round, not stop short and
       * leave a band of dead glass. A menu-OFF frame has no ring, and its outer
       * edge is the arcs — that is why the scene runner (tests/test_core.c)
       * gates this same check on menu_polar. */
      CHECK(p.edge_buckets == F_BUCKETS,
            "the item ring is flush at the display edge: its outer two pixels "
            "are lit in every one of the 24 clock buckets");
    }

    if (st->screen == (uint8_t)LK_SCREEN_PLAYING) {
      /* THE ONE NAMED EXCEPTION. PLAYING draws the panel silhouette (a 2 px
       * ring at the bezel, layers.c lk_playing_face) on every frame, rest or
       * scrub. It is a device-silhouette decision, so it is asserted by name
       * — and asserted to be PLAYING-only — rather than folded into a
       * threshold that would also let a real outline back in. */
      CHECK(p.rim_buckets == F_BUCKETS,
            "PLAYING carries its panel silhouette: the bezel annulus holds a "
            "full circle");
    } else {
      CHECK(p.rim_buckets <= F_RIM_MAX_BUCKETS,
            "the aperture edge is bare at rest: the bezel annulus carries no "
            "printed circle (<= 3/4 of the turn, which is what the status "
            "band's own arcs sweep)");
    }
  }
}

/* ── THE TAP FLASH IS TRANSIENT (both halves) ──────────────────────────── */
/* The shipped tap flash's surface: PLAYING's touched quadrant takes the
 * SELECTION token while flash_ticks lives (layers.c lk_playing_ctrl), and the
 * flash retires on its own. Both directions are measured on the SAME state,
 * so wash, rows, glyphs and the transport's own change cancel in the diff:
 * the twin differs only in flash_ticks.
 *
 * The tap is the BOTTOM wedge (clock 32768 = 6 o'clock, r 100: outside the
 * 88 px dead zone, inside the open wedges). NOT the NEXT/PREV wedges: those
 * return from wedge_tap() before the flash is armed (src/input.c:481/483),
 * which is a src/ observation recorded in this change's report, not
 * something a test may paper over. */
static void check_tap_flash(void) {
  uint8_t arena2[LK_CORE_ARENA_BYTES];
  lk_core *live = fresh();
  lk_core *twin = lk_init(arena2, sizeof(arena2), 0);
  const uint8_t *fl, *ft;
  int x, y, diff = 0, outside_quadrant = 0, i;

  if (live == 0 || twin == 0) {
    CHECK(0, "both cores init for the tap flash");
    return;
  }
  lk_text_bind_metrics(twin, &g_lfont);
  if (lk_text_bind_atlas(twin, g_latlas, LATLAS_W, LATLAS_H) == 0) {
    CHECK(0, "the twin's atlas binds");
    return;
  }
  lk_screen_request(live, (uint8_t)LK_SCREEN_PLAYING);
  lk_screen_request(twin, (uint8_t)LK_SCREEN_PLAYING);
  (void)lk_pointer_tap(live, 32768, 100);
  (void)lk_pointer_tap(twin, 32768, 100);

  CHECK(live->flash_ticks == LK_FLASH_TICKS,
        "a tap that activated something arms the activation flash");
  CHECK(live->play_touch == (uint8_t)LK_PLAYING_PLAY,
        "the tap names the wedge it landed on");
  /* The twin keeps every other field and loses only the flash. */
  twin->flash_ticks = 0u;

  lk_draw(live);
  lk_draw(twin);
  fl = lk_frame(live);
  ft = lk_frame(twin);
  for (y = 0; y < F_H; y++) {
    for (x = 0; x < F_W; x++) {
      if (fl[y * F_W + x] == ft[y * F_W + x])
        continue;
      diff++;
      /* PLAY lives in the bottom quadrant: dy > 0 is the whole claim. */
      if (y - F_CY <= 0)
        outside_quadrant++;
    }
  }
  printf("FLASH on diff=%d outside_quadrant=%d ticks_left=%d\n", diff,
         outside_quadrant, (int)live->flash_ticks);
  CHECK(diff > 0, "the flash is VISIBLE on the tick it is armed");
  CHECK(outside_quadrant == 0,
        "the flash's ink stays inside the quadrant that was touched");

  /* Half two: let it expire, and the frame must be the twin's frame exactly.
   * Both cores tick, so the clock, the hint countdown and the touch scrim
   * advance together and cannot mask a flash that never retired. */
  for (i = 0; i < (int)LK_FLASH_TICKS; i++) {
    lk_tick(live, 0, 0);
    lk_tick(twin, 0, 0);
  }
  CHECK(live->flash_ticks == 0u, "the flash expires on its own");
  lk_draw(live);
  lk_draw(twin);
  printf("FLASH off ticks_left=%d equal=%d\n", (int)live->flash_ticks,
         memcmp(lk_frame(live), lk_frame(twin), (size_t)F_W * F_H) == 0);
  CHECK(memcmp(lk_frame(live), lk_frame(twin), (size_t)F_W * F_H) == 0,
        "when the flash expires the frame is byte-identical to one that never "
        "flashed");
}

/* ── DETERMINISM: the same op sequence is the SAME FRAME ───────────────── */
static uint64_t run_sequence(lk_core *c, uint8_t *out) {
  int i;
  lk_screen_request(c, (uint8_t)LK_SCREEN_PLAYING);
  (void)lk_pointer_tap(c, 32768, 100);
  for (i = 0; i < 3; i++)
    lk_tick(c, 0, 0);
  lk_screen_request(c, (uint8_t)LK_SCREEN_BROWSE);
  (void)lk_pointer_tap(c, 8192, 70);
  lk_tick(c, 0, 0);
  lk_draw(c);
  memcpy(out, lk_frame(c), (size_t)F_W * F_H);
  return lk_frame_hash(c);
}

static void check_determinism(void) {
  uint8_t arena_b[LK_CORE_ARENA_BYTES];
  uint8_t a[F_W * F_H];
  uint8_t b[F_W * F_H];
  uint8_t rest[F_W * F_H];
  lk_core *ca = fresh();
  lk_core *cb = lk_init(arena_b, sizeof(arena_b), 0);
  uint64_t ha, hb;
  int moved = 0, i;

  if (ca == 0 || cb == 0) {
    CHECK(0, "both cores init for the determinism sequence");
    return;
  }
  lk_text_bind_metrics(cb, &g_lfont);
  if (lk_text_bind_atlas(cb, g_latlas, LATLAS_W, LATLAS_H) == 0) {
    CHECK(0, "the second atlas binds");
    return;
  }
  ha = run_sequence(ca, a);
  hb = run_sequence(cb, b);
  printf("DETERMINISM a=0x%016llx b=0x%016llx equal=%d\n",
         (unsigned long long)ha, (unsigned long long)hb,
         memcmp(a, b, sizeof(a)) == 0);
  CHECK(memcmp(a, b, sizeof(a)) == 0,
        "two independent cores run the same op sequence into the SAME frame "
        "(byte for byte, not just an equal hash)");
  CHECK(ha == hb, "and they agree on the frame hash");

  /* The sequence is not a no-op: a check that a renderer which drew nothing
   * would also pass is not a test. */
  draw_into(&k_states[0], rest);
  for (i = 0; i < F_W * F_H; i++)
    if (a[i] != rest[i])
      moved++;
  printf("DETERMINISM moved_px_vs_home=%d\n", moved);
  CHECK(moved > 0, "the sequence actually changed the frame it started from");
}

int main(int argc, char **argv) {
  uint64_t h;
  int n;
  (void)argc;
  (void)argv;

  build_face();

  /* THE TWO COARSE PINS: catastrophic drift that no property list
   * anticipates. Everything else that used to be pinned here is now a
   * property (see the header). */
  h = draw_state((uint8_t)LK_SCREEN_HOME, 0, 0);
  check_golden("home_clock", h, k_goldens[0].frame);
  h = draw_state((uint8_t)LK_SCREEN_PLAYING, (int)LK_REASON_NO_CATALOG, 0);
  check_golden("playing_refusal", h, k_goldens[1].frame);

  /* THE PROPERTIES. */
  check_frame_properties();
  check_tap_flash();
  check_determinism();

  /* The relocation at frame level, unchanged by this change: the old centre
   * line carries no transient ink on band screens, and does on the two
   * centre-kept refusals. Clock states are not box-checked (the cleared twin
   * would need a cover, and the art swap owns this box on centre screens);
   * HISTORY/PLAYLIST hint states are not box-checked either (committed rows
   * own this box there) — both are proven in test_layers.c instead. */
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
  /* The skip is ANNOUNCED, not inferred: one line per design golden above,
   * one summary here, and a self-check that the number of excused pins is the
   * number this file actually compiles in (so a wrap that stopped firing
   * cannot read as "the switch just had nothing to skip"). */
  if (lk_design_goldens_enabled())
    CHECK(g_design_skipped == (int)(sizeof(k_goldens) / sizeof(k_goldens[0])),
          "every design golden reports itself skipped when the switch is on");
  lk_design_goldens_report(g_design_skipped);
  return g_failures != 0;
}
