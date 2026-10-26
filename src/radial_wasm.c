/* radial_wasm.c — the radial skeleton's wasm bridge (tests only, not published).
 *
 * WHY THIS IS A SECOND MODULE. dist/leafos-core.wasm is the PUBLISHED artefact:
 * its sha256 is pinned by the website and its bytes must equal a fresh build
 * from the committed toolchain (tests/leafos-wasm-parity.test.mjs, the
 * byte-drift gate). Adding a target that the shipped module does not call would
 * change those bytes, and re-pinning is a release decision, not a skeleton
 * commit. So the radial skeleton gets its OWN module, `leafos-radial.wasm`,
 * built from the same core objects plus src/radial.c: the published artefact is
 * untouched and `radial-frame-determinism` still compares a real wasm frame
 * against the native one.
 *
 * It carries its own arena and its own core instance on purpose: wasm_bridge.c
 * owns a file-scope arena whose address is not reachable from another TU, and
 * reaching into it would have meant adding an accessor to a TU that IS in the
 * published module (which moves its bytes, the thing this file exists to
 * avoid). Two cores in one module cannot collide because only one is exported.
 *
 * The text binding shim is 20 lines of the same assembly wasm_bridge.c does
 * (scalars in, `sepia_font_t` out — no struct layout crosses the ABI): it is
 * duplicated here rather than shared so that fixing one cannot silently change
 * the bytes of the published module.
 *
 * Integer only, no heap, no libm, no imports (it links against nothing).
 */
#include "leafos_core.h"
#include "radial.h"

#define RDL_ITEMS LK_RADIAL_ITEM_MAX

static uint8_t g_arena[LK_CORE_ARENA_BYTES];
static lk_core *g_core = 0;
static lk_radial_t g_radial;
static const char *g_labels[RDL_ITEMS];
static sepia_font_t g_font;

int32_t lk_radial_wasm_init(void) {
  int i;
  g_core = lk_init(g_arena, sizeof(g_arena), &LK_PROFILE_KIN_BASE);
  if (g_core == 0)
    return 0;
  for (i = 0; i < RDL_ITEMS; i++)
    g_labels[i] = 0;
  g_font.glyphs = 0;
  g_font.kerns = 0;
  g_font.glyph_count = 0;
  g_font.kern_count = 0;
  g_font.upm = 0;
  g_font.ascender_fu = 0;
  g_font.descender_fu = 0;
  g_font.linegap_fu = 0;
  g_font.pxrange_q8 = 0;
  g_font.bake_px = 0;
  lk_radial_init(&g_radial, LK_RADIAL_ITEM_MIN);
  return 1;
}

void lk_radial_wasm_count(int32_t count) {
  if (g_core == 0)
    return;
  lk_radial_set_count(&g_radial, (int)count);
}

void lk_radial_wasm_em(int32_t em) {
  lk_radial_em(&g_radial, (int)em);
}

void lk_radial_wasm_label_mode(int32_t mode) {
  lk_radial_label_mode(&g_radial, (int)mode);
}

/* slot -> a NUL-terminated C string already in linear memory (or 0 = none). */
void lk_radial_wasm_label(int32_t slot, int32_t ptr) {
  if (slot < 0 || slot >= RDL_ITEMS)
    return;
  g_labels[slot] = ptr == 0 ? 0 : (const char *)(uintptr_t)(uint32_t)ptr;
  if (g_labels[slot] != 0)
    lk_radial_labels(&g_radial, g_labels, RDL_ITEMS);
}

void lk_radial_wasm_index(int32_t glyph) {
  lk_radial_set_index_mode(&g_radial, (int)glyph);
}

int32_t lk_radial_wasm_turn(int32_t detents) {
  return g_core == 0 ? -1 : lk_radial_turn(&g_radial, detents);
}

int32_t lk_radial_wasm_tick(void) {
  return g_core == 0 ? 1 : lk_radial_tick(&g_radial);
}

int32_t lk_radial_wasm_sel(void) { return lk_radial_selection(&g_radial); }

int32_t lk_radial_wasm_angle(void) {
  return (int32_t)lk_radial_angle(&g_radial);
}

int32_t lk_radial_wasm_sector_at(int32_t x, int32_t y) {
  return (int32_t)lk_radial_sector_at(&g_radial, (int)x, (int)y);
}

/* The same composition the native gate runs, in the same order, so the frame
 * hash is comparable: reset, clear to black, draw the bands, quantise with the
 * dither OFF (a dither phase would make the frame a function of x/y too — it
 * is deterministic, but the gate pins ONE exact packer). Returns touched px. */
int32_t lk_radial_wasm_draw(int32_t bands) {
  const lk_rgba black = {0u, 0u, 0u, 255u};
  if (g_core == 0)
    return 0;
  c_dirty_reset(&g_core->cc);
  c_clear(&g_core->cc, black);
  lk_radial_draw(g_core, &g_radial, (unsigned)bands);
  c_quantize_frame(&g_core->cc, 0);
  return g_core->cc.touched_pixels;
}

uint32_t lk_radial_wasm_hash_lo(void) {
  return g_core == 0 ? 0u : (uint32_t)(lk_frame_hash(g_core) & 0xFFFFFFFFu);
}

uint32_t lk_radial_wasm_hash_hi(void) {
  return g_core == 0 ? 0u : (uint32_t)(lk_frame_hash(g_core) >> 32);
}

uint32_t lk_radial_wasm_frame(void) {
  return g_core == 0 ? 0u : (uint32_t)(uintptr_t)g_core->fb;
}

uint32_t lk_radial_wasm_frame_len(void) { return (uint32_t)LK_COLOR_FB_BYTES; }

uint32_t lk_radial_wasm_work(void) {
  return g_core == 0 ? 0u : (uint32_t)(uintptr_t)g_core->cc.work;
}

uint32_t lk_radial_wasm_work_len(void) {
  return (uint32_t)LK_COLOR_WORK_BYTES;
}

/* The first byte past this module's static data: where a host may put the
 * metrics table, the atlas and the label strings. The LINKER's symbol is the
 * one address that provably cannot overlap static state (everything the module
 * owns lives below it) — the same mechanism wasm_bridge.c uses, for the same
 * reason: `work + work_len` is the FRAMEBUFFER, and writing a font there gets
 * it quantised away on the next frame (that is the bug this line fixes: the
 * labels went blank after one draw). The host grows memory if it needs more. */
extern unsigned char __heap_base;

uint32_t lk_radial_wasm_heap_base(void) {
  return (uint32_t)(uintptr_t)&__heap_base;
}

/* ── the font, as scalars (the text wire of docs/GLYPH_RUN.md §4) ───────── */
int32_t lk_radial_wasm_text_bind(int32_t glyphs, int32_t nglyphs, int32_t kerns,
                                 int32_t nkerns, int32_t upm, int32_t ascender,
                                 int32_t descender, int32_t pxrange_q8,
                                 int32_t bake_px, int32_t linegap) {
  if (g_core == 0)
    return -1;
  /* The bridge's own range checks (RANGES ARE REFUSALS, not truncations). */
  if (nglyphs < 0 || nkerns < 0 || upm <= 0 || bake_px <= 0)
    return -1;
  if (nglyphs > 0 && glyphs == 0)
    return -1;
  if (nkerns > 0 && kerns == 0)
    return -1;
  if (ascender < -32768 || ascender > 32767 || descender < -32768 ||
      descender > 32767 || linegap < -32768 || linegap > 32767 ||
      pxrange_q8 < -32768 || pxrange_q8 > 32767 || bake_px > 255)
    return -1;
  g_font.glyphs = (const sepia_glyph_t *)(const void *)(uintptr_t)(uint32_t)glyphs;
  g_font.kerns = (const sepia_kern_t *)(const void *)(uintptr_t)(uint32_t)kerns;
  g_font.glyph_count = (uint16_t)nglyphs;
  g_font.kern_count = (uint16_t)nkerns;
  g_font.upm = (uint16_t)upm;
  g_font.ascender_fu = (int16_t)ascender;
  g_font.descender_fu = (int16_t)descender;
  g_font.linegap_fu = (int16_t)linegap;
  g_font.pxrange_q8 = (int16_t)pxrange_q8;
  g_font.bake_px = (uint8_t)bake_px;
  lk_text_bind_metrics(g_core, &g_font);
  return 0;
}

int32_t lk_radial_wasm_atlas_bind(int32_t ptr, int32_t w, int32_t h) {
  if (g_core == 0)
    return -1;
  if (ptr == 0)
    return lk_text_bind_atlas(g_core, 0, 0, 0) != 0 ? 0 : -1;
  return lk_text_bind_atlas(
             g_core, (const uint8_t *)(const void *)(uintptr_t)(uint32_t)ptr,
             (int)w, (int)h)
             ? 0
             : -1;
}
