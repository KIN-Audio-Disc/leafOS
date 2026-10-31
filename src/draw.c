/* draw.c — the frame writer (LEAFOS S2).
 *
 * The core calls Gyrfalcon directly (LEAFOS §2): one colour canvas, primary.
 * Order: backdrop wash into work, cover art (when bound and on an art
 * screen), then the four layers source-over, then the single frame writer
 * c_quantize_frame (Bayer dither; exact levels still snap). Alpha never
 * survives quantise — it is resolved in work by construction (KIN_SPEC §8).
 *
 * Cover art (P1.2) lives here because this TU is the frame writer: the
 * binding, the row-range policy and the one draw site are all one
 * contract — "which bytes reach the panel, and in what order". The pixel
 * work is gyrfalcon's `c_image`; nothing here reimplements it.
 *
 * The 128x128 1-bpp mono debug frame that used to be drawn here is GONE with
 * gyrfalcon's 1-bit rasteriser (kin-engines CHANGELOG, "gyrfalcon: colour-only
 * merge — the 1-bit rasteriser is retired"): gfx_init/gfx_clear/gfx_ring/
 * gfx_text/gfx_line/gfx_dirty_reset/gfx_stats_get and the lk_canvas/lk_paint
 * vocabulary have no counterpart in the current renderer. Its verbs were
 * PORTED upstream (c_line, c_rect_outline, c_ring, c_arc, c_point/c_get), not
 * lost, so a state mirror can be redrawn on the colour canvas if the owner
 * wants one back; re-adding it as a second 2 KB framebuffer would resurrect
 * the tier the renderer just deleted. */
#include "leafos_core.h"

/* The arena's whole claim as one compile-time fact: lk_core plus the two
 * frame buffers must fit LK_CORE_ARENA_BYTES, or lk_init returns NULL at
 * runtime. Adding fields to lk_core is fine; outgrowing the arena is a build
 * failure here instead of a NULL core in the field. */
_Static_assert(sizeof(lk_core) + (size_t)LK_COLOR_WORK_BYTES +
                       (size_t)LK_COLOR_FB_BYTES <=
                   (size_t)LK_CORE_ARENA_BYTES,
               "lk_core + work + fb must fit LK_CORE_ARENA_BYTES");

/* ── Cover art (P1.2) ────────────────────────────────────────────────────
 *
 * 240x240 RGB222 is 57,600 B and this core's arena headroom is ~13 KiB, so a
 * cover can NEVER be copied into core state. lk_core holds a pointer and two
 * ints; the bytes live in memory-mapped flash on the device and in wasm
 * linear memory in the emulator, and they are blitted in place.
 *
 * `c_image` already does the pixel work (opaque, stride-aware, one c_plot per
 * source pixel). This unit owns only the binding, the row band and the draw
 * site. */

/* Which screens carry the FULL-frame cover art. The registry's screen rows
 * (registry.c, lk_screen_desc) express a name, a layer window and an entry
 * transition — they do NOT carry "this screen shows art" today, so that
 * capability is a committed data row here and the draw site reads the row
 * rather than hardcoding `screen == LK_SCREEN_NOWPLAY`. HOME is the pie menu
 * and does NOT blit the whole cover: since the 2026-10-31 directives its hub
 * is the whole cover SCALED into the hub circle (`lk_cover_blit_hub`, called
 * from radial.c band_hub), which is a hub-band draw and not this row — so on
 * HOME the art is never 1:1. LIBRARY browses the crate and NOWPLAY shows the
 * playing cover 1:1. If the registry grows the flag, this row is what it
 * replaces. */
static const uint8_t k_screen_cover[3] = {0u, 1u, 1u}; /* home, library, nowplay */

static int screen_shows_cover(uint8_t id) {
  return (size_t)id < sizeof(k_screen_cover) && k_screen_cover[id] != 0u;
}

void lk_cover_clear(lk_core *c) {
  if (c == 0)
    return;
  c->cover_src = 0;
  c->cover_stride = 0;
  c->cover_h = 0;
}

void lk_cover_bind(lk_core *c, const uint8_t *src, int stride, int h) {
  if (c == 0)
    return;
  if (src == 0) {
    /* NULL unbinds — the documented way to stop drawing a cover. */
    lk_cover_clear(c);
    return;
  }
  /* A stride narrower than one 240-pixel row cannot address it (c_image
   * rejects src_stride < w for the same reason); a negative row count is not
   * a cover. Both leave any existing binding untouched: a rejection must not
   * bind, and it must not silently unbind either. */
  if (stride < LK_COLOR_W)
    return;
  if (h < 0)
    return;
  c->cover_src = src;
  c->cover_stride = stride;
  c->cover_h = h;
}

/* ── The hub cover: the WHOLE cover, scaled into the hub circle ───────────
 *
 * OWNER DIRECTIVES: 2026-10-31 made the bound cover own HOME's hub instead of
 * a near-black disc; the 2026-10-31 follow-up ("the center screen right now
 * contains just a non-scaled version of the image even though the dead-zone
 * inside circle isn't the same size as the whole display") makes the hub show
 * the WHOLE image. The dead zone is 92 px wide and the display is 240, so a
 * 1:1 centre crop was a ~2.6x zoom onto the middle of the art. This is the
 * ONE draw site for the scaled hub; LIBRARY / NOW PLAY keep the 1:1
 * full-display cover (`lk_cover_blit_rows`, `k_screen_cover`).
 *
 * THE MAPPING IS EXACT, INTEGER AND EDGE TO EDGE (nearest neighbour):
 *
 *   d  = 2r + 1                     destination square: [-r, +r] x [-r, +r]
 *   u  = dx + r                     destination column inside that square
 *   v  = dy + r                     destination row    inside that square
 *   sx = u * (cover_w - 1) / (d - 1)          floor, cover_w = LK_COLOR_W
 *   sy = v * (cover_h - 1) / (d - 1)          floor
 *
 * so u == 0 reads the cover's FIRST column and u == d-1 its LAST one (same for
 * rows): the entire source square is reachable inside the hub, which is the
 * property a crop lacks. No destination pixel can address outside
 * [0, cover_w-1] x [0, cover_h-1] — the numerator is bounded by
 * u,v <= d-1 by construction and (d-1) = 2r >= 2 for r >= 1 (r <= 0 is a
 * refusal below), so the quotient is <= cover_w-1 / cover_h-1 with no clamp
 * and no rounding to argue about. At r = 46 the 240-wide cover is sampled
 * every ~2.6 px for 93 destination pixels: a nearest sample, never a blend, so
 * the same state paints the same bytes on every build (no float, no heap, no
 * RNG, no libm, no rounding-mode dependence).
 *
 * The CIRCLE is the clip: only destination pixels with dx^2 + dy^2 <= r^2 are
 * painted, so the hub stays round and the ring's inner lattice pixel
 * (radial.c's `in_item_band`, r^2 > 46^2) is never touched. Each pixel goes
 * through gyrfalcon's `c_point` — the same `c_plot` path the 1:1 blit used
 * through `c_image`: clip stack, round aperture, dirty-line mask and gfx_ops
 * counter are gyrfalcon's, never a second rasteriser here, and one paint per
 * pixel is the same pixel count the crop had.
 *
 * Returns the number of destination ROWS that painted at least one pixel: the
 * hub's own lattice rows, 2r+1 for a hub fully on the panel. A NULL core, no
 * binding, a binding whose stride cannot address a row, a non-positive row
 * count, or r <= 0 draws nothing, reads nothing and marks no line dirty.
 * Integer-only, no allocation, no state outside lk_core. */
int lk_cover_blit_hub(lk_core *c, int cx, int cy, int r) {
  const int sw = LK_COLOR_W;
  const int64_t den = 2 * (int64_t)r; /* d - 1: the square's index span */
  const int64_t rr = (int64_t)r * (int64_t)r;
  int64_t dy0, dy1, dy;
  int rows = 0;

  if (c == 0 || c->cover_src == 0)
    return 0;
  if (c->cover_stride < LK_COLOR_W || c->cover_h <= 0 || r <= 0)
    return 0;

  /* Walk the destination square CLIPPED to the panel, in int64: a hub that is
   * larger than the panel (or hangs off it) still paints only panel pixels,
   * and no bound here can overflow. A hub entirely off the panel walks
   * nothing and paints nothing. */
  dy0 = (int64_t)(-r) > -(int64_t)cy ? (int64_t)(-r) : -(int64_t)cy;
  dy1 = (int64_t)r < (int64_t)(LK_COLOR_H - 1 - cy)
            ? (int64_t)r
            : (int64_t)(LK_COLOR_H - 1 - cy);
  for (dy = dy0; dy <= dy1; dy++) {
    const int y = cy + (int)dy;
    const int64_t sy = (dy + (int64_t)r) * (int64_t)(c->cover_h - 1) / den;
    const uint8_t *row;
    int64_t dx0, dx1, dx;
    int painted = 0;

    row = c->cover_src + (size_t)sy * (size_t)c->cover_stride;
    dx0 = (int64_t)(-r) > -(int64_t)cx ? (int64_t)(-r) : -(int64_t)cx;
    dx1 = (int64_t)r < (int64_t)(LK_COLOR_W - 1 - cx)
              ? (int64_t)r
              : (int64_t)(LK_COLOR_W - 1 - cx);
    for (dx = dx0; dx <= dx1; dx++) {
      const int64_t sx =
          (dx + (int64_t)r) * (int64_t)(sw - 1) / den;
      /* The circle: THIS is the hub's clip, in the destination's own
       * coordinates, so the band's radius and the cover's rim agree to the
       * pixel (radial.c defines the band the same way). */
      if (dx * dx + dy * dy > rr)
        continue;
      c_point(&c->cc, cx + (int)dx, y,
              lk_rgba_from222(row[(size_t)sx], (uint8_t)255u));
      painted += 1;
    }
    if (painted > 0)
      rows += 1;
  }
  return rows;
}

int lk_cover_blit_rows(lk_core *c, int x, int y, int y0, int y1) {
  const uint8_t *src;
  int64_t r0, r1, d0, d1;
  size_t row0;
  int rows;

  if (c == 0 || c->cover_src == 0)
    return 0;
  /* An out-of-band binding (only reachable by writing the struct fields
   * directly, not through lk_cover_bind) draws nothing rather than trusting
   * a stride that cannot address a row. */
  if (c->cover_stride < LK_COLOR_W || c->cover_h <= 0)
    return 0;
  /* The origin must be ON the panel. A negative origin is a degenerate
   * placement the contract rejects instead of silently clipping against the
   * panel edge: partial visibility is expressed exactly by the row band (pick
   * y0/y1), which is the mechanism that guarantees the lines nobody sees are
   * neither read nor dirtied. */
  if (x < 0 || y < 0)
    return 0;

  /* Source rows: the request, intersected with the bound row count. A
   * negative y0 would seek before the buffer, so the band starts at row 0;
   * a y1 past the cover is clipped (a taller source is legal). */
  r0 = y0 < 0 ? 0 : (int64_t)y0;
  r1 = y1 < 0 ? 0 : (int64_t)y1;
  if (r1 > (int64_t)c->cover_h)
    r1 = (int64_t)c->cover_h;

  /* Destination rows: source row r lands on panel row y + (r - y0). Keep
   * only the rows that land inside [0, LK_COLOR_H) — this is exactly where a
   * partially visible cover stops dirtying lines nobody sees. 64-bit so an
   * absurd origin cannot overflow the sum (and cannot wrap into range). */
  d0 = (int64_t)y + (r0 - (int64_t)y0);
  d1 = (int64_t)y + (r1 - (int64_t)y0);
  if (d0 < 0) {
    r0 -= d0;
    d0 = 0;
  }
  if (d1 > (int64_t)LK_COLOR_H) {
    r1 -= d1 - (int64_t)LK_COLOR_H;
    d1 = (int64_t)LK_COLOR_H;
  }
  if (r0 >= r1 || d0 >= d1)
    return 0;

  /* Horizontal: the cover is one full panel row wide. An origin that starts
   * past the right edge draws nothing (an origin inside the panel may still
   * run off the right edge — c_image clips that like any other draw). */
  if (x >= LK_COLOR_W)
    return 0;

  /* Seek with pointer arithmetic: no copy, no scan of the rows before r0. */
  row0 = (size_t)r0;
  if (row0 > (size_t)-1 / (size_t)c->cover_stride)
    return 0; /* the row offset is not representable in size_t: cannot address */
  src = c->cover_src + row0 * (size_t)c->cover_stride;

  rows = (int)(r1 - r0);
  /* d0 is inside [0, 240) by the intersection above, so the cast is exact. */
  c_image(&c->cc, x, (int)d0, LK_COLOR_W, rows, src, c->cover_stride);
  return rows;
}

void lk_draw(lk_core *c) {
  lk_rgba bgwash;
  if (c == 0)
    return;

  /* Per-frame counters: the cost report describes THIS tick, so the
   * stats never accumulate across ticks (the buffers keep their
   * bytes — only the dirty mask and counters reset). */
  c_dirty_reset(&c->cc);

  /* Backdrop wash, then layers, then quantise. SOLID, by directive
   * (2026-10-31, LEAFOS no gradient): the device frame is one flat BASE
   * colour (LK_TOKEN_BASE — the Look's `base` role, slot 1). The old
   * `lk_cpaint_gradient(bgwash, {24,32,72,255}, 1)` put a
   * second, unthemeable colour system under every screen; a gradient is not a
   * palette entry a 64-colour panel can express, so it is gone rather than
   * retuned. Nothing else in this frame is decorative paint. */
  bgwash.r = c->reg.tokens.bg_r;
  bgwash.g = c->reg.tokens.bg_g;
  bgwash.b = c->reg.tokens.bg_b;
  bgwash.a = 255;
  c_rect(&c->cc, 0, 0, 240, 240, lk_cpaint_solid(bgwash));
  /* Cover art between the wash and the layer draws, so text / menu /
   * indicator overlays composite on top of it. The whole panel is the box
   * until the hand-programmed UI lands (the cover is the 240x240 face). With
   * nothing bound — or on a screen whose data row says it shows no cover —
   * this performs NO canvas operation at all (the early-out is inside
   * lk_cover_blit_rows), so every unbound frame is byte-identical to one
   * from before cover art existed. */
  if (c->cover_src != 0 && screen_shows_cover(c->screen))
    (void)lk_cover_blit_rows(c, 0, 0, 0, c->cover_h);
  lk_layer_gfx(c);
  lk_layer_text(c);
  lk_layer_menu(c);
  lk_layer_ind(c);
  c_quantize_frame(&c->cc, c->reg.tokens.dither != 0 ? 1 : 0);
}
