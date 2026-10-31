/* leafos_core.h — the only public surface of leafos-core (LEAFOS §2).
 *
 * No platform headers, no host types. Freestanding, integer-only (D2),
 * allocation-free after init (D3), deterministic (D5): identical
 * (registry, input log, tick count) gives a byte-identical framebuffer
 * on every host. Wall-clock readout is a host job (D1); the core keeps
 * only the tick index.
 *
 * Layout: the caller hands lk_init one arena; the core struct plus the
 * colour working buffer (240x240x3) and the RGB222 frame (240x240) are all
 * carved from it. lk_init returns NULL when the arena is short.
 */
#ifndef LEAFOS_CORE_H
#define LEAFOS_CORE_H

#include <stddef.h>
#include <stdint.h>

#include "leafos_core_events.h"
#include "leafos_core_registry.h"
#include "lk_text_metrics.h"
#include "gyrfalcon.h"
#include "gyrfalcon_color.h"

/* Fixed logical tick rate per build (D6). The panel refresh rate is a
 * profile property and may be lower — never a simulation input. */
#define LK_TICK_HZ 60
/* Bounded per-tick event drain: more than this many events in one tick
 * sets the sticky overflow flag and the remainder is dropped. */
#define LK_EV_MAX 16
/* Steps per selection detent: 96 host steps per turn, 8 detents. */
#define LK_STEPS_PER_DETENT 12
/* Host wheel grid: 96 steps per full turn (both sim and IQS7222C maps). */
#define LK_WHEEL_RANGE 96

/* Largest absolute slider position the EVENT path can carry: lk_wasm_event
 * saturates its a/b/c fields to int16 (src/wasm_bridge.c), so a position
 * arriving as LK_EV_WHEEL_POS tops out at INT16_MAX. That is a wire limit,
 * not a model limit — nautilus's NT_WHEEL_MAX_PERIOD is 21845 and the
 * IQS7222A's maximum Slider Resolution is 255*16 = 4080, so no real sensor
 * configuration reaches it. A host with a wider range must use
 * lk_wasm_wheel_pos (int32), which has no such ceiling. */
#define LK_WHEEL_POS_MAX 32767

/* Opaque word count for the nautilus wheel context (nt_wheel_t is 68 bytes
 * = 17 int32 on the tested ABIs; src/wheel.c static-asserts size AND
 * alignment, so a nautilus change that outgrows this fails the build rather
 * than truncating silently). The context is stored as words because this
 * header must stay compilable WITHOUT the nautilus include path —
 * tests/leafos-wasm-parity.test.mjs syntax-checks a TU that includes it with
 * only the gfx include dir. */
#define LK_WHEEL_CTX_WORDS 17

/* The HOME pie menu (the polar OS, docs/RADIAL_OS.md). The home ring is
 * the product's landing screen: PLAY/PAUSE, LIBRARY and NOW PLAY live on
 * three 120-degree sectors. The sectors are FIXED in panel space; the wheel
 * moves the selection highlight, not the picture (docs/INTERACTION.md §2).
 *
 * The MODEL is nautilus's: nautilus/nt_polar_i.h (BAM16 angles, Q16 damp,
 * snap-exact settle, invisible seam) owns the wrap, the nearest-item
 * tie-break, the damp and the snap. This core owns only the PRODUCT
 * numbers below — the item count, the finger-recency window — plus the
 * tick that calls the model and the layer that draws it. */
#define LK_POLAR_ITEMS 3       /* one HOME set: play, library, now play */
#define LK_POLAR_HOLD_TICKS 6u /* finger-recency window: 100 ms at 60 Hz */

/* Opaque word count for the nautilus polar context (nt_polar_i_t is 8 int32
 * = 32 bytes on the tested ABIs; src/radial.c static-asserts size AND
 * alignment, so a nautilus change that outgrows this fails the build rather
 * than truncating silently). Stored as words for the same reason as
 * LK_WHEEL_CTX_WORDS: this header must stay compilable WITHOUT the nautilus
 * include path — tests/leafos-wasm-parity.test.mjs syntax-checks a TU that
 * includes it with only the gfx include dir. */
#define LK_POLAR_CTX_WORDS 8

/* ── Text drop shadow (v1: the single-tap distance-field shadow) ───────────
 *
 * Sepia has NO runtime: the MSDF atlas is baked by sepia/tools/fontbake and
 * the only consumer is the sampler (src/text_raster.c, `draw_run`). A drop
 * shadow is therefore a SECOND SAMPLE in that one sampler — never a CSS
 * filter, never a blurred copy of the bitmap, never a second renderer.
 *
 * WHY ONE TAP IS ENOUGH. A shadow pixel needs only its own distance sample,
 * so the shadow pass adds **0 B of state** and one sample per shadow pixel:
 *
 *   offset   the shadow pen is the glyph pen shifted by `distance_q8` along
 *            `angle_bam16`, rotated with the same `lk_bam_sincos` authority
 *            the run's own rotation uses (0 = +x, 16384 = +y, y down).
 *            PANEL space, not run space: a shadow is a light source, and a
 *            light does not rotate with the line it falls on.
 *   grow     added to the distance THRESHOLD before the ramp (`bias_px`), so
 *            the shadow's outline spreads (positive) or shrinks (negative).
 *            It moves no glyph geometry — it lifts coverage along the ramp,
 *            exactly as the optical-weight bias does.
 *   blur     widens the distance-to-coverage ramp: the ramp is DIVIDED by
 *            (1 + blur_q8/256), so a 0 blur is the field's own 1 px edge and
 *            2 px of blur spreads the same edge over 3 px. One divide per
 *            RUN, not per pixel.
 *   opacity  scales the paint's alpha: a = (token_a * opacity + 127) / 255.
 *   colour   a system-colour SLOT (LK_TOKEN_TEXT / LK_TOKEN_BASE /
 *            LK_TOKEN_SELECTION), the same token row the glyph colour
 *            indexes. There is no second palette: the Look page can
 *            already make any of the three any colour, so arbitrary RGB is
 *            reachable from the theme and does not belong in this struct.
 *
 * WHAT IS DELIBERATELY NOT HERE (the v2 fork, stated rather than implied):
 * arbitrary RGB beyond the token row, blend modes, inner shadows, knockout
 * and slice-shaped (per-glyph/per-shape) shadows. Each of those needs either
 * a second colour source or a second pass over the field; none of them is a
 * parameter of this one-tap contract, and shipping them as "shadow" would be
 * a different feature wearing its name.
 *
 * INTEGER ONLY (AGENTS.md §2): no float, no heap, no RNG, no libm. Every
 * field is an integer in the core's own units and every conversion is a
 * 64-bit multiply plus one truncating divide.
 *
 * SHADOW OFF IS BYTE-IDENTICAL BY CONSTRUCTION. `enable == 0` (and
 * `opacity == 0`, a shadow that paints nothing) skips the pass entirely, so
 * the frame is the frame the glyphs alone produce — the committed text and
 * polar goldens cannot move because of a field nobody set. `LK_TEXT_SHADOW_NONE`
 * is that value, and an all-zero struct IS it (so `{0}` is the off state).
 */
#define LK_TEXT_SHADOW_OPACITY_MAX 255u
typedef struct {
  uint8_t enable;      /* 0 = no shadow pass at all (byte-identical draw) */
  uint8_t colour;      /* LK_TOKEN_TEXT/BASE/SELECTION; else nothing */
  uint8_t opacity;     /* paint alpha scale, 0..255 (0 = no pass) */
  uint8_t reserved;    /* pinned 0: room for a v2 field without a move */
  uint16_t angle_bam16; /* offset direction, BAM16, PANEL space */
  int16_t distance_q8;  /* offset length, Q8 pixels (signed) */
  uint16_t blur_q8;     /* extra ramp width, Q8 pixels (0 = the field's) */
  int16_t grow_q8;      /* distance-threshold bias, Q8 pixels (signed) */
} lk_text_shadow_t;

/* The off/none value, spelled so a caller can write it as a constant. */
#define LK_TEXT_SHADOW_NONE                                                    \
  { 0u, 0u, 0u, 0u, 0u, 0, 0u, 0 }

/* The radial home context (src/radial.h owns the renderer and its verbs).
 * It is caller-owned state, held BY VALUE in lk_core so the core has exactly
 * one writer and no file-scope mutable state. The fields are the renderer's
 * own `lk_radial_t`, moved here because lk_core embeds it and this header
 * cannot include src/radial.h (which includes this header). */
typedef struct {
  int32_t polar[LK_POLAR_CTX_WORDS]; /* nt_polar_i_t overlay */
  const char *const *labels;         /* caller-owned strings, never copies */
  int nlabels;
  int16_t em_px;
  uint8_t label_mode;
  uint8_t armed;      /* 0 = every renderer entry point draws nothing */
  int16_t index_glyph; /* -1 = labels; >= 0 = index mode on item i */
  /* The sector labels' drop shadow (src/radial.c: lk_radial_shadow). It is
   * OFF by default — an all-zero record — so every committed polar golden is
   * byte-identical until a host arms one. 12 B, and it is a render parameter,
   * not layout state: the 14 B glyph run is untouched. */
  lk_text_shadow_t shadow;
} lk_radial_t;

/* Opaque word count for the nautilus SCROLL context (nt_scroll_t is 13 int32
 * = 52 bytes on the tested ABIs; src/wheel.c static-asserts size AND
 * alignment). Same rule as the three contexts above: words in this header so
 * it needs no nautilus include, and a pin layout change is a build error in
 * the TU that overlays the type rather than silent corruption.
 *
 * WHY IT IS HERE AT ALL. docs/RADIAL_OS.md §5 gives velocity -> gear -> index
 * mode -> click cadence to `nautilus/nt_scroll`, and §4 makes that model the
 * trigger for the ring's collapse to one glyph. The model's state is
 * caller-owned by its own contract (NT_SCROLL_CTX_WORDS, "a plain int32_t word
 * array a caller can overlay"), so it lives in the caller's arena exactly as
 * the wheel's and the polar context's do (AGENTS.md §2 determinism: two cores
 * in one process must not share a scroll). */
#define LK_SCROLL_CTX_WORDS 13

/* Opaque word count for the morpho CD-effect context (mg_cd_state is 14 bytes
 * of fields, padded to 16 = 4 int32 on the tested ABIs; src/cd.c
 * static-asserts size AND alignment). Same reason as the two above: the effect
 * is a pin, and this header must not include it. */
#define LK_CD_CTX_WORDS 4

/* Arena budget: struct + 172800 work + 57600 fb + slack. (The 2048 B
 * 128x128 mono debug frame left this budget with gyrfalcon's 1-bit
 * rasteriser — see src/draw.c.) The glyph run array below lives inside
 * lk_core: 96 runs x 14 B = 1344 B of it. src/draw.c static-asserts that
 * sizeof(lk_core) + work + fb still fits this number. */
#define LK_CORE_ARENA_BYTES 245760

/* ── Text layout: the glyph run (docs/GLYPH_RUN.md) ────────────────────────
 *
 * One positioned glyph. 14 bytes EXACTLY, which is an ABI fact, not a
 * detail: the run array is the device/browser parity surface (GLYPH_RUN §3)
 * and a backend reads it as a packed array out of linear memory. The nine
 * fields are 4 x 2 B + 6 x 1 B = 14 B, alignment 2, so there is NO padding on
 * any ABI this project targets (src/text.c static-asserts the size and every
 * offset): every byte of a run is a field, and a run array has no indeterminate
 * bytes in it.
 *
 *   atlas_index  glyph slot from the metrics table, copied verbatim
 *   x, y         PEN ORIGIN on the baseline, WHOLE panel pixels: the FLOOR of
 *                the exact pen (see frac_x/frac_y). The backend adds the ink
 *                bearings from the same metrics table.
 *   angle_bam16  the angle the layout was asked for, verbatim; the backend
 *                rotates the glyph itself with it
 *   em_q8        em size in pixels, Q8 (32 px -> 8192) — the authority for
 *                size, never an atlas property (GLYPH_RUN §2.3)
 *   color        palette index, not an RGBA value (GLYPH_RUN §2.4)
 *   flags        bit1 = optical weight compensation DISABLED for this run
 *                (copied from lk_text_style_t.flags); every other bit 0
 *   frac_x,      the SUB-PIXEL pen, Q8 of a pixel, in [0, 256): the exact pen
 *   frac_y       is `x + frac_x/256` pixels (idem y). A run is never a
 *                rounded position any more — 96 glyph advances that each
 *                truncate independently put every inter-glyph gap up to 1 px
 *                wrong, in arbitrary directions, which is exactly what
 *                "bad letter spacing" looks like (GLYPH_RUN §2.1).
 *
 * FRACTION SIGN CONVENTION: `x` is the FLOOR, not the truncation toward zero
 * that §3 uses for a single conversion, so the fraction is always
 * NON-NEGATIVE and can never wrap into a large positive number. A pen at
 * -0.25 px is therefore x = -1, frac_x = 192, never x = 0, frac_x = -64 (a
 * uint8 cannot hold that) and never x = 0, frac_x = 192 (that would place the
 * glyph at +0.75 px). For a non-negative pen floor == truncation toward zero,
 * so an upright, integral line is byte-identical to the pre-fraction code.
 * src/text.c static-asserts the convention's arithmetic; the sampler applies
 * it as ONE translation of the pen before the rotation (src/text_raster.c).
 */
typedef struct {
  uint16_t atlas_index;
  int16_t x, y;
  uint16_t angle_bam16;
  uint16_t em_q8;
  uint8_t color;
  uint8_t flags;
  uint8_t frac_x, frac_y;
} lk_glyph_run_t;

/* Run flag: optical weight compensation is OFF for this run. Same bit the
 * style carries (lk_text_style_t.flags bit1), copied through layout so the
 * sampler can honour it: the exactness gates and text-raster-full-coverage
 * draw with it off, because a size-dependent bias is a deliberate departure
 * from "the coverage is the field" and those gates pin exactly that. */
#define LK_TEXT_RUN_NO_OPTICAL 0x02u

/* Run capacity: a fixed member of lk_core, never allocated. 96 runs is a full
 * 240 px line at em 32 through the widest glyphs the fixture font has, and a
 * screen's worth of text fits in 1344 B (14 B a run). A layout whose string
 * needs MORE is refused as a whole (0 runs, see lk_text_layout): a truncated
 * line is a wrong line, and half a string would render as a plausible-looking
 * bug. */
#define LK_TEXT_MAX_RUNS 96

/* ── The text style (GLYPH_RUN §2.6): letter-spacing and alignment ─────────
 *
 * Passed BY POINTER to lk_text_layout_styled, so a NULL style is the same as
 * an all-zero one and lk_text_layout stays exactly what it was (a wrapper with
 * a zero style — every existing caller and gate is untouched).
 *
 *   tracking_q8  added to EVERY inter-glyph gap, 1/256 em. An EM-relative
 *                unit, not a pixel: 64 = a quarter of an em, which is 8 px at
 *                em 32 and 16 px at em 64. (A pixel unit would make tracking
 *                invisible at small sizes and lopsided at large ones — and at
 *                1/256 px, +64 would be a quarter of a PIXEL, which is below
 *                what the panel can show.)
 *   word_q8      extra advance carried by U+0020 — and ONLY U+0020: not
 *                U+00A0, not U+2003, not a tab. Those other space-like
 *                scalars are ordinary glyphs here, and a face that has no
 *                glyph for one emits no run at all, so there is nothing to
 *                widen.
 *   align        0 left, 1 centre, 2 right. Anything else is REFUSED (0 runs),
 *                not clamped: an alignment this core does not know must not
 *                silently draw as left.
 *   flags        bit0 = trim the FIRST glyph's left ink bearing (optical
 *                margin: the ink starts at the origin, and the whole line
 *                shifts left by that bearing); bit1 = disable optical weight
 *                compensation (copied verbatim into the runs' flags).
 */
typedef struct {
  int16_t tracking_q8;
  int16_t word_q8;
  uint8_t align;
  uint8_t flags;
} lk_text_style_t;

#define LK_TEXT_ALIGN_LEFT 0u
#define LK_TEXT_ALIGN_CENTRE 1u
#define LK_TEXT_ALIGN_RIGHT 2u

#define LK_TEXT_STYLE_TRIM_LEFT 0x01u
#define LK_TEXT_STYLE_NO_OPTICAL 0x02u /* == LK_TEXT_RUN_NO_OPTICAL */

/* ── Optical weight compensation (the sampler's size-dependent bias) ───────
 *
 * MSDF keeps SHAPE at any scale but not WEIGHT: below the bake size the stroke
 * edges are resampled and land mid-ramp, so em 24 against a 32 px bake reads
 * thinner than em 32 does. The sampler adds this bias to the distance before
 * the ramp (src/text_raster.c §5):
 *
 *   bias_q8 = (bake_px > em_px) ? ((bake_px - em_px) * K_Q8) / bake_px : 0
 *   bias_q8 = min(bias_q8, LK_TEXT_OPTICAL_MAX_Q8)
 *   d       = median - 128 + (bias_q8 >> 8)
 *
 * K_Q8 was chosen by MEASUREMENT on the reference face (upm 1000, bake 32)
 * over the string "Handgloves" — mean coverage per inked pixel, and ink mass
 * per em square (the size-invariant one). A second string ("Svelte", with a
 * solid-pixel count) is tabulated in GLYPH_RUN §9 and agrees:
 *
 *   em  bias OFF  mean / weight          bias ON   mean / weight
 *   16   125.0 / 237,976                 138.1 / 300,632   (+10.5% mean)
 *   24   147.2 / 239,069                 156.0 / 270,652   (+ 6.0% mean)
 *   32   168.8 / 239,772                 168.8 / 239,772   (unchanged)
 *   48   191.1 / 228,819                 191.1 / 228,819   (unchanged)
 *
 * The mass per em square is already flat — small text does not lose AREA.
 * What falls off below the bake size is DENSITY: 99% of the ink at em 16 sits
 * mid-ramp against 68% at em 32, so the same text reads GREY rather than
 * solid. This bias lifts the density and moves no glyph edge, and K = 8192
 * closes 41% of the em 24 gap while growing ink area 7% (14% at em 16).
 * Larger constants were measured and rejected: 12288 and 16384 buy mean
 * coverage only by visibly fattening the strokes (ink area +20%, +26%), which
 * is dilation by another name.
 *
 * It only ever ADDS coverage (never dilates, never moves a glyph's geometry),
 * it is exactly 0 at em >= bake, and it is clamped by MAX_Q8 so a 1 px em
 * cannot invent a stroke — at or below em 16 the clamp binds and the bias is
 * constant, which is what "bounded, not a runaway" means here. */
#define LK_TEXT_OPTICAL_K_Q8 8192
#define LK_TEXT_OPTICAL_MAX_Q8 4096

/* The sampler's coverage row buffer (src/text_raster.c): one panel row, so it
 * is exactly LK_COLOR_W bytes and lives in lk_core rather than on the wasm
 * stack (the module has a 16 KiB stack for everything). A destination box
 * cannot be wider than the panel after clipping, so 240 B is the whole row. */
#define LK_TEXT_ROW_BYTES 240

/* Largest em layout accepts, in pixels. `em_q8` is a uint16, so em_px must
 * satisfy em_px * 256 <= 65535; 255 is also wider than the 240 px panel, so
 * nothing above it can be a real text row. */
#define LK_TEXT_EM_PX_MAX 255

/* The units-per-em range a metrics table may declare. BOTH ends are refusals
 * at bind, not clamps:
 *
 *   upm == 0 (or negative)  is the division §3 does — refused, so no division
 *                           on this path can ever see a zero, at bind or in
 *                           layout.
 *   upm >  LK_TEXT_UPM_MAX   makes ONE font unit contribute less than one
 *                           quantum of the Q16.16 intermediate: a unit is
 *                           em_px * 65536 / upm >= 1 iff upm <= em_px * 65536,
 *                           and the smallest em layout accepts is 1, so the
 *                           bound is 65536. Past it the fixed-point form would
 *                           silently drop advances the integer pixel step
 *                           could still show — a units mix-up (px declared as
 *                           font units) rather than a design grid.
 *
 * Within [1, 65536] the conversion cannot overflow ANY type it touches: the
 * widest pen a full line can reach is LK_TEXT_MAX_RUNS * (INT16_MAX advance +
 * INT16_MAX kern) = 6,291,360 font units, so the int64 numerator peaks at
 * 6.29e6 * 255 * 65536 = 1.05e14 — 87,000x inside INT64_MAX — and the int16 run
 * field saturates on the way out. That is the bound's whole job: every upm the
 * core accepts is one where the arithmetic provably fits (see src/text.c). */
#define LK_TEXT_UPM_MIN 1
#define LK_TEXT_UPM_MAX 65536

/* Save blob sketch (save.c, KIN_SPEC §4 / O8): magic + version + length +
 * packed LE payload + crc32. O8 stays OPEN: the ≤4 KB budget is assumed. */
#define LK_SAVE_MAGIC0 'L'
#define LK_SAVE_MAGIC1 'K'
#define LK_SAVE_MAGIC2 '0'
#define LK_SAVE_MAGIC3 '1'
#define LK_SAVE_VERSION 1u
#define LK_SAVE_LEN 32u

typedef struct {
  uint16_t type;
  int16_t a, b, c;
} lk_event;

/* Machine profile (LEAFOS §4). kin-base first: the emulator targets the
 * SiFli base tier before kin-pro; behaviour is identical, only the cost
 * report and deadline margins differ. */
typedef struct {
  char name[12];
  uint32_t tick_hz;
  int panel_w, panel_h;
  int cpu_mhz;
  int audio_khz;
} lk_profile;

extern const lk_profile LK_PROFILE_KIN_BASE;
extern const lk_profile LK_PROFILE_KIN_PRO;

/* Screen ids (data rows in screens.c). */
typedef enum {
  LK_SCREEN_HOME = 0,
  LK_SCREEN_LIBRARY = 1,
  LK_SCREEN_NOWPLAY = 2
} lk_screen_id;

/* Draw-layer kinds: text / gfx (CDs) / menus+UI / indicator icons.
 * Drawn in this order, source-over, alpha resolved pre-quantise. */
typedef enum {
  LK_LAYER_GFX = 0,
  LK_LAYER_TEXT = 1,
  LK_LAYER_MENU = 2,
  LK_LAYER_IND = 3
} lk_layer_kind;

/* Entry transitions on Q16.16 progress; LK_TR_VISIBLE is instant. */
typedef enum {
  LK_TR_VISIBLE = 0,
  LK_TR_FADE = 1,
  LK_TR_RISE = 2,
  LK_TR_ZOOM = 3
} lk_transition_kind;

/* Cost report (LEAFOS §5). power_est is a RELATIVE score (dirty lines +
 * active CPU + radio duty) until bench coefficients exist (KIN_SPEC §7).
 * audio_margin is samples of headroom before the DMA deadline. */
typedef struct {
  int dirty_lines;
  int panel_bytes;
  int gfx_ops;
  int touched_pixels;
  int cycles_est;
  int audio_margin;
  int power_est;
} lk_cost;

typedef struct {
  uint8_t kind;
  uint8_t from;
  uint8_t to;
  uint8_t active;
  int32_t prog_q16;
  int32_t step_q16;
} lk_transition;

typedef struct lk_core {
  const lk_profile *prof;
  uint32_t tick;
  uint32_t prng;
  int overflow;
  uint32_t held_ticks;
  int32_t detent_rem;
  int playing;
  int volume;
  int selection;
  uint8_t screen;
  uint8_t prev_screen;
  uint8_t menu_polar; /* radial HOME menu (the pie) ON, default ON (1) */
  uint8_t _pad[1];
  /* The HOME pie menu's state: the nautilus model context plus the
   * renderer's label/size/mode fields (see lk_radial_t). `radial_last` is the
   * tick index of the most recent wheel/scroll input: finger-recency is
   * POLICY (LK_POLAR_HOLD_TICKS = 100 ms at 60 Hz), so it stays here and is
   * not part of the model. Deliberately OUTSIDE the lk_save blob (same rule
   * as the wheel and the CD face): the flag is a host-toggleable layer mode
   * and the ring is live input state, re-armed per session. */
  lk_radial_t radial;
  uint32_t radial_last;
  /* CD face state (dormant unless armed): the morpho effect context — phase
   * and step in BAM16, the light azimuth, gain (u8, 128 = 1.0), the packed
   * op word (order/wear/groove/lod) and the per-disc wear seed — held as
   * words so this header needs no morpho include (see LK_CD_CTX_WORDS). The
   * effect itself (presets, phase lock, op call) is morpho's; src/cd.c is the
   * adapter and owns only the face geometry and the preset ids.
   * Deliberately OUTSIDE the lk_save blob (same precedent as polar):
   * the face is a host-armed scene mode, re-armed per session. Formats live
   * in docs/effects/cd-effect.json (the pin's host contract). */
  int32_t cd_ctx[LK_CD_CTX_WORDS];
  /* Wheel state (src/wheel.c): the nautilus nt_wheel context lives HERE, in
   * the caller's arena, never in a file-scope static — determinism rule
   * (AGENTS.md §2): two cores in one process must not share a wheel.
   *   wheel_ctx            opaque nt_wheel_t (LK_WHEEL_CTX_WORDS words; see
   *                        the macro: size + alignment static-asserted in
   *                        src/wheel.c).
   *   wheel_detents        mirror of the configured detents (nt_wheel exposes
   *                        no getter); used only to count detent EDGES.
   *   wheel_reversal       mirror of the configured direction-reversal
   *                        hysteresis (nt_wheel exposes no getter either), in
   *                        slider position units, 0 = OFF. Written by the same
   *                        lk_wheel_config that replaces the context and
   *                        clamped on the library's own boundaries, so a host
   *                        reads back exactly what the wheel is running. 4 B
   *                        of arena; it draws nothing and moves no frame.
   *   wheel_detent_pos     signed grid odometer: the running sum of every
   *                        emitted step, i.e. nt_wheel's emitted position up
   *                        to a constant added by lk_wheel_config.
   *   wheel_detent_last    detent index at the previous sample.
   *   wheel_detent_pending signed detent edges since lk_wheel_take_detents
   *                        last reset them (the click trigger).
   * Deliberately OUTSIDE the lk_save blob (same precedent as polar and CD):
   * a wheel is a live input device, re-armed per session. */
  int32_t wheel_ctx[LK_WHEEL_CTX_WORDS];
  int32_t wheel_detents;
  int32_t wheel_reversal;
  int32_t wheel_detent_pos;
  int32_t wheel_detent_last;
  int32_t wheel_detent_pending;
  /* Scroll state (src/wheel.c): the nautilus nt_scroll context — gear, gain,
   * the Q8 carry, the index-mode latch and its dwell counter — held as words
   * for the same three reasons as the wheel context (caller-owned arena, no
   * file-scope static, this header needs no nautilus include; see
   * LK_SCROLL_CTX_WORDS). Re-armed by lk_wheel_config, i.e. from the sensor's
   * configuration, because the carry is measured against the wheel that
   * produced it. Deliberately OUTSIDE the lk_save blob (same precedent as
   * polar / CD / wheel / cover): live input state, re-armed per session. */
  int32_t scroll_ctx[LK_SCROLL_CTX_WORDS];
  lk_transition tr;
  lk_registry reg;
  lk_ccanvas cc;
  uint8_t *work;
  uint8_t *fb;
  /* Cover art binding (P1.2): a POINTER into caller-owned memory, never a
   * copy. A 240x240 RGB222 cover is 57,600 B and this arena has ~13 KiB of
   * headroom, so the bytes stay where they are — memory-mapped flash on the
   * device, wasm linear memory in the emulator. cover_stride is the source
   * row stride in bytes (rejected at bind below LK_COLOR_W: a stride
   * narrower than a row cannot address it) and cover_h the source row count
   * (a taller source is simply clipped). All zero = unbound, which draws
   * nothing and marks nothing dirty, so an unbound frame is byte-identical
   * to one from before cover art existed.
   * Deliberately OUTSIDE the lk_save blob (same precedent as polar / CD /
   * wheel): a binding is a session fact a host re-establishes after power-on
   * — it names memory the core does not own, so persisting it would persist
   * a dangling pointer. */
  const uint8_t *cover_src;
  int cover_stride;
  int cover_h;
  /* Text layout state (src/text.c). The metrics table is a POINTER into
   * caller-owned (or generated, `const`) memory, never a copy — same rule as
   * cover art, and for the same reason: the table is the font compiler's, not
   * this core's. text_runs is the per-frame run array (LK_TEXT_MAX_RUNS x
   * 14 B); text_run_count is how many of them the last layout wrote; and
   * text_gen is bumped on EVERY relayout so a backend can tell a stale array
   * from a fresh one without comparing bytes.
   * Deliberately OUTSIDE the lk_save blob (same precedent as polar / CD /
   * wheel / cover): a metrics binding names memory the core does not own, so
   * persisting it would persist a dangling pointer, and runs are rebuilt every
   * frame by definition. */
  const sepia_font_t *text_metrics;
  lk_glyph_run_t text_runs[LK_TEXT_MAX_RUNS];
  uint16_t text_run_count;
  uint16_t _text_pad; /* keeps text_gen 4-byte aligned in the arena */
  uint32_t text_gen;
  /* The sampler's side of text (src/text_raster.c): the MSDF atlas as RAW
   * 8-bit RGB (row-major, top-down, w*h*3 bytes — no PNG decoder on device or
   * in wasm), a POINTER into caller-owned memory for the same reason the
   * metrics table is (a 232x232 reference atlas is 161 KB against ~12 KB of
   * arena headroom), and ONE coverage row buffer. All zero = unbound, and an
   * unbound atlas makes lk_text_draw refuse rather than draw garbage. */
  const uint8_t *text_atlas;
  int text_atlas_w;
  int text_atlas_h;
  uint8_t text_row[LK_TEXT_ROW_BYTES];
  gfx_stats last_cstats;
  lk_cost cost;
} lk_core;

/* The tick: exactly one logical tick (LEAFOS §2). Drains at most
 * LK_EV_MAX events; excess sets the sticky overflow flag (see
 * lk_overflow / lk_overflow_clear). Always redraws and re-costs. */
lk_core *lk_init(void *arena, size_t bytes, const lk_profile *prof);
void lk_tick(lk_core *c, const lk_event *ev, int nev);

/* Registry blob (NVS): versioned, checksummed, failure-atomic by
 * construction (write scratch, commit on valid checksum). lk_save
 * returns the bytes written (0 when cap is short); lk_load returns 0
 * on success, negative on corrupt / version-newer (refuse, keep old). */
size_t lk_save(const lk_core *c, void *out, size_t cap);
int lk_load(lk_core *c, const void *in, size_t len);

/* Cost accessor. The type and the call share the LEAFOS §2 name via a
 * function-like macro (a typedef and a function cannot otherwise share
 * one identifier): `lk_cost` names the struct, `lk_cost(c)` reads it. */
const lk_cost *lk_cost_get(const lk_core *c);
#define lk_cost(c) lk_cost_get(c)

/* Frame + state readers for hosts and golden tests. (There is no mono frame
 * anymore: gyrfalcon retired its 1-bit rasteriser, and with it the debug
 * canvas lk_frame_mono used to expose.) */
const uint8_t *lk_frame(const lk_core *c);
uint64_t lk_frame_hash(const lk_core *c);
gfx_stats lk_frame_stats(const lk_core *c);
int lk_overflow(const lk_core *c);
void lk_overflow_clear(lk_core *c);
int32_t lk_motion_pos(const lk_core *c);
int lk_playing(const lk_core *c);
/* The HOME pie menu's selected item while the radial menu is armed and HOME
 * is the active screen (the live input state); otherwise the legacy screen
 * selection field (kept for the save blob's fixed shape). */
int lk_selection(const lk_core *c);
int lk_screen(const lk_core *c);
uint32_t lk_tick_index(const lk_core *c);

/* The entry transition as STATE (src/transition.c): screens AND transitions is
 * a requested dashboard axis, and before v0.7.0 a host could only INFER that a
 * transition happened by diffing screens and frame hashes.
 *
 * `lk_transition_field` reads one field of `c->tr` BY INDEX, because the wasm
 * boundary carries integers and a five-member record would otherwise need a
 * struct layout agreed across languages:
 *   0 active   1 while a fade/rise/zoom sweep is running, 0 when settled
 *   1 kind     one of lk_transition_kind (LK_TR_VISIBLE/FADE/RISE/ZOOM)
 *   2 from     the screen id the sweep left
 *   3 to       the screen id the sweep is entering
 *   4 prog_q16 Q16.16 progress, 0..LK_Q16_ONE (65536 = settled)
 * Anything else — and a NULL core — returns -1 (unknown), never a field that
 * happens to look plausible. A pure read: no render, no tick, no allocation.
 * Note that LK_TR_VISIBLE sets active 0 and prog_q16 LK_Q16_ONE immediately,
 * so "kind is set but active is 0" is the honest reading of an instant
 * screen change, not a missing transition. */
int32_t lk_transition_field(const lk_core *c, int32_t field);

/* Radial (polar) HOME menu flag + toggle. Default ON: the pie menu IS the
 * landing screen. Turning it off leaves the HOME backdrop (a host/dev
 * switch, mirrored by the website's console); turning it on re-arms the
 * ring without moving the selection. The ring's own state is live input
 * state and is deliberately outside the save blob. */
void lk_menu_polar_set(lk_core *c, int on);
int lk_menu_polar(const lk_core *c);

/* ── Cover art (P1.2): panel-ready RGB222, blitted in place ───────────────
 *
 * A cover is 240 x h bytes of packed RGB222 (one byte per pixel, low 6 bits
 * `rrggbb`; bits 7..6 are reserved and ignored by c_image). It is NEVER
 * copied: the core stores the address, the row stride and the row count and
 * hands them to gyrfalcon's `c_image`, which walks the source through
 * `c_plot` — so the clip stack, the round aperture, the dirty-line mask and
 * the counters are the shared path, not a second rasteriser. */

/* Bind a cover: `src` is h rows of `stride` bytes of packed RGB222, owned by
 * the caller. On the device this points into flash, in the emulator into
 * wasm linear memory (lk_wasm_heap_base names the first writable byte past
 * core state). Passing NULL unbinds. Rejections leave any existing binding
 * untouched: `stride < LK_COLOR_W` (a stride narrower than the 240-pixel row
 * it claims cannot address it) and a negative `h`. `h` larger than the panel
 * is legal — a taller source is clipped by the draw. */
void lk_cover_bind(lk_core *c, const uint8_t *src, int stride, int h);
void lk_cover_clear(lk_core *c);

/* Draw rows [y0, y1) of the bound cover at (x, y): source row r lands on
 * panel row y + (r - y0), so seeking to y0 is pointer arithmetic
 * (src + y0*stride), never a copy or a scan — rows before y0 are not read.
 * Rows outside [0, LK_COLOR_H) after the offset are skipped, so a partially
 * visible cover cannot dirty a line nobody sees (the flusher is
 * line-granular). Returns the number of source rows handed to the blit; a
 * NULL binding, an empty or inverted range, a band that lands off the panel,
 * a negative origin (x < 0 or y < 0), or an origin at/past the right edge
 * draws nothing, reads nothing and marks no line dirty. Partial visibility is
 * expressed by the BAND, not by clipping an origin: choose y0/y1. Integer-only,
 * no allocation, no state outside lk_core. */
int lk_cover_blit_rows(lk_core *c, int x, int y, int y0, int y1);

/* The HOME hub's cover: the WHOLE bound cover, SCALED into a CIRCLE of radius
 * `r` centred on panel (cx, cy) and clipped by it (owner directive 2026-10-31
 * follow-up — the dead zone is 92 px and the display is 240, so a 1:1 crop
 * showed a zoomed fragment instead of the art).
 *
 * The mapping is exact, integer and EDGE TO EDGE (nearest neighbour): with
 * `d = 2r + 1` and `u = dx + r`, `v = dy + r` the destination square is
 * `[-r, +r]^2` and the sample is
 *
 *   sx = u * (LK_COLOR_W - 1) / (d - 1)        (integer division, floor)
 *   sy = v * (cover_h   - 1) / (d - 1)
 *
 * so the cover's first AND last column/row are reachable inside the hub and no
 * destination pixel can address outside the source. Each pixel inside
 * `dx^2 + dy^2 <= r^2` goes through gyrfalcon's `c_point` (the shared c_plot
 * path: clip, round aperture, dirty-line mask, counters) — one paint per pixel,
 * the same pixel count the 1:1 crop painted. No float, no heap, no RNG, no
 * libm, no blend: the same state paints the same bytes.
 *
 * Returns the number of destination rows that painted at least one pixel (2r+1
 * for a hub fully on the panel). A NULL core, no binding, a stride that cannot
 * address a row, a non-positive row count, `r <= 0`, or a hub entirely off the
 * panel draws nothing, reads nothing and marks no line dirty. Integer-only, no
 * allocation, no state outside lk_core. */
int lk_cover_blit_hub(lk_core *c, int cx, int cy, int r);

/* ── Text layout: string + metrics -> positioned glyph runs ───────────────
 *
 * Layout owns POSITIONS; the backend owns PIXELS (docs/GLYPH_RUN.md). No
 * rasterisation, no font parsing, no colour: this is integer geometry only.
 * Nothing calls it yet — lk_draw does not draw text, and these entries move no
 * frame byte — so the parity and golden-frame gates are unaffected until a
 * backend lands. */

/* Bind the metrics table layout converts font units with. NULL UNBINDS, which
 * makes every subsequent layout write 0 runs (never a guess: with no metrics
 * there is no advance to invent). Rejections leave any existing binding
 * untouched — a NULL glyph/kern array with a non-zero count, or `upm <= 0`
 * (the one divisor), is a broken table, and binding it would replace a working
 * font with a table that cannot answer. A successful bind or unbind clears the
 * run array and bumps the generation: runs laid out with the old metrics are
 * stale the moment the table changes. */
void lk_text_bind_metrics(lk_core *c, const sepia_font_t *m);

/* Lay out `len` bytes of UTF-8 at pen origin (x, y) — the baseline start of
 * the first glyph — at `em_px` pixels per em, rotated by `angle_bam16` about
 * that origin, painting the system colour `color` (a LK_TOKEN_* slot).
 * Returns the number of runs written (0 when nothing could be laid out).
 *
 * Rules, all of them gates in docs/GLYPH_RUN.md §5:
 *  - INTEGER ONLY: font units -> Q16.16 pixels by one 64-bit multiply and one
 *    division truncating toward zero, then to whole pixels (§3) plus the Q8
 *    sub-pixel remainder in frac_x/frac_y (§2.1);
 *  - kerning is a sorted binary search with miss == 0, and a table with no
 *    kerns never reads one;
 *  - rotation uses the core's ONE BAM16 trig authority (`lk_bam_sincos`, which
 *    walks gyrfalcon's committed `gfx_bam_sin_q15`); angle 0 is the exact
 *    identity, not a rounded one;
 *  - ALL OR NOTHING: a string that needs more than LK_TEXT_MAX_RUNS runs
 *    writes none and returns 0 (count stays 0) rather than a truncated line;
 *  - no run position wraps: the int16 fields saturate, so an off-panel x is a
 *    large negative or positive number the backend clips, never a wrapped one;
 *  - a codepoint the font does not carry (or a malformed UTF-8 byte) emits no
 *    run and advances nothing — nothing is substituted;
 *  - a NULL core, NULL metrics, NULL string, negative len, em_px outside
 *    1..LK_TEXT_EM_PX_MAX leaves 0 runs.
 * Every call that reaches the core with a non-NULL pointer IS a relayout and
 * bumps lk_text_generation, including one that refuses (see below). */
int lk_text_layout(lk_core *c, const char *s, int len, int x, int y,
                   int em_px, uint16_t angle_bam16, uint8_t color);

/* The same layout with a STYLE (GLYPH_RUN §2.6): letter-spacing, word spacing,
 * alignment and the two optical flags. `st` NULL == all-zero style, so this is
 * strictly more general and lk_text_layout is exactly this call with a zero
 * style — same rules, same run array, same generation bump, same all-or-
 * nothing refusal (plus: an `align` outside 0..2 is refused, not clamped).
 *
 * TRACKING (1/256 em) is accumulated into the PEN, in font units, before the
 * per-glyph Q16 conversion — never added to a rounded pixel position. Only the
 * gaps BETWEEN glyphs take it: a line of n runs gains exactly (n-1) x
 * tracking x em, which is what makes "everything after the first glyph moved"
 * a checkable claim instead of a vibe. Word spacing rides on the U+0020
 * glyph's own advance, so it lands in the gap after the space and counts in
 * the measured line width.
 *
 * ALIGNMENT needs the measured line width: the pen after the LAST glyph, i.e.
 * advances + kerning + tracking + word spacing, with no trailing tracking by
 * construction (tracking is only ever added before a glyph, never after the
 * last one). Centre and right shift the whole line by floor(width/2) and
 * width respectively, in Q16, before the fraction is cut — a half-width is
 * FLOORED, stated here so a centre line cannot drift half a pixel quietly. */
int lk_text_layout_styled(lk_core *c, const char *s, int len, int x, int y,
                          int em_px, uint16_t angle_bam16, uint8_t color,
                          const lk_text_style_t *st);

/* Read back the last layout: `count` is how many runs are valid (always
 * <= LK_TEXT_MAX_RUNS), `gen` increments once per relayout and never on a
 * read. Both NULL-safe; runs of a NULL core is NULL and count 0. */
const lk_glyph_run_t *lk_text_runs(const lk_core *c);
int lk_text_run_count(const lk_core *c);
uint32_t lk_text_generation(const lk_core *c);

/* ── The sampler: glyph runs -> pixels (src/text_raster.c) ───────────────
 *
 * Layout answers "which glyph, where"; the sampler answers "which pixels".
 * It samples the MSDF atlas through the SAME `c_plot` every other verb uses,
 * so clip, the round aperture, alpha, dirty lines and the cost counters are
 * shared — text is an ordinary draw at a call site, not a second renderer. */

/* Bind the MSDF atlas as RAW 8-bit RGB: `w * h * 3` bytes, row-major,
 * top-down, no header, byte offset 0 = the top-left texel (the artefact's
 * atlas.rgb, FONT_ARTEFACT §2.2). A POINTER, never a copy: the bytes stay in
 * flash on the device and in linear memory in the emulator.
 *
 * `rgb` == NULL UNBINDS (returns 1): the next lk_text_draw refuses instead of
 * drawing garbage. Returns 0 on REFUSAL, and a refusal leaves any existing
 * binding intact — a non-positive extent; an extent smaller than the bound
 * table's `bake_px` (it cannot contain one baked em, so it is not this
 * font's atlas); an extent that does not cover the furthest cell edge the
 * bound table names (a cell running off the extent is the wrong atlas, not a
 * clip). The extent is checked against the metrics table as it is at BIND
 * time; binding metrics afterwards is the caller's business. */
int lk_text_bind_atlas(lk_core *c, const uint8_t *rgb, int w, int h);

/* Draw `len` bytes of UTF-8 at pen origin (x, y) on the baseline: lay the
 * string out (lk_text_layout — which bumps the generation and is all-or-
 * nothing), then rasterise each run into the working buffer through
 * c_blit_a8. Returns the number of RUNS DRAWN.
 *
 * INTEGER ONLY, no libm, no heap (GLYPH_RUN §3): ink box from the metrics'
 * bearings in Q16, rotation by `angle_bam16` about the pen (angle 0 is the
 * exact identity), destination AABB in int64, per-pixel inverse map,
 * Q8-weighted bilinear sample of the three distance channels, median3, and
 * `cov = 128 + (median - 128) * screen_px_range / 256` clamped to 0..255.
 * `color` is a SYSTEM COLOUR slot (LK_TOKEN_TEXT = 0 / LK_TOKEN_BASE = 1 /
 * LK_TOKEN_SELECTION = 2 — the registry token row, and the same names the
 * Look page edits); an unknown slot draws nothing.
 *
 * Returns 0 and writes NOT ONE BYTE when: a NULL core, no atlas bound, no
 * metrics bound, a palette slot this core cannot paint, or a string that lays
 * out no runs. A run whose glyph has no ink (flags bit0 clear), whose cell the
 * bound extent cannot address, or that lands entirely off the panel also draws
 * nothing — and does not count. */
int lk_text_draw(lk_core *c, int x, int y, const char *s, int len, int em_px,
                 uint16_t angle_bam16, uint8_t color);

/* The same draw with a STYLE (GLYPH_RUN §2.6) — the pixel twin of
 * lk_text_layout_styled, and what a letterspaced or aligned line is drawn
 * with. `st` NULL == all-zero style, i.e. exactly lk_text_draw: same refusals,
 * same palette rule, same "unbound draws nothing", same return value (runs
 * DRAWN, not runs laid out). A style whose align is outside 0..2 lays out no
 * runs, so it draws nothing and returns 0. */
int lk_text_draw_styled(lk_core *c, int x, int y, const char *s, int len,
                        int em_px, uint16_t angle_bam16, uint8_t color,
                        const lk_text_style_t *st);

/* The same draw with a DROP SHADOW (see lk_text_shadow_t above): one extra
 * single-tap pass per run, drawn BEFORE the glyph pass so the glyph sits on
 * top of its own shadow.
 *
 * `shadow` NULL or `shadow->enable == 0` is exactly lk_text_draw_styled — not
 * "equivalent to", the same code path with the pass skipped — so shadow-off
 * is byte-identical by construction and the committed goldens cannot move.
 * The pass is also skipped when `shadow->opacity == 0` (a fully transparent
 * shadow paints nothing and must not mark a line dirty for it) or when the
 * shadow's palette slot is not a colour this core has.
 *
 * The shadow pass samples the SAME field with the same inverse map; it
 * differs only in the pen (offset), the distance threshold (grow), the ramp
 * width (blur) and the paint (colour slot, opacity). Its destination box is
 * the glyph's box expanded by grow + blur + max(|dx|, |dy|) and clipped to
 * the panel, so a halo is never cut off by the box it needs — the per-pixel
 * distance/ink test still rejects everything outside the glyph.
 *
 * Returns the number of GLYPH runs drawn (the shadow pass does not count), so
 * the return value means the same thing as lk_text_draw_styled's. */
int lk_text_draw_shadowed(lk_core *c, int x, int y, const char *s, int len,
                          int em_px, uint16_t angle_bam16, uint8_t color,
                          const lk_text_style_t *st,
                          const lk_text_shadow_t *shadow);

/* ── The three SYSTEM COLOUR tokens (owner directive 2026-10-31) ──────────
 *
 * EVERY colour leafOS renders is derived from exactly three named tokens, and
 * the names are the Look page's roles (the host's `TRI_ROLE_NAMES`):
 *
 *   LK_TOKEN_TEXT       slot 0  fg  the ink — every glyph, label, index glyph
 *   LK_TOKEN_BASE       slot 1  bg  the ground — the backdrop wash, and the
 *                                   dark half of every unselected tint
 *   LK_TOKEN_SELECTION  slot 2  ac  the selection — the chosen sector at full
 *                                   alpha, the bezel's extended tick
 *
 * They ARE the registry's palette slot indices: the same numbers are
 * `lk_tokens_get`'s `slot`, `lk_text_draw`'s `color` and the shadow's
 * `colour`, so a call site names the SYSTEM COLOUR it means and the token row
 * stays the one palette. A tint is a blend of two of these (see radial.c's
 * `sector_ink` / `band_hub`); there is no second struct, no derived palette
 * and no fixed colour anywhere in the frame.
 *
 * Theme (dashboard tab 9, `theme.ts`) is the SHELL / stage / PCB chrome and is
 * NOT a device palette: nothing in src/ reads a CSS custom property. */
#define LK_TOKEN_TEXT 0
#define LK_TOKEN_BASE 1
#define LK_TOKEN_SELECTION 2
/* The row's width: a slot at or past this is not a colour this core has. */
#define LK_TOKEN_COUNT 3

/* Design-token setters (registry.c). Channels arrive R, G, B, A and are
 * clamped to 0..255; alpha is stored verbatim (it is PRE-QUANTISED — the
 * panel path has no RGBA blends, LEAFOS.md §8 F3). dither normalises
 * nonzero to 1. State-only writes: they never touch the tick path and
 * never move a frame, so they cannot perturb the parity gate.
 *
 * The three setters ARE the three system colours (above): `fg` is
 * LK_TOKEN_TEXT, `bg` is LK_TOKEN_BASE, `ac` is LK_TOKEN_SELECTION. The host
 * Look writes them from its three roles (text / selection / base) and nothing
 * else: no upstream derivation, no near-white/ink branch. */
void lk_tokens_fg_set(lk_core *c, int32_t r, int32_t g, int32_t b, int32_t a);
void lk_tokens_bg_set(lk_core *c, int32_t r, int32_t g, int32_t b, int32_t a);
void lk_tokens_ac_set(lk_core *c, int32_t r, int32_t g, int32_t b, int32_t a);
void lk_tokens_dither_set(lk_core *c, int32_t on);

/* Design-token readers (the other half of the setters above, and the reason a
 * host no longer keeps its own copy of fg/bg/ac/dither).
 *
 * `lk_tokens_get` packs one token row into a single uint32 so every consumer
 * — C, wasm, JS — reads the same expression: `r << 24 | g << 16 | b << 8 | a`,
 * each channel 0..255. Slot is LK_TOKEN_TEXT / LK_TOKEN_BASE /
 * LK_TOKEN_SELECTION (0 / 1 / 2); anything else (and a
 * NULL core) is unknown and returns 0, which no real token can be confused
 * with because a fully transparent black token is still 0x00000000 while
 * a token at ALL is 0xFF000000+ for fg and 0xFF0000xx for bg/ac. 0 means
 * "unknown", so a caller that gets it must treat the row as unavailable.
 *
 * `lk_tokens_dither_get` returns the normalised 0/1 the setter stored.
 * Both are pure reads: integer-only, no allocation, no render, no tick. */
uint32_t lk_tokens_get(const lk_core *c, int32_t slot);
int32_t lk_tokens_dither_get(const lk_core *c);

/* Layer visibility (registry rows 0 gfx, 1 text, 2 menu, 3 ind — the ids
 * every layer entry point already checks at the top of its body). The one
 * control the core had no verb for at all before v0.7.0.
 *
 * `lk_layer_visible_set` writes ONE int8: `on` is normalised (nonzero -> 1,
 * zero -> 0) so the readback cannot report a value the layer test would
 * treat differently, and a slot outside 0..n_layers-1 is a NO-OP (it cannot
 * grow the table). State-only: it draws nothing and ticks nothing; the next
 * tick renders differently, which is the point.
 *
 * `lk_layer_visible_get` returns the stored 0/1, or -1 for a NULL core or a
 * slot outside 0..n_layers-1, so a caller never invents the default table in
 * its own language (the drift class this pair exists to remove). */
void lk_layer_visible_set(lk_core *c, int32_t slot, int32_t on);
int32_t lk_layer_visible_get(const lk_core *c, int32_t slot);

/* Internal entry points shared between translation units (one CMake
 * root, native + future wasm alike). Hosts use only the block above. */
void lk_apply_event(lk_core *c, const lk_event *e);

/* ── Wheel: the IQS7222A absolute slider → grid steps (src/wheel.c) ──────
 * The sensor reports a 1-D absolute Slider Position (0..Slider Resolution),
 * NOT a delta: nautilus/nt_wheel owns the seam unwrap, the detent
 * quantisation, the direction-reversal hysteresis and the velocity, and the
 * core owns only the context, the odometer and the click edges. Every
 * entry point is integer-only and no-ops on a NULL core. */

/* (Re)arm the wheel from the SENSOR's configuration: period is the Slider
 * Resolution the IQS7222A was programmed with (0 = unconfigured, i.e. inert:
 * nautilus never divides by it), detents is clicks per revolution
 * (1..LK_WHEEL_RANGE), reversal is hysteresis in slider position units
 * (0 = off). REPLACES the context: accumulated position, velocity window and
 * pending click edges all reset, so a page must configure BEFORE the first
 * sample. Out-of-range values clamp inside nautilus (init cannot fail). */
void lk_wheel_config(lk_core *c, int32_t period, int32_t detents,
                     int32_t reversal);

/* One absolute sample: pos = Slider Position (0..LK_WHEEL_POS_MAX; anything
 * outside is REJECTED, not clamped — a clamped sample would be a reading the
 * sensor never made, and the wheel would turn it into up to half a turn of
 * fabricated travel), touching = nonzero for contact. Returns the signed
 * number of GRID STEPS the sample produced and adds them to the same
 * motion.pos_steps odometer LK_EV_ROTATE feeds. Called in-tick by
 * lk_apply_event for LK_EV_WHEEL_POS and directly by the wasm bridge's
 * lk_wasm_wheel_pos. */
int32_t lk_wheel_sample(lk_core *c, int32_t pos, int32_t touching);

/* Signed velocity over the wheel's fixed sample window, in slider position
 * units per tick: 0 when not touching, stationary or unconfigured. */
int32_t lk_wheel_velocity(const lk_core *c);

/* The configured Slider Resolution (slider position units per full turn), and
 * 0 while UNCONFIGURED. nautilus exposes `period` as a public field but no
 * getter, so this is the one place it is read back out of the overlay. */
int32_t lk_wheel_period(const lk_core *c);

/* The other two configured wheel fields, mirrored for the same reason:
 * nautilus exposes `detents` and `reversal` as public fields and no getters.
 * `lk_wheel_detents_cfg` is the clamped 1..LK_WHEEL_RANGE count the edge
 * counter actually divides with, and `lk_wheel_reversal` is the clamped
 * hysteresis in slider position units (0 = OFF). Both return 0 for a NULL
 * core — an unconfigured wheel, which reads as inert rather than as a guess. */
int32_t lk_wheel_detents_cfg(const lk_core *c);
int32_t lk_wheel_reversal(const lk_core *c);

/* The wheel's velocity in the unit `nautilus/nt_scroll` is specified in:
 * PERMILLE OF A REVOLUTION PER TICK, i.e. `velocity * 1000 / period`
 * (NT_SCROLL.md §1). 1000 means one full turn per tick. 0 when the wheel is
 * unconfigured (`period == 0`), so no caller ever divides by it and the whole
 * staged path is inert. The division is done in int64: `velocity * 1000` is a
 * product of two int32s and is NOT assumed to fit int32 (ILP32 host or not). */
int32_t lk_wheel_vel_pm(const lk_core *c);

/* ── The STAGED wheel path (src/wheel.c): how FAR the content moves ───────
 *
 * RADIAL_OS.md §5 gives "velocity -> gear, exponential gain, index mode, click
 * cadence" to nautilus/nt_scroll. This is the one call site: it drains the
 * detent edges nt_wheel counted (read-and-clear, same as
 * lk_wheel_take_detents), converts the wheel's velocity with lk_wheel_vel_pm
 * and pushes the model with `remaining_items` = how many items the CALLER's
 * list still holds and `dt_ticks` = ticks since the previous push. Returns the
 * signed number of ITEMS the content should move this push (nt_scroll_out).
 *
 * It does NOT move anything itself: the consumer applies the count to its own
 * position, exactly as NT_SCROLL.md §3 requires ("this module does not hold an
 * item index, so two callers cannot disagree about where the list is").
 *
 * INERT when the wheel is unconfigured (period 0): the detent edges are
 * drained (they are always 0 then) and the model is not pushed at all, so no
 * division by `period` happens anywhere on this path.
 *
 * A slow turn is exactly one item per detent by construction, not by tuning:
 * the model is armed with divisor 1 (one detent is one item) and gain 1 at
 * stage 0, so out == steps for every push below the first rung. */
int32_t lk_wheel_scroll(lk_core *c, int remaining_items, unsigned dt_ticks);

/* Read-outs of the model's own state (NT_SCROLL.md §4/§5): the gear, whether
 * index mode is latched (the ring's collapse), and the click cadence. The
 * cadence is REPORTED, never played (decision 17). */
int lk_wheel_scroll_stage(const lk_core *c);
int lk_wheel_scroll_fast(const lk_core *c);
int lk_wheel_scroll_out(const lk_core *c); /* items the last push emitted */
int lk_wheel_scroll_click_ticks(const lk_core *c);
int32_t lk_wheel_scroll_gap_pm(const lk_core *c);

/* Signed detent EDGES since the last call, READ-AND-CLEAR (the click
 * trigger: one unit = one click, sign = direction). */
int32_t lk_wheel_take_detents(lk_core *c);
void lk_screen_request(lk_core *c, uint8_t id);
void lk_screen_tick(lk_core *c);
void lk_transition_start(lk_core *c, uint8_t from, uint8_t to, uint8_t kind);
void lk_transition_tick(lk_core *c);
void lk_draw(lk_core *c);
void lk_cost_fill(lk_core *c);
void lk_layer_gfx(lk_core *c);
void lk_layer_text(lk_core *c);
void lk_layer_menu(lk_core *c);
void lk_layer_ind(lk_core *c);

#endif /* LEAFOS_CORE_H */
