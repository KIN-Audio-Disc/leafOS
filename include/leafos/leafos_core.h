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

/* Polar menu-layer mode (LEAFOS menu-layer modes): the HOME items
 * play/library/nowplay ride an arc instead of the flat strip. Grid
 * rotation phi lives in ONE item-set window (3 x 12-degree spacing); the
 * wrap jump is invisible because the 1-2-3 labels repeat every cycle.
 *
 * The MODEL is nautilus's: nautilus/nt_polar_i.h (BAM16 angles, Q16 damp,
 * snap-exact settle, invisible seam) is the integer twin of nt_polar and
 * owns the wrap, the nearest-item tie-break, the damp and the snap. This
 * core owns only the PRODUCT numbers below — the grid spacing, the item
 * count, the finger-recency window — and the tick that calls the model. */
#define LK_POLAR_SPACING ((int32_t)((65536 * 12) / 360)) /* 12 deg, BAM16 */
#define LK_POLAR_ITEMS 3       /* one 1-2-3 set: window = items x spacing */
#define LK_POLAR_HOLD_TICKS 6u /* finger-recency window: 100 ms at 60 Hz */

/* Opaque word count for the nautilus polar context (nt_polar_i_t is 8 int32
 * = 32 bytes on the tested ABIs; src/tick.c static-asserts size AND
 * alignment, so a nautilus change that outgrows this fails the build rather
 * than truncating silently). Stored as words for the same reason as
 * LK_WHEEL_CTX_WORDS: this header must stay compilable WITHOUT the nautilus
 * include path — tests/leafos-wasm-parity.test.mjs syntax-checks a TU that
 * includes it with only the gfx include dir. */
#define LK_POLAR_CTX_WORDS 8

/* Opaque word count for the morpho CD-effect context (mg_cd_state is 14 bytes
 * of fields, padded to 16 = 4 int32 on the tested ABIs; src/cd.c
 * static-asserts size AND alignment). Same reason as the two above: the effect
 * is a pin, and this header must not include it. */
#define LK_CD_CTX_WORDS 4

/* Arena budget: struct + 172800 work + 57600 fb + slack. (The 2048 B
 * 128x128 mono debug frame left this budget with gyrfalcon's 1-bit
 * rasteriser — see src/draw.c.) */
#define LK_CORE_ARENA_BYTES 245760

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
  uint8_t menu_polar; /* polar menu-layer mode, default OFF (0) */
  uint8_t _pad[1];
  /* Polar state (dormant unless menu_polar): the nautilus model context —
   * command angle, rendered angle and parked selection, all inside one
   * item-set window — held as words so this header needs no nautilus include
   * (see LK_POLAR_CTX_WORDS). polar_last is the tick index of the most
   * recent polar ROTATE: finger-recency is POLICY (100 ms at this tick rate),
   * so it stays here and is not part of the model.
   * Deliberately OUTSIDE the lk_save blob (fixed 46-byte LK01 sketch):
   * the flag is a host-toggled layer mode, re-armed per session. */
  int32_t polar_ctx[LK_POLAR_CTX_WORDS];
  uint32_t polar_last;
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
  int32_t wheel_detent_pos;
  int32_t wheel_detent_last;
  int32_t wheel_detent_pending;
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
int lk_selection(const lk_core *c);
int lk_screen(const lk_core *c);
uint32_t lk_tick_index(const lk_core *c);

/* Polar menu-layer mode flag + toggle (gesture wiring is host-side and
 * OUT of scope: the flag + API + goldens only). Default OFF; enabling
 * parks item 0 ("play") in the slot with phi already settled. */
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

/* Design-token setters (registry.c). Channels arrive R, G, B, A and are
 * clamped to 0..255; alpha is stored verbatim (it is PRE-QUANTISED — the
 * panel path has no RGBA blends, LEAFOS.md §8 F3). dither normalises
 * nonzero to 1. State-only writes: they never touch the tick path and
 * never move a frame, so they cannot perturb the parity gate. */
void lk_tokens_fg_set(lk_core *c, int32_t r, int32_t g, int32_t b, int32_t a);
void lk_tokens_bg_set(lk_core *c, int32_t r, int32_t g, int32_t b, int32_t a);
void lk_tokens_ac_set(lk_core *c, int32_t r, int32_t g, int32_t b, int32_t a);
void lk_tokens_dither_set(lk_core *c, int32_t on);

/* Internal entry points shared between translation units (one CMake
 * root, native + future wasm alike). Hosts use only the block above. */
void lk_apply_event(lk_core *c, const lk_event *e);
/* Polar internals: wrap phi into one item-set window; fold a ROTATE
 * delta into the command angle + wrap-aware reselect; advance the
 * rendered angle one damp step; draw the HOME arc branch. */
int32_t lk_polar_wrap(int32_t a);
void lk_polar_rotate(lk_core *c, int32_t steps);
void lk_polar_tick(lk_core *c);
void lk_polar_draw_menu(lk_core *c);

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
