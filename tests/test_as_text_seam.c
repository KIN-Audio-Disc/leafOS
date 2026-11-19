/* test_as_text_seam.c — the fixture writer, wire oracle and replay verifier
 * for the SETTINGS text-seam parity gate.
 *
 * WRITE MODE (default): drive the REAL C page (src/screens/settings/page.c,
 * through lk_draw) on a deterministic core with bound metrics/atlas, fixed
 * tokens, no pack mount and no cover. The sketch capture door records every
 * closed segment; this binary INTERPRETS those bytes op by op and writes
 * STRUCTURED records (scalar fields + named blobs) into the packed input. It
 * never copies a frame, an opcode, a CRC or a payload range into that input.
 *
 * WIRE MODE: `test_as_text_seam wire <dir>` writes the generated pin emitter's
 * bytes for one font_face and one text_angle. The node test confirms the AS
 * emitters produce the same frame, including field order and CRC.
 *
 * VERIFY MODE: `test_as_text_seam verify <dir>` compares the C and AS op
 * streams, replays both on fresh cores and compares lk_frame_hash.
 *
 * Host code: libc is fine; this binary is never linked into the core module. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "gyrfalcon.h"       /* gfx_hash_frame */
#include "gyrfalcon_color.h" /* c_init, c_quantize_frame, LK_COLOR_* */
#include "gyrfalcon_ops.h"   /* gfx_op_begin, generated emitters, gfx_exec_frame */
#include "leafos_core.h"
#include "leafos_sketch.h"

#define CAPTURE_BYTES 32768u
#define INPUT_BYTES 4096u
#define HEADER_BYTES 12u
#define MAX_RECORDS 256

/* The packed record tags, mirrored in as/screens/settings/state.ts. */
enum {
  TAG_PEN_FILL = 1, TAG_PEN_RGB, TAG_PEN_ALPHA, TAG_PEN_RECT, TAG_PEN_DISC,
  TAG_FLUSH, TAG_COVERAGE, TAG_FACE, TAG_RUN, TAG_RUN_ANGLE
};

static uint8_t g_arena[LK_CORE_ARENA_BYTES];
static uint8_t g_capture[CAPTURE_BYTES];
static uint8_t g_input[INPUT_BYTES];
static uint8_t g_stream_c[CAPTURE_BYTES];
static uint8_t g_stream_as[CAPTURE_BYTES];
static size_t g_off = HEADER_BYTES;
static uint32_t g_records;
static uint32_t g_rows, g_faces, g_runs, g_angled;
static int g_failures;

#define CHECK(cond, ...)                                                       \
  do {                                                                         \
    if (!(cond)) {                                                             \
      g_failures++;                                                            \
      printf("CHECK FAILED: ");                                                \
      printf(__VA_ARGS__);                                                     \
      printf("\n");                                                            \
    }                                                                          \
  } while (0)

static void path(char *dst, size_t cap, const char *dir, const char *name) {
  size_t n = strlen(dir);
  if (n > 0 && dir[n - 1] == '/') n--;
  if (n + 1 + strlen(name) + 1 > cap) {
    printf("CHECK FAILED: fixture path too long\n");
    g_failures++;
    dst[0] = '\0';
    return;
  }
  memcpy(dst, dir, n);
  dst[n] = '/';
  strcpy(dst + n + 1, name);
}

static void put8(uint8_t *b, size_t off, uint32_t v) { b[off] = (uint8_t)v; }

static void put16(uint8_t *b, size_t off, uint32_t v) {
  b[off] = (uint8_t)v;
  b[off + 1u] = (uint8_t)(v >> 8);
}

static size_t read_file(const char *name, uint8_t *dst, size_t cap) {
  FILE *f = fopen(name, "rb");
  size_t n;
  if (f == 0) {
    printf("CHECK FAILED: cannot open %s\n", name);
    g_failures++;
    return 0u;
  }
  n = fread(dst, 1u, cap, f);
  if (ferror(f) != 0) {
    printf("CHECK FAILED: reading %s\n", name);
    g_failures++;
  }
  fclose(f);
  return n;
}

static int write_file(const char *name, const uint8_t *src, size_t n) {
  FILE *f = fopen(name, "wb");
  if (f == 0) {
    printf("CHECK FAILED: cannot write %s\n", name);
    g_failures++;
    return 0;
  }
  if (n != 0u && fwrite(src, 1u, n, f) != n) {
    printf("CHECK FAILED: short write to %s\n", name);
    g_failures++;
    fclose(f);
    return 0;
  }
  fclose(f);
  return 1;
}

/* ── the bound face (the same synthetic atlas the text gates use) ────────── */

#define ATLAS_W 64
#define ATLAS_H 64

static uint8_t g_atlas[ATLAS_W * ATLAS_H * 3];
static sepia_glyph_t g_glyphs[24];
static sepia_font_t g_font;
static const int16_t k_adv[24][3] = {
    {0x20, 219, 0},  {0x2F, 373, -715}, {0x30, 615, -704}, {0x31, 615, -704},
    {0x32, 615, -704}, {0x33, 615, -704}, {0x34, 615, -704},
    {0x35, 615, -704}, {0x36, 615, -704}, {0x37, 615, -704},
    {0x38, 615, -704}, {0x39, 615, -704}, {0x3A, 192, -389},
    {0x41, 635, -715}, {0x44, 687, -715}, {0x45, 603, -715},
    {0x47, 729, -715}, {0x49, 225, -715}, {0x4C, 549, -715},
    {0x4E, 703, -715}, {0x50, 605, -715}, {0x53, 616, -715},
    {0x55, 680, -715}, {0x59, 618, -715},
};

static void font_build(void) {
  int x, y, i;
  for (y = 0; y < ATLAS_H; y++) {
    for (x = 0; x < ATLAS_W; x++) {
      size_t p = ((size_t)y * ATLAS_W + (size_t)x) * 3u;
      int cx = (x & 31) * 2 + 1 - 32;
      int cy = (y & 31) * 2 + 1 - 32;
      int v = 128 - ((cx * cx + cy * cy - 18 * 18) / 72) * 32;
      if (v < 0) v = 0;
      if (v > 255) v = 255;
      g_atlas[p] = g_atlas[p + 1u] = g_atlas[p + 2u] = (uint8_t)v;
    }
  }
  for (i = 0; i < 24; i++) {
    sepia_glyph_t *g = &g_glyphs[i];
    g->codepoint = (uint16_t)k_adv[i][0];
    g->adv_fu = k_adv[i][1];
    g->bear_x_fu = 0;
    g->bear_y_fu = k_adv[i][2];
    g->atlas_x = 0;
    g->atlas_y = 0;
    g->w_px = 32;
    g->h_px = 32;
    g->atlas_index = (uint16_t)(i + 1);
    g->flags = (uint8_t)(i == 0 ? 0u : 1u);
    g->reserved = 0u;
  }
  g_font.glyphs = g_glyphs;
  g_font.glyph_count = 24u;
  g_font.kerns = 0;
  g_font.kern_count = 0u;
  g_font.upm = 1000;
  g_font.ascender_fu = 958;
  g_font.descender_fu = -242;
  g_font.linegap_fu = 0;
  g_font.pxrange_q8 = 1024;
  g_font.bake_px = 32;
  g_font.reserved[0] = g_font.reserved[1] = g_font.reserved[2] = 0;
}

/* ── capture → structured fields ─────────────────────────────────────────── */

static uint16_t le16(const uint8_t *b) {
  return (uint16_t)((uint16_t)b[0] | ((uint16_t)b[1] << 8));
}

static int16_t lei16(const uint8_t *b) { return (int16_t)le16(b); }

static void record8(uint8_t tag) {
  CHECK(g_records < MAX_RECORDS && g_off < INPUT_BYTES, "packed input capacity");
  if (g_records >= MAX_RECORDS || g_off >= INPUT_BYTES) return;
  g_input[g_off++] = tag;
  g_records++;
}

/* One op from a CLOSED segment. Only the vocabulary this page may emit is
 * accepted: a new opcode is a CHECK failure, never a skipped byte. Field
 * offsets are the pin's ops.json order, interpreted one field at a time. */
static size_t record_op(const uint8_t *frame, size_t i, size_t n) {
  uint8_t op;
  uint32_t nb;
  size_t need;
  if (i >= n) {
    CHECK(0, "op starts past the end of a segment");
    return n + 1u;
  }
  op = frame[i];
  if (op == 0x47u) { /* fill: u16 colour */
    need = 3u;
    if (i + need > n) return n + 1u;
    record8(TAG_PEN_FILL);
    put16(g_input, g_off, (uint32_t)le16(frame + i + 1u));
    g_off += 2u;
  } else if (op == 0x53u) { /* pen_rgb888: which, r, g, b */
    need = 5u;
    if (i + need > n) return n + 1u;
    record8(TAG_PEN_RGB);
    for (nb = 1u; nb < 5u; nb++) g_input[g_off++] = frame[i + nb];
  } else if (op == 0x50u) { /* pen_alpha */
    need = 2u;
    if (i + need > n) return n + 1u;
    record8(TAG_PEN_ALPHA);
    g_input[g_off++] = frame[i + 1u];
  } else if (op == 0x51u) { /* pen_rect: i16 x,y; u16 w,h */
    need = 9u;
    if (i + need > n) return n + 1u;
    record8(TAG_PEN_RECT);
    put16(g_input, g_off, (uint32_t)(uint16_t)lei16(frame + i + 1u)); g_off += 2u;
    put16(g_input, g_off, (uint32_t)(uint16_t)lei16(frame + i + 3u)); g_off += 2u;
    put16(g_input, g_off, (uint32_t)le16(frame + i + 5u)); g_off += 2u;
    put16(g_input, g_off, (uint32_t)le16(frame + i + 7u)); g_off += 2u;
  } else if (op == 0x52u) { /* pen_disc: i16 cx,cy; u16 r */
    need = 7u;
    if (i + need > n) return n + 1u;
    record8(TAG_PEN_DISC);
    put16(g_input, g_off, (uint32_t)(uint16_t)lei16(frame + i + 1u)); g_off += 2u;
    put16(g_input, g_off, (uint32_t)(uint16_t)lei16(frame + i + 3u)); g_off += 2u;
    put16(g_input, g_off, (uint32_t)le16(frame + i + 5u)); g_off += 2u;
  } else if (op == 0xC8u) { /* coverage row: x,y,w,h,stride,n,ink,cov[n] */
    if (i + 17u > n) return n + 1u;
    nb = le16(frame + i + 11u);
    need = 17u + nb;
    if (i + need > n) return n + 1u;
    record8(TAG_COVERAGE);
    put16(g_input, g_off, (uint32_t)(uint16_t)lei16(frame + i + 1u)); g_off += 2u;
    put16(g_input, g_off, (uint32_t)(uint16_t)lei16(frame + i + 3u)); g_off += 2u;
    put16(g_input, g_off, (uint32_t)le16(frame + i + 5u)); g_off += 2u;
    put16(g_input, g_off, (uint32_t)le16(frame + i + 7u)); g_off += 2u;
    put16(g_input, g_off, (uint32_t)le16(frame + i + 9u)); g_off += 2u;
    put16(g_input, g_off, nb); g_off += 2u;
    for (nb = 13u; nb < 17u; nb++) g_input[g_off++] = frame[i + nb];
    for (nb = 0u; nb < (uint32_t)le16(frame + i + 11u); nb++)
      g_input[g_off++] = frame[i + 17u + nb];
    g_rows++;
  } else if (op == 0x84u) { /* font_face: font,flags,weight,fallback,n,name[n] */
    if (i + 7u > n) return n + 1u;
    nb = frame[i + 6u];
    need = 7u + nb;
    if (i + need > n) return n + 1u;
    record8(TAG_FACE);
    g_input[g_off++] = frame[i + 1u];
    g_input[g_off++] = frame[i + 2u];
    put16(g_input, g_off, (uint32_t)le16(frame + i + 3u)); g_off += 2u;
    g_input[g_off++] = frame[i + 5u];
    g_input[g_off++] = (uint8_t)nb;
    for (nb = 0u; nb < frame[i + 6u]; nb++) g_input[g_off++] = frame[i + 7u + nb];
    g_faces++;
  } else if (op == 0x06u || op == 0xC2u) { /* text intent, upright or rotated */
    const size_t fixed = (op == 0x06u) ? 10u : 12u;
    const size_t n_at = fixed - 1u;
    if (i + fixed > n) return n + 1u;
    nb = frame[i + n_at];
    need = fixed + nb;
    if (i + need > n) return n + 1u;
    record8(op == 0x06u ? TAG_RUN : TAG_RUN_ANGLE);
    put16(g_input, g_off, (uint32_t)(uint16_t)lei16(frame + i + 1u)); g_off += 2u;
    put16(g_input, g_off, (uint32_t)(uint16_t)lei16(frame + i + 3u)); g_off += 2u;
    g_input[g_off++] = frame[i + 5u]; /* font */
    g_input[g_off++] = frame[i + 6u]; /* size */
    put16(g_input, g_off, (uint32_t)le16(frame + i + 7u)); g_off += 2u;
    if (op == 0xC2u) {
      put16(g_input, g_off, (uint32_t)(uint16_t)lei16(frame + i + 9u)); g_off += 2u;
      g_angled++;
    } else {
      g_runs++;
    }
    g_input[g_off++] = (uint8_t)nb;
    for (nb = 0u; nb < frame[i + n_at]; nb++)
      g_input[g_off++] = frame[i + fixed + nb];
  } else {
    CHECK(0, "unexpected opcode 0x%02x in the C capture", (unsigned)op);
    return n + 1u;
  }
  return need;
}

static uint16_t frame_crc(const uint8_t *p, size_t n) {
  uint32_t sum = 0xffffu;
  size_t i, bit;
  for (i = 0u; i < n; i++) {
    sum ^= (uint32_t)p[i] << 8;
    for (bit = 0u; bit < 8u; bit++)
      sum = (sum & 0x8000u) != 0u ? ((sum << 1) ^ 0x1021u) & 0xffffu
                                  : (sum << 1) & 0xffffu;
  }
  return (uint16_t)sum;
}

/* The capture door's record is [u16 length][frame]. One FLUSH field per
 * segment keeps the AS writer on the C page's exact segment boundaries. */
static void encode_capture(const uint8_t *buf, size_t len) {
  size_t off = 0u;
  uint32_t segments = 0u;
  while (off + 2u <= len) {
    size_t n = (size_t)buf[off] | ((size_t)buf[off + 1u] << 8);
    const uint8_t *f;
    size_t i;
    if (n < 9u || off + 2u + n > len) {
      CHECK(0, "malformed capture segment at %u", (unsigned)off);
      return;
    }
    f = buf + off + 2u;
    CHECK(f[0] == 2u && f[1] == (uint8_t)segments,
          "captured frame header carries version 2 and seq %u", segments);
    i = 6u;
    while (i < n && f[i] != 0u) {
      size_t used = record_op(f, i, n);
      if (used == 0u || i + used > n) {
        CHECK(0, "op decode overran segment %u", segments);
        return;
      }
      i += used;
    }
    CHECK(i + 3u == n && f[i] == 0u,
          "segment %u ends with one END_FRAME", segments);
    CHECK(le16(f + i + 1u) == frame_crc(f + 6u, i - 6u),
          "segment %u checksum matches the C wire", segments);
    record8(TAG_FLUSH);
    off += 2u + n;
    segments++;
  }
  CHECK(off == len && segments > 0u, "the whole capture was decoded");
  printf("CAPTURE segments=%u rows=%u faces=%u runs=%u angled=%u\n",
         segments, g_rows, g_faces, g_runs, g_angled);
  CHECK(g_rows > 0u && g_faces == 1u && g_runs > 0u && g_angled == 0u,
        "the fixture carries coverage rows, one face and upright runs only");
}

/* ── write mode ──────────────────────────────────────────────────────────── */

static void make_fixture(const char *dir) {
  lk_core *c;
  char inputs_path[1024];
  char ops_path[1024];
  size_t n;
  const char *name;

  memset(g_arena, 0, sizeof(g_arena));
  memset(g_capture, 0, sizeof(g_capture));
  memset(g_input, 0, sizeof(g_input));
  g_off = HEADER_BYTES;
  g_records = g_rows = g_faces = g_runs = g_angled = 0u;
  font_build();

  c = lk_init(g_arena, sizeof(g_arena), 0);
  CHECK(c != 0, "the core inits");
  if (c == 0) return;
  /* Bound metrics and atlas: an unbound core lays out no runs, so the text
   * seam and its coverage rows would not be in the capture at all. */
  lk_text_bind_metrics(c, &g_font);
  CHECK(lk_text_bind_atlas(c, g_atlas, ATLAS_W, ATLAS_H) != 0,
        "the synthetic face binds");
  lk_screen_request(c, (uint8_t)LK_SCREEN_SETTINGS);
  name = c->reg.screens[c->screen].name;
  CHECK(strcmp(name, "settings") == 0, "the known screen name is SETTINGS");
  c->reg.tokens.fg_r = 238u; c->reg.tokens.fg_g = 238u; c->reg.tokens.fg_b = 242u;
  c->reg.tokens.bg_r = 16u;  c->reg.tokens.bg_g = 20u;  c->reg.tokens.bg_b = 32u;
  c->reg.tokens.ac_r = 80u;  c->reg.tokens.ac_g = 140u; c->reg.tokens.ac_b = 255u;
  c->reg.layers[2].visible = 1u;
  c->menu_polar = 1u;
  c->reg.layers[3].visible = 0u;
  c->scrim_touch = 0u;
  /* No mount and no cover: the medallion's placeholder ops are the only
   * centre-composer ops, and the name line is above the scrim. */
  c->cover_src = 0;
  c->cover_stride = 0;
  c->cover_h = 0;

  CHECK(lk_sketch_capture_set(c, g_capture, sizeof(g_capture)) == GFX_OP_OK,
        "the capture door installs at a segment boundary");
  lk_draw(c);
  n = lk_sketch_capture_len(c);
  CHECK(n != 0u && n < CAPTURE_BYTES, "the page closed captured segments: %u B",
        (unsigned)n);
  CHECK(lk_sketch_capture_overflow(c) == 0, "the capture door did not overflow");
  encode_capture(g_capture, n);

  CHECK(g_off <= INPUT_BYTES, "packed input fits in %u B (used %u)",
        INPUT_BYTES, (unsigned)g_off);
  put8(g_input, 0u, 0x54u);
  put8(g_input, 1u, 1u);
  put16(g_input, 2u, g_records);
  memcpy(g_input + 4u, "SETTINGS", 8u);

  path(inputs_path, sizeof(inputs_path), dir, "inputs.bin");
  path(ops_path, sizeof(ops_path), dir, "c_ops.bin");
  write_file(inputs_path, g_input, g_off);
  write_file(ops_path, g_capture, n);
  printf("FIXTURE inputs=%u c_ops=%u records=%u\n", (unsigned)g_off,
         (unsigned)n, g_records);
}

/* ── wire oracle: the generated C emitter owns the field order ────────────── */

static void wire_oracle(const char *dir) {
  uint8_t frame[256];
  gfx_op_writer w;
  static const uint8_t name[] = "FONT!";
  static const uint8_t utf8[4] = {0x41u, 0xC3u, 0xA9u, 0x7Fu};
  char out[1024];
  size_t len;

  CHECK(gfx_op_begin(&w, frame, sizeof(frame), 0u) == GFX_OP_OK,
        "the generated writer opens at seq 0");
  CHECK(gfx_emit_font_face(&w, 7u, 3u, 513u, 0xFEu, 5u, name) == GFX_OP_OK,
        "font_face emits");
  CHECK(gfx_emit_text_angle(&w, (int16_t)(-1234), (int16_t)5678, 7u, 9u,
                            0xABCDu, (int16_t)(-16384), 4u, utf8) == GFX_OP_OK,
        "text_angle emits");
  CHECK(gfx_op_end(&w) == GFX_OP_OK, "the oracle frame closes");
  len = gfx_op_frame_len(&w);
  /* Same shape as the capture door and the AS writer's `out`: a u16 length
   * before the closed frame, so node can compare the whole file verbatim. */
  memmove(frame + 2u, frame, len);
  frame[0] = (uint8_t)(len & 0xFFu);
  frame[1] = (uint8_t)(len >> 8);
  path(out, sizeof(out), dir, "wire.bin");
  write_file(out, frame, len + 2u);
  printf("WIRE bytes=%u\n", (unsigned)(len + 2u));
}

/* ── verify mode: both streams on two identical fresh cores ──────────────── */

static uint64_t replay(const uint8_t *stream, size_t len) {
  uint8_t arena[LK_CORE_ARENA_BYTES];
  lk_core *c;
  size_t off = 0u;
  int segments = 0;

  memset(arena, 0, sizeof(arena));
  c = lk_init(arena, sizeof(arena), 0);
  if (c == 0) return 0u;
  memset(c->work, 0, (size_t)LK_COLOR_WORK_BYTES);
  memset(c->fb, 0, (size_t)LK_COLOR_FB_BYTES);
  c_init(&c->cc, c->work, c->fb, LK_COLOR_W, LK_COLOR_H);

  while (off + 2u <= len) {
    size_t n = (size_t)stream[off] | ((size_t)stream[off + 1u] << 8);
    gfx_exec_result r;
    if (n == 0u || off + 2u + n > len) {
      CHECK(0, "malformed capture stream at %u", (unsigned)off);
      break;
    }
    r = gfx_exec_frame(&c->cc, stream + off + 2u, n);
    if (r.status != GFX_EXEC_OK) {
      CHECK(0, "exec status %d at segment %d", (int)r.status, segments);
    }
    off += 2u + n;
    segments++;
  }
  CHECK(off == len && segments > 0, "the whole stream was %d segments", segments);
  c_quantize_frame(&c->cc, 0);
  return lk_frame_hash(c);
}

static void verify(const char *dir) {
  char c_path[1024];
  char as_path[1024];
  size_t nc, na, i;
  int identical;
  uint64_t hc, ha;

  path(c_path, sizeof(c_path), dir, "c_ops.bin");
  path(as_path, sizeof(as_path), dir, "as_ops.bin");
  nc = read_file(c_path, g_stream_c, sizeof(g_stream_c));
  na = read_file(as_path, g_stream_as, sizeof(g_stream_as));
  identical = (nc == na);
  if (identical) {
    for (i = 0u; i < nc; i++) {
      if (g_stream_c[i] != g_stream_as[i]) { identical = 0; break; }
    }
  }
  if (!identical) {
    printf("CHECK FAILED: op bytes differ (c=%u as=%u)\n", (unsigned)nc,
           (unsigned)na);
    g_failures++;
  }
  hc = replay(g_stream_c, nc);
  ha = replay(g_stream_as, na);
  if (hc != ha) {
    printf("CHECK FAILED: frame hash differs c=%016llx as=%016llx\n",
           (unsigned long long)hc, (unsigned long long)ha);
    g_failures++;
  }
  printf("VERIFY identical=%d hash_equal=%d c_hash=%016llx as_hash=%016llx\n",
         identical, hc == ha, (unsigned long long)hc, (unsigned long long)ha);
  printf("TEXT_PARITY identical=%d hash_equal=%d\n",
         identical != 0 && g_failures == 0, hc == ha);
}

int main(int argc, char **argv) {
  if (argc >= 2 && strcmp(argv[1], "verify") == 0) {
    if (argc < 3) {
      printf("usage: test_as_text_seam verify <dir>\n");
      return 2;
    }
    verify(argv[2]);
    return g_failures == 0 ? 0 : 1;
  }
  if (argc >= 2 && strcmp(argv[1], "wire") == 0) {
    if (argc < 3) {
      printf("usage: test_as_text_seam wire <dir>\n");
      return 2;
    }
    wire_oracle(argv[2]);
    return g_failures == 0 ? 0 : 1;
  }
  if (argc < 2) {
    printf("usage: test_as_text_seam <dir>\n");
    return 2;
  }
  make_fixture(argv[1]);
  return g_failures == 0 ? 0 : 1;
}
