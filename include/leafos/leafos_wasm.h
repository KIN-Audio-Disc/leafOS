/* leafos_wasm.h — the freestanding wasm bridge surface (LEAFOS S3).
 *
 * Contract: docs/LEAFOS.md slice S3. The bridge owns NO behaviour: it is a
 * thin adapter over the FROZEN S2 core API (lk_init arena-carved, lk_tick
 * exactly-one-tick, lk_event incl LK_EV_SWIPE_FLICK, lk_save / lk_load; out:
 * lk_frame 57600 B RGB222, lk_frame_hash FNV-1a, lk_cost via lk_cost_get,
 * lk_frame_stats, c_quantize_frame through lk_draw / scene_color_render).
 * The S1b colour path and the S2 core are read-only inputs — this header
 * and its .c declare nothing they define.
 *
 * Constraints (LEAFOS §3 D2/D3): integer-only, no allocation after the
 * static arena is carved at first init, and no RNG of its own.
 * The export list is minimal on purpose: tick / input in, framebuffer /
 * cost out. Colour-scene + save/load entries exist for the parity gate
 * (tests/leafos-wasm-parity.test.mjs), not for the /kin panel path.
 *
 * Memory model: one static arena (LK_CORE_ARENA_BYTES) carved by lk_init;
 * the colour scenes render into the SAME core work/fb buffers (a full
 * lk_draw on the next tick restores them — the frame is fully redrawn
 * every tick, so sharing is exact). The save blob lives in a 64-byte
 * static scratch the host copies through lk_wasm_blob().
 */
#ifndef LEAFOS_WASM_H
#define LEAFOS_WASM_H

#include <stddef.h>
#include <stdint.h>

/* Default visibility under the toolchain's -fvisibility=hidden: only
 * these entry points leave the module (the minimal export list). */
#if defined(__wasm__) || defined(__wasm32__)
#define LK_WASM_EXPORT __attribute__((visibility("default")))
#else
#define LK_WASM_EXPORT
#endif

/* RGB222 frame geometry (packages/gyrfalcon/include/leafos_gfx_color.h). */
#define LK_WASM_FRAME_BYTES 57600
/* Pre-dither working buffer: 240x240 RGB888 triplets. The emulator renders
 * THIS (what the OS means); the Bayer dither in `fb` exists only for the
 * physical panel, where the dots blend at 1.2 inches. */
#define LK_WASM_WORK_BYTES 172800
#define LK_WASM_FRAME_W 240
#define LK_WASM_FRAME_H 240
/* Save-blob scratch capacity (the LK01 blob is 46 bytes; 64 is headroom). */
#define LK_WASM_BLOB_BYTES 64
/* Pending-input depth: lk_tick drains at most LK_EV_MAX (16) per tick and
 * sets the sticky overflow flag past it — the bridge holds more so the
 * core, not the bridge, owns the drop decision. */
#define LK_WASM_PENDING_MAX 32

#ifdef __cplusplus
extern "C" {
#endif

/* Carve the static arena and init the core on the kin-base profile.
 * Returns 1 on success, 0 when the arena is short (never: the static
 * arena is exactly LK_CORE_ARENA_BYTES). Re-inits cleanly (parity gate
 * re-inits per scene; the panel path inits once). */
LK_WASM_EXPORT int32_t lk_wasm_init(void);

/* Queue one input event for the NEXT tick (type/a/b/c are the lk_event
 * fields verbatim; SWIPE with c == LK_EV_SWIPE_FLICK rides through —
 * the core treats flick as a swipe by design). Past LK_WASM_PENDING_MAX
 * the event is dropped and the core's sticky overflow is set on tick. */
LK_WASM_EXPORT void lk_wasm_event(int32_t type, int32_t a, int32_t b,
                                  int32_t c);

/* Exactly one logical tick over the queued events (none queued => the
 * idle tick). Always redraws and re-costs, like lk_tick. */
LK_WASM_EXPORT void lk_wasm_tick(void);

/* Frame out: byte offset (into linear memory) of the 57600-byte RGB222
 * framebuffer, and its length. The pointer is stable across ticks (the
 * buffers are arena-carved once). */
LK_WASM_EXPORT uint32_t lk_wasm_frame(void);
LK_WASM_EXPORT int32_t lk_wasm_frame_len(void);
LK_WASM_EXPORT uint32_t lk_wasm_work(void);
LK_WASM_EXPORT int32_t lk_wasm_work_len(void);

/* FNV-1a of the current framebuffer, split for i32-only hosts. */
LK_WASM_EXPORT uint32_t lk_wasm_hash_lo(void);
LK_WASM_EXPORT uint32_t lk_wasm_hash_hi(void);

/* Cost + state out (core-tick values; after lk_wasm_color_scene the
 * line/byte/op/pixel getters report that scene's gfx stats instead and
 * the profile-derived getters return -1 — colour scenes carry no
 * lk_cost; the /kin panel path never reads cost in colour mode). */
LK_WASM_EXPORT int32_t lk_wasm_dirty_lines(void);
LK_WASM_EXPORT int32_t lk_wasm_panel_bytes(void);
LK_WASM_EXPORT int32_t lk_wasm_gfx_ops(void);
LK_WASM_EXPORT int32_t lk_wasm_touched_pixels(void);
LK_WASM_EXPORT int32_t lk_wasm_cycles(void);
LK_WASM_EXPORT int32_t lk_wasm_audio_margin(void);
LK_WASM_EXPORT int32_t lk_wasm_power(void);
LK_WASM_EXPORT int32_t lk_wasm_tick_index(void);
LK_WASM_EXPORT int32_t lk_wasm_playing(void);
LK_WASM_EXPORT int32_t lk_wasm_selection(void);
LK_WASM_EXPORT int32_t lk_wasm_screen(void);
LK_WASM_EXPORT void lk_wasm_menu_polar(int32_t on);

/* Host-UI setters (S3 plumbing for the /kin rebuild): state-only writes,
 * never rendering — they touch no tick path and no existing scene's
 * frame bytes, so the native-vs-wasm parity gate is unaffected. Shape is
 * explicit per-token: greppable, hard to misuse, and needing no packing
 * convention across the JS boundary (a packed-RGBA setter would).
 *
 * Screen request: lk_wasm_screen_req(id) delegates to lk_screen_request
 * (screens.c). Valid ids are 0..n_screens-1 (registry rows home 0,
 * library 1, nowplay 2; n_screens = 3 today, LK_MAX_SCREENS = 8 is
 * capacity, not range). Returns 0 on success, -1 when uninitialised
 * or out of range (core untouched — same-screen and out-of-range
 * requests never corrupt state, matching lk_screen_request's early-outs).
 *
 * Design tokens (registry lk_tokens row): each colour setter takes
 * channels in R, G, B, A order, each 0..255 (out-of-range values clamp);
 * alpha is stored verbatim — it is PRE-QUANTISED, the panel path has no
 * RGBA blends (LEAFOS.md §8 F3: alphas/blends are unrepresentable on the
 * 1-bit panel vocabulary). lk_wasm_token_dither(on) normalises nonzero
 * to 1 (dither on) and zero to 0 (dither off). All token setters return
 * void (like lk_wasm_menu_polar); when uninitialised they no-op. */
LK_WASM_EXPORT int32_t lk_wasm_screen_req(int32_t id);
LK_WASM_EXPORT void lk_wasm_token_fg(int32_t r, int32_t g, int32_t b,
                                      int32_t a);
LK_WASM_EXPORT void lk_wasm_token_bg(int32_t r, int32_t g, int32_t b,
                                      int32_t a);
LK_WASM_EXPORT void lk_wasm_token_ac(int32_t r, int32_t g, int32_t b,
                                      int32_t a);
LK_WASM_EXPORT void lk_wasm_token_dither(int32_t on);

/* CD face config (parity-gate entry for the CD scenes): arms op cd_disc
 * with (enable, per-tick BAM16 phase step, BAM16 light azimuth, u8 gain
 * with 128 = 1.0, op flags word, wear seed). State-only, like the token
 * setters: touches no tick path and no existing scene's frame bytes.
 * No-op before init. */
LK_WASM_EXPORT void lk_wasm_cd_config(int32_t enable, int32_t step_bam,
                                       int32_t light_bam, int32_t gain,
                                       int32_t flags, int32_t seed);

/* CD preset: applies one of the device's own motion tuples
 * (0 hover, 1 drift, 2 reverse, 3 showcase) -- rpm, eye rate, detune and the
 * phase lock that turns them into a per-tick step all live in the device.
 * The host asks for a preset BY ID on purpose: a host that recomputed the
 * step would be a second implementation of the lock, and the two would
 * drift (the ADR's "one contract, several implementations" defect).
 * gain is u8 (128 = 1.0), flags is the op word (order/wear/groove/lod),
 * seed is the per-disc wear seed. Unknown id: the core is untouched. */
LK_WASM_EXPORT void lk_wasm_cd_preset(int32_t preset, int32_t gain,
                                      int32_t flags, int32_t seed);

/* Parity-gate entry: render colour scene `idx` (gyrfalcon
 * tests/scenes_color.c order: 0 chart64, 1 pal_blit, 2 text_color,
 * 3 gradients, 4 home) into the shared framebuffer. Returns 0 on
 * success, -1 for an out-of-range index (frame untouched). */
LK_WASM_EXPORT int32_t lk_wasm_color_scene(int32_t idx);

/* Save / load through the static blob scratch: lk_wasm_save snapshots
 * the core into the scratch and returns the bytes written (0 when the
 * scratch is short — never at 64 B); the host copies [blob, +len) out.
 * To restore, the host copies bytes back into [blob, +len) and calls
 * lk_wasm_load(len) (0 success, negative on corrupt — the core keeps
 * old state, same as lk_load). lk_wasm_blob is the scratch offset,
 * lk_wasm_blob_len its capacity. */
LK_WASM_EXPORT int32_t lk_wasm_save(void);
LK_WASM_EXPORT int32_t lk_wasm_load(int32_t len);
LK_WASM_EXPORT uint32_t lk_wasm_blob(void);
LK_WASM_EXPORT int32_t lk_wasm_blob_len(void);

#ifdef __cplusplus
}
#endif

#endif /* LEAFOS_WASM_H */
