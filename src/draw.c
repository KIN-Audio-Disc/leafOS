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

#include "layout.h" /* the layout's chrome verbs: wash, cover, scrim,
 * and lk_screen_draw_whole — the page table's `draw` seam */
#include "leafos_sketch.h" /* lk_sketch_flush: the segment a page left open */
#include "radial.h"

/* The arena's whole claim as one compile-time fact: lk_core plus the two
 * frame buffers plus the medallion snapshot must fit LK_CORE_ARENA_BYTES,
 * or lk_init returns NULL at runtime. Adding fields to lk_core is fine;
 * outgrowing the arena is a build failure here instead of a NULL core in
 * the field. The snapshot is NOT a struct member (leafos_core.h
 * LK_MEDALLION_SMALL_BYTES): it lives in the tail past fb, addressed by
 * lk_med_small, so sizeof(lk_core) — and the headroom gate's exact-size
 * claim — does not move. */
_Static_assert(sizeof(lk_core) + (size_t)LK_COLOR_WORK_BYTES +
                       (size_t)LK_COLOR_FB_BYTES +
                       (size_t)LK_MEDALLION_SMALL_BYTES <=
                   (size_t)LK_CORE_ARENA_BYTES,
               "lk_core + work + fb + medallion snapshot must fit "
               "LK_CORE_ARENA_BYTES");
_Static_assert((size_t)LK_MEDALLION_SMALL_BYTES ==
                   (size_t)LK_MEDALLION_D * (size_t)LK_MEDALLION_D,
               "the snapshot is the full 2r square");

/* ── Cover art: the 1:1 row band and the medallion snapshot ───────────────
 *
 * 240x240 RGB222 is 57,600 B and this core's arena headroom is the medallion
 * snapshot now, so a cover can NEVER be copied into core state. lk_core holds
 * a pointer and two ints; the bytes live in memory-mapped flash on the device
 * and in wasm linear memory in the emulator, and they are blitted in place.
 *
 * `c_image` already does the 1:1 pixel work (opaque, stride-aware, one c_plot
 * per source pixel). This unit owns the binding, the row band, the snapshot
 * resample and the rotating draw site. Where the 1:1 blit SITS in the frame —
 * and which screen's row allows it — is the layout's since step 2 of the
 * SCREEN.md migration (src/screens/layout.c, lk_layout_cover). */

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
  /* The snapshot is refreshed on every accepted bind, so the rotating draw
   * below never reads the full-size source — and a host that mutates the
   * source bytes after binding sees nothing move until it rebinds (the
   * rotation test's negative control proves the sampler is snapshot-bound). */
  lk_cover_resample(c);
}

/* ── The medallion snapshot: area-average + dither at bind time ──────────
 *
 * The bound source (cover_stride bytes per RGB222 row, cover_h rows) is
 * AREA-AVERAGED (box filter, integer) down to the medallion's own 2r
 * resolution and DITHERED at that resolution with the frame writer's own
 * ordered dither. Per destination texel (u, v):
 *
 *   x0 = u * w / D, x1 = (u+1) * w / D      (floor, D = LK_MEDALLION_D)
 *   y0 = v * h / D, y1 = (v+1) * h / D
 *
 * the box [x0,x1) x [y0,y1) is averaged in EXPANDED RGB888 (each source byte
 * through lk_rgba_from222, i.e. channel * 85) with rounding half up
 * ((sum + n/2) / n), then quantised with lk_color_quant_px at the
 * DESTINATION cell (u, v) — the same Bayer matrix and the same exact-level
 * snap c_quantize_frame uses, indexed by the snapshot's own coordinates.
 *
 * So the art is averaged once at full precision and dithered once at its
 * own resolution: not point-sampled (every source texel in the box moves the
 * average) and not pre-quantised (the average runs before the single
 * quantise). Degenerate bindings draw nothing and leave the snapshot
 * untouched: a NULL core, no source, a stride that cannot address a row, a
 * non-positive row count, or a source narrower/taller than nothing — the
 * guards mirror lk_cover_bind's, because this runs on its behalf. A zero
 * row count is a legal empty cover here (bind accepts h == 0): it simply
 * writes no texels. Integer-only, no allocation; the only state is the
 * snapshot itself (per-core arena tail, outside the save blob). */
void lk_cover_resample(lk_core *c) {
  uint8_t *dst;
  int64_t w, h;
  int u, v;
  if (c == 0 || c->cover_src == 0)
    return;
  if (c->cover_stride < LK_COLOR_W || c->cover_h < 0)
    return;
  dst = lk_med_small(c);
  if (dst == 0)
    return;
  w = (int64_t)c->cover_stride;
  h = (int64_t)c->cover_h;
  for (v = 0; v < LK_MEDALLION_D; v++) {
    const int64_t y0 = (int64_t)v * h / (int64_t)LK_MEDALLION_D;
    const int64_t y1 = (int64_t)(v + 1) * h / (int64_t)LK_MEDALLION_D;
    for (u = 0; u < LK_MEDALLION_D; u++) {
      const int64_t x0 = (int64_t)u * w / (int64_t)LK_MEDALLION_D;
      const int64_t x1 = (int64_t)(u + 1) * w / (int64_t)LK_MEDALLION_D;
      int64_t sr = 0, sg = 0, sb = 0;
      int64_t n = 0;
      int64_t y, x;
      uint32_t qr, qg, qb;
      int dither = (c->reg.tokens.dither != 0) ? 1 : 0;
      for (y = y0; y < y1; y++) {
        const uint8_t *row = c->cover_src + (size_t)y * (size_t)c->cover_stride;
        for (x = x0; x < x1; x++) {
          const uint8_t s = row[(size_t)x];
          sr += (int64_t)(((uint32_t)(s >> 4) & 3u) * 85u);
          sg += (int64_t)(((uint32_t)(s >> 2) & 3u) * 85u);
          sb += (int64_t)(((uint32_t)s & 3u) * 85u);
          n += 1;
        }
      }
      if (n <= 0)
        continue;
      qr = (uint32_t)((sr + n / 2) / n);
      qg = (uint32_t)((sg + n / 2) / n);
      qb = (uint32_t)((sb + n / 2) / n);
      dst[(size_t)v * (size_t)LK_MEDALLION_D + (size_t)u] =
          lk_color_quant_px(qr, qg, qb, u, v, dither);
    }
  }
}

/* ── The hub cover: the WHOLE cover, scaled into the hub circle ───────────
 *
 * OWNER DIRECTIVES: 2026-10-31 made the bound cover own HOME's hub instead of
 * a near-black disc; the 2026-10-31 follow-up ("the center screen right now
 * contains just a non-scaled version of the image even though the dead-zone
 * inside circle isn't the same size as the whole display") makes the hub show
 * the WHOLE image. The dead zone is 92 px wide and the display is 240, so a
 * 1:1 centre crop was a ~2.6x zoom onto the middle of the art. This is the
 * ONE draw site for the scaled hub; no screen keeps a 1:1 full-display cover
 * (`k_screen_cover` — src/screens/layout.c since step 2 of the SCREEN.md
 * migration — is all zeroes: BROWSE is a grid now and PLAYING
 * carries only its 64 px centre medallion, scaled through this same verb).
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
 * RNG, no libm, no rounding-mode dependence). PLAYING's centre medallion
 * reuses this verb at r = LK_PLAYING_COVER_R (32) — same mapping, same clip,
 * same dither — never a second sampler.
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
 * hub's own lattice rows, 2r+1 for a hub fully on the panel (65 at
 * LK_PLAYING_COVER_R). A NULL core, no binding, a binding whose stride cannot
 * address a row, a non-positive row count, or r <= 0 draws nothing, reads
 * nothing and marks no line dirty. Integer-only, no allocation, no state
 * outside lk_core. */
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

/* ── The medallion: one radius, one clip, one rotation ───────────────────
 *
 * LK_MEDALLION_R (leafos_core.h) is the only centre radius: the ring's inner
 * edge, the PLAYING hit-test boundary and the art circle are all this value.
 * Everything painted inside it goes through lk_medallion_inside — the one
 * circle predicate — so the clip is a single fact, not three agreeing
 * circles. Integer-only, no allocation, no state outside lk_core; the
 * rotation is the tick counter, never a clock. */

int32_t lk_medallion_angle(const lk_core *c) {
  uint32_t secs;
  if (c == 0)
    return 0;
  /* Whole seconds since boot, one LK_MEDALLION_STEP_BAM step each: the step
   * advances exactly every 60 ticks. Mod 64 keeps the product inside int32
   * (a full turn in 64 s, then it wraps — rotation, not accumulation). */
  secs = (c->tick / 60u) % 64u;
  return (int32_t)(secs * (uint32_t)LK_MEDALLION_STEP_BAM);
}

int lk_medallion_inside(int dx, int dy) {
  /* THE clip (leafos_core.h): the destination lattice rule, the same <= the
   * band predicates and c_disc use. */
  return dx * dx + dy * dy <= LK_MEDALLION_R * LK_MEDALLION_R;
}

void lk_medallion_rect(lk_core *c, int x, int y, int w, int h, lk_rgba px) {
  int yy, xx;
  if (c == 0 || w <= 0 || h <= 0)
    return;
  /* Freeform clipped surface: the rect is walked, but only medallion pixels
   * reach c_point — everything outside radius 88 is never painted, never
   * dirtied, never counted. c_point still owns clip, aperture and cost. */
  for (yy = y; yy < y + h; yy++) {
    for (xx = x; xx < x + w; xx++) {
      if (!lk_medallion_inside(xx - LK_RADIAL_CX, yy - LK_RADIAL_CY))
        continue;
      c_point(&c->cc, xx, yy, px);
    }
  }
}

int lk_cover_blit_medallion(lk_core *c, int cx, int cy, int r) {
  if (c == 0 || c->cover_src == 0)
    return 0;
  if (c->cover_stride < LK_COLOR_W || c->cover_h <= 0 || r <= 0)
    return 0;
  /* The rotation itself is ONE walk (radial.c lk_radial_blit_medallion), the
   * same one the mounted pack's medallion takes (pack.c
   * lk_pack_draw_medallion). This verb owns only the cover's readiness: the
   * binding, its stride and its height are the cover path's facts. */
  return lk_radial_blit_medallion(c, lk_med_small(c), cx, cy, r);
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
  if (c == 0)
    return;

  /* Per-frame counters: the cost report describes THIS tick, so the
   * stats never accumulate across ticks (the buffers keep their
   * bytes — only the dirty mask and counters reset). */
  c_dirty_reset(&c->cc);

  /* ── THE FRAME'S ORDER, AND THE ONLY COPY OF IT ──────────────────────────
   *
   * The chrome avoids being scattered by being five verbs in src/screens/
   * layout.c, but the ORDER stays here because the page hooks run BETWEEN
   * them and the order is what an interaction rides on: the wash and the
   * cover are underneath the page's face, the scrim lands ON the face and
   * UNDER the controls (INTERACTION.md §4c: a touch dims what it is about to
   * change, never the labels that name it), and the bezel and status band are
   * the last things painted because status outranks content.
   *
   * Read this list top to bottom and you have read the frame. Nothing here
   * draws a pixel itself — docs/SCREEN.md names this function the authority
   * for the order, and screens/layout.c the authority for each piece.
   *
   * TWO ARMS, AND THEY ARE THE SAME DECISION. A page row that names `draw`
   * (docs/SCREEN.md, 'the interface, one struct'; today HOME alone) draws its
   * WHOLE picture in one function — it calls the layout's chrome verbs itself,
   * in the order its picture needs, through the sketch verbs
   * (include/leafos/leafos_sketch.h) — and this function runs that ONE hook
   * and then closes the sketch's segment, so a page cannot leave ops
   * unexecuted. The `else` arm is the five legacy passes, BYTE FOR BYTE what
   * this function did before the `draw` hook existed: no op is emitted, no
   * segment is opened and no flush runs on a screen without a `draw`, so
   * every non-HOME frame's op count, cost report and pixels are unchanged.
   * That is the confinement this change is gated on, and it is structural
   * rather than promised: the five passes are not reachable from a row that
   * has `draw`, and a row without it cannot reach the sketch.
   *
   * THE CALL IS A SEAM, NOT AN INDIRECTION. `lk_screen_draw_whole` is in
   * src/layers.c because THAT is where the table's facts are read (the table
   * itself is src/screens/table.h); this function asks it "run this page's whole
   * frame" and gets 1 (it ran), or 0 (this row has no `draw`, so draw the five
   * passes). The branch, the order and the flush stay here — the layout's
   * ORDER is still this function's, which is what docs/SCREEN.md names it the
   * authority for. */
  if (lk_screen_draw_whole(c) != 0) {
    /* The page may have flushed mid-picture on purpose (HOME flushes the ring
     * before the medallion, because the scrim composites OVER the face); this
     * closes a segment the page left open, and is a no-op when it did not —
     * src/sketch.c closes a segment with no content ops without executing
     * it. */
    (void)lk_sketch_flush(c);
  } else {
    lk_layout_wash(c);   /* 1/5  backdrop, one flat BASE rect */
    lk_layout_cover(c);  /* 2/5  1:1 art, if the screen's row allows it */
    lk_layer_gfx(c);     /*      the page's face, below the scrim */
    lk_layer_menu(c);    /*      the page's menu face, below the scrim */
    lk_layout_scrim(c);  /* 3/5  the touch scrim: face under, controls over */
    lk_layer_ctrl(c);    /*      the page's controls, above the scrim */
    lk_layer_text(c);    /*      the page's text row, above the scrim */
    lk_layer_ind(c);     /* 4/5+5/5  bezel and status band (screens/layout.c) */
  }
  c_quantize_frame(&c->cc, c->reg.tokens.dither != 0 ? 1 : 0);
}
