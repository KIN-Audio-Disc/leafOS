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
 * and does NOT blit the whole cover: since the 2026-10-31 directive its hub is
 * a circular 1:1 crop of the same bytes (`lk_cover_blit_hub`, called from
 * radial.c band_hub), which is a hub-band draw and not this row. LIBRARY
 * browses the crate and NOWPLAY shows the playing cover. If the registry grows
 * the flag, this row is what it replaces. */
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

/* ── The hub crop: a CIRCULAR 1:1 window onto the bound cover ─────────────
 *
 * OWNER DIRECTIVE (2026-10-31): on HOME the pie's hub is a circular centre
 * crop of the cover, not a near-black disc. This is the ONE draw site for
 * that crop and it is deliberately NOT a resampler: destination pixel (x, y)
 * IS source pixel (x - cx + cover_w/2, y - cy + cover_h/2), so a 240-wide
 * cover blitted at the origin is byte-identical through the hub and there is
 * no second interpretation of the art anywhere in the tree.
 *
 * The circle is the clip. Each destination row's horizontal span is the exact
 * chord `half = floor(sqrt(r^2 - dy^2))` (integer binary search, no libm, no
 * float), so the crop is bounded by the hub RADIUS and not by a bounding box;
 * `c_image` then does the pixel work for that span at h = 1 and the panel clip
 * / round-aperture / dirty-line / counter behaviour is gyrfalcon's, never a
 * second rasteriser here.
 *
 * Returns the number of rows handed to the blit (0 = nothing drawn): a NULL
 * core, no binding, a binding whose stride cannot address a row, an
 * out-of-band row count, or r <= 0 draws nothing, reads nothing and marks no
 * line dirty. Rows of the destination outside the panel and rows of the
 * source outside the cover are skipped (a tall or short source is legal). */
static int hub_half_span(int dy, int r) {
  /* Largest h >= 0 with h*h + dy*dy <= r*r. Binary search over [0, r]: the
   * predicate is monotone in h and r <= 240, so this is 8 iterations. */
  const int64_t r2 = (int64_t)r * (int64_t)r - (int64_t)dy * (int64_t)dy;
  int lo = 0;
  int hi = r;
  while (lo < hi) {
    const int mid = (lo + hi + 1) >> 1;
    if ((int64_t)mid * (int64_t)mid <= r2)
      lo = mid;
    else
      hi = mid - 1;
  }
  return lo;
}

int lk_cover_blit_hub(lk_core *c, int cx, int cy, int r) {
  int dy, rows = 0;
  int scx, scy;

  if (c == 0 || c->cover_src == 0)
    return 0;
  if (c->cover_stride < LK_COLOR_W || c->cover_h <= 0 || r <= 0)
    return 0;

  /* The crop's centre is the cover's own centre: a 240-wide cover centred on
   * the hub is the identity, which is what makes "1:1, no scaling" checkable
   * (the gate reads the same source bytes back out of the work buffer). */
  scx = LK_COLOR_W / 2;
  scy = c->cover_h / 2;

  for (dy = -r; dy <= r; dy++) {
    const int y = cy + dy;
    const int sy = scy + dy;
    const uint8_t *row;
    int half, x0, sx0, w;
    if (y < 0 || y >= LK_COLOR_H)
      continue; /* off the panel: never read, never dirty */
    if (sy < 0 || sy >= c->cover_h)
      continue; /* off the cover (a source shorter than the hub) */
    half = hub_half_span(dy, r);
    x0 = cx - half;
    sx0 = scx - half;
    w = half * 2 + 1;
    /* Clip the span against the panel's left edge... */
    if (x0 < 0) {
      sx0 -= x0;
      w += x0;
      x0 = 0;
    }
    /* ...its right edge... */
    if (x0 + w > LK_COLOR_W)
      w = LK_COLOR_W - x0;
    /* ...and the SOURCE's own row (the crop is 1:1, so this only bites when
     * the hub hangs off a cover narrower than the panel — unreachable through
     * lk_cover_bind, which requires stride >= LK_COLOR_W, but the function is
     * total). */
    if (sx0 < 0) {
      w += sx0;
      x0 -= sx0;
      sx0 = 0;
    }
    if (sx0 + w > LK_COLOR_W)
      w = LK_COLOR_W - sx0;
    if (w <= 0)
      continue;
    row = c->cover_src + (size_t)sy * (size_t)c->cover_stride;
    c_image(&c->cc, x0, y, w, 1, row + sx0, c->cover_stride);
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
   * (2026-10-31, LEAFOS no gradient): the device frame is one flat background
   * token. The old `lk_cpaint_gradient(bgwash, {24,32,72,255}, 1)` put a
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
