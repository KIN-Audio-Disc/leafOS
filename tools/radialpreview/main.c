/* main.c — radialpreview: look at the pie menu with your own eyes.
 *
 * Host-only (tools/README.md rule 1: never linked into firmware; libc is fine
 * here). It renders the radial skeleton (src/radial.c, docs/RADIAL_OS.md §3)
 * through the REAL text path — a generated `sepia_metrics.h` and its
 * `atlas.rgb` — and writes 240x240 P6 PPM frames plus one contact sheet, so a
 * human can see whether the sectors are even, the labels collide, the selection
 * is obvious and the text sits inside its band. No PNG library: PPM is a header
 * and raw bytes.
 *
 * It is NOT a test. The gates are tests/test_radial.c; this tool exists because
 * "the hash matches" is not the same claim as "the pie looks like a pie". Every
 * frame prints its hash and its wall-clock cost beside the picture, so a
 * reviewer has both.
 *
 *   radialpreview --metrics out/book/sepia_metrics.h --atlas out/book/atlas.rgb \
 *                 --out /tmp/radial
 *
 * writes /tmp/radial-sheet.ppm (5 x 3 frames) and /tmp/radial-<name>.ppm per
 * frame. Convert with anything; nothing here depends on the converter.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "gyrfalcon_color.h"
#include "leafos_core.h"
#include "radial.h"

#define MAX_GLYPHS 4096
#define MAX_KERNS 65536

static uint8_t g_arena[LK_CORE_ARENA_BYTES];
static sepia_glyph_t g_glyphs[MAX_GLYPHS];
static sepia_kern_t g_kerns[MAX_KERNS];
static sepia_font_t g_font;
static uint8_t *g_rgb;

/* The sheet: 5 x 3 frames of 240x240, RGB888. Static: 2.6 MB is nothing on a
 * host and this tool never runs on the device. */
#define SHEET_COLS 5
#define SHEET_ROWS 3
static uint8_t g_sheet[SHEET_COLS * LK_COLOR_W * SHEET_ROWS * LK_COLOR_H * 3];

/* The menu a ring of n items shows: short words, so the geometry is the thing
 * under test and not the vocabulary. */
static const char *const g_labels[LK_RADIAL_ITEM_MAX] = {
    "play", "mix",  "crate", "art",  "radio", "core", "eq",  "sleep",
    "love", "tags", "next",  "rate", "scan",  "info", "time", "menu"};

static int fail(const char *what) {
  fprintf(stderr, "radialpreview: %s\n", what);
  return 1;
}

/* ── the metrics parser (the artefact's row format, read by a second reader) ─ */
static int next_token(const char **p, char *out, size_t cap) {
  const char *s = *p;
  size_t n = 0;
  while (*s == ' ' || *s == ',' || *s == '\t')
    s++;
  if (*s == '\0' || *s == '}' || *s == '{')
    return 0;
  while (*s != '\0' && *s != ',' && *s != '}' && n + 1 < cap)
    out[n++] = *s++;
  while (n > 0 && (out[n - 1] == ' ' || out[n - 1] == '\t'))
    n--;
  out[n] = '\0';
  *p = s;
  return n > 0;
}

static long tok_num(const char *t) {
  if (t[0] == '0' && (t[1] == 'x' || t[1] == 'X'))
    return (long)strtol(t + 2, 0, 16);
  return strtol(t, 0, 10);
}

static int parse_metrics(const char *path) {
  static char text[1 << 20];
  FILE *f = fopen(path, "rb");
  size_t n;
  char *line;
  char *save_line = 0;
  int nglyph = 0, nkern = 0, in_face = 0, nface = 0;
  int face[11];
  char tok[16][32];
  if (f == 0)
    return -1;
  n = fread(text, 1, sizeof(text) - 1, f);
  fclose(f);
  text[n] = '\0';
  for (line = strtok_r(text, "\n", &save_line); line != 0;
       line = strtok_r(0, "\n", &save_line)) {
    int nt = 0;
    const char *p;
    if (in_face) {
      /* Between `const sepia_font_t sepia_font_x = {` and its `};`: the numbers
       * in order, with pointer members (they name an array) and comments
       * stripped. The reserved tail is a braced triple of zeros. */
      char buf[96];
      const char *q = strstr(line, "/*");
      size_t len = q != 0 ? (size_t)(q - line) : strlen(line);
      size_t k = 0, i;
      if (len >= sizeof(buf))
        len = sizeof(buf) - 1;
      for (i = 0; i < len; i++)
        if (line[i] != ' ' && line[i] != '\t')
          buf[k++] = line[i];
      buf[k] = '\0';
      if (strstr(buf, "};") != 0)
        in_face = 0;
      if (strchr(buf, '_') == 0) {
        char *t;
        char *st = 0;
        for (t = strtok_r(buf, "{},;", &st); t != 0;
             t = strtok_r(0, "{},;", &st)) {
          if (nface < 11 && (t[0] == '-' || (t[0] >= '0' && t[0] <= '9')))
            face[nface++] = (int)strtol(t, 0, 10);
        }
      } else if (strstr(buf, "};") != 0) {
        in_face = 0;
      }
      continue;
    }
    if (strstr(line, "const sepia_font_t sepia_font_") != 0 &&
        strstr(line, "= {") != 0) {
      in_face = 1;
      continue;
    }
    if (strncmp(line, "  { 0x", 6) != 0)
      continue;
    p = line + 3;
    while (nt < 16 && next_token(&p, tok[nt], sizeof(tok[nt])))
      nt += 1;
    if (nt == 11 && nglyph < MAX_GLYPHS) {
      sepia_glyph_t *g = &g_glyphs[nglyph++];
      g->codepoint = (uint16_t)tok_num(tok[0]);
      g->adv_fu = (int16_t)tok_num(tok[1]);
      g->bear_x_fu = (int16_t)tok_num(tok[2]);
      g->bear_y_fu = (int16_t)tok_num(tok[3]);
      g->atlas_x = (uint8_t)tok_num(tok[4]);
      g->atlas_y = (uint8_t)tok_num(tok[5]);
      g->w_px = (uint8_t)tok_num(tok[6]);
      g->h_px = (uint8_t)tok_num(tok[7]);
      g->atlas_index = (uint16_t)tok_num(tok[8]);
      g->flags = (uint8_t)tok_num(tok[9]);
      g->reserved = (uint8_t)tok_num(tok[10]);
    } else if (nt == 3 && nkern < MAX_KERNS) {
      g_kerns[nkern].left_cp = (uint16_t)tok_num(tok[0]);
      g_kerns[nkern].right_cp = (uint16_t)tok_num(tok[1]);
      g_kerns[nkern].kern_fu = (int16_t)tok_num(tok[2]);
      nkern += 1;
    }
  }
  if (nglyph <= 0 || nface != 11)
    return -1;
  g_font.glyphs = g_glyphs;
  g_font.kerns = nkern > 0 ? g_kerns : 0;
  g_font.glyph_count = (uint32_t)nglyph;
  g_font.kern_count = (uint32_t)nkern;
  g_font.upm = face[2];
  g_font.ascender_fu = face[3];
  g_font.descender_fu = face[4];
  g_font.linegap_fu = face[5];
  g_font.pxrange_q8 = face[6];
  g_font.bake_px = (uint8_t)face[7];
  g_font.reserved[0] = g_font.reserved[1] = g_font.reserved[2] = 0;
  return nglyph;
}

static uint8_t *read_file(const char *path, long *len) {
  FILE *f = fopen(path, "rb");
  long n;
  uint8_t *p;
  if (f == 0)
    return 0;
  fseek(f, 0, SEEK_END);
  n = ftell(f);
  fseek(f, 0, SEEK_SET);
  p = (uint8_t *)malloc((size_t)n);
  if (p == 0 || fread(p, 1, (size_t)n, f) != (size_t)n) {
    fclose(f);
    free(p);
    return 0;
  }
  fclose(f);
  *len = n;
  return p;
}

static uint64_t fnv1a(const uint8_t *p, size_t n) {
  uint64_t h = 14695981039346656037ull;
  size_t i;
  for (i = 0; i < n; i++) {
    h ^= (uint64_t)p[i];
    h *= 1099511628211ull;
  }
  return h;
}

static int write_ppm(const char *path, const uint8_t *rgb, int w, int h) {
  FILE *f = fopen(path, "wb");
  if (f == 0)
    return -1;
  fprintf(f, "P6\n%d %d\n255\n", w, h);
  if (fwrite(rgb, 1, (size_t)w * (size_t)h * 3u, f) !=
      (size_t)w * (size_t)h * 3u) {
    fclose(f);
    return -1;
  }
  fclose(f);
  return 0;
}

static double now_ms(void) {
  struct timespec ts;
  timespec_get(&ts, TIME_UTC);
  return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1000000.0;
}

/* ── one frame ─────────────────────────────────────────────────────────── */
typedef struct {
  const char *name;
  int n;
  int em;
  int label_mode;
  int index;    /* >= 0: index mode showing this item's initial */
  int detents;  /* detents applied before drawing */
  int ticks;    /* damp ticks after them (0 = settle fully) */
  int bands;
} frame_t;

/* The chord of one sector at radius `rm`, rounded: 2*rm*sin(pi/n), with the
 * sine from the renderer's single trigonometric authority. */
static int chord_at(int rm, int n) {
  int32_t s, c;
  lk_bam_sincos((int)((LK_TURN / 2) / (int32_t)n), &s, &c);
  return (int)(((int64_t)2 * rm * s + 32768) >> 16);
}

static int g_sheet_slot = 0;

static void draw_frame(lk_core *c, const frame_t *f) {
  lk_radial_t r;
  double t0, t1;
  uint64_t h;
  int i, ink = 0, out_band = 0, out_ap = 0, x, y;
  int minr2 = 1 << 30, maxr2 = 0;
  int spill = 0, maxw = 0, lr_min = 1 << 30, lr_max = 0;

  lk_radial_init(&r, f->n);
  lk_radial_labels(&r, g_labels, LK_RADIAL_ITEM_MAX);
  lk_radial_em(&r, f->em);
  lk_radial_label_mode(&r, f->label_mode);
  for (i = 0; i < 4096 && lk_radial_tick(&r) == 0; i++)
    ;
  if (f->detents != 0)
    (void)lk_radial_turn(&r, f->detents);
  if (f->ticks > 0) {
    for (i = 0; i < f->ticks; i++)
      (void)lk_radial_tick(&r);
  } else {
    for (i = 0; i < 4096 && lk_radial_tick(&r) == 0; i++)
      ;
  }
  lk_radial_set_index_mode(&r, f->index);

  /* Do the labels collide? Draw each label ALONE on a clean plane and count the
   * pixels that land in a NEIGHBOUR's wedge (lk_radial_sector_at is the
   * renderer's own partition, so "spill" is exactly "this label is standing in
   * another sector's space"). Also record the widest label in pixels, so the
   * fit is a number against the chord it has to live in. This runs BEFORE the
   * frame is drawn: it clears the plane n times. */
  for (i = 0; i < f->n; i++) {
    int x0 = 99999, x1 = -99999;
    c_dirty_reset(&c->cc);
    c_clear(&c->cc, (lk_rgba){0u, 0u, 0u, 255u});
    if (lk_radial_index_mode(&r) >= 0 || lk_radial_draw_label(c, &r, i) <= 0)
      continue;
    for (y = 0; y < LK_COLOR_H; y++) {
      for (x = 0; x < LK_COLOR_W; x++) {
        const uint8_t *p =
            c->cc.work + ((size_t)y * LK_COLOR_STRIDE + (size_t)x) * 3u;
        if (p[0] == 0u && p[1] == 0u && p[2] == 0u)
          continue;
        if (lk_radial_sector_at(&r, x, y) != i)
          spill += 1;
        {
          const int dx = x - LK_RADIAL_CX;
          const int dy = y - LK_RADIAL_CY;
          const int r2 = dx * dx + dy * dy;
          if (r2 < lr_min)
            lr_min = r2;
          if (r2 > lr_max)
            lr_max = r2;
        }
        if (x < x0)
          x0 = x;
        if (x > x1)
          x1 = x;
      }
    }
    if (x1 >= x0 && x1 - x0 + 1 > maxw)
      maxw = x1 - x0 + 1;
  }

  c_dirty_reset(&c->cc);
  c_clear(&c->cc, (lk_rgba){0u, 0u, 0u, 255u});
  t0 = now_ms();
  lk_radial_draw(c, &r, (unsigned)f->bands);
  t1 = now_ms();
  c_quantize_frame(&c->cc, 1);
  h = lk_frame_hash(c);

  /* Measure: every inked pixel's radius (so "does the label sit in its band" is
   * a number and not a squint), and how many leave the band or the aperture. */
  for (y = 0; y < LK_COLOR_H; y++) {
    for (x = 0; x < LK_COLOR_W; x++) {
      const uint8_t *p = c->cc.work + ((size_t)y * LK_COLOR_STRIDE + (size_t)x) * 3u;
      const int dx = x - LK_RADIAL_CX;
      const int dy = y - LK_RADIAL_CY;
      const int r2 = dx * dx + dy * dy;
      if (p[0] == 0u && p[1] == 0u && p[2] == 0u)
        continue;
      ink += 1;
      if (r2 < minr2)
        minr2 = r2;
      if (r2 > maxr2)
        maxr2 = r2;
      if (r2 > LK_RADIAL_APERTURE_R * LK_RADIAL_APERTURE_R)
        out_ap += 1;
      /* Past the bezel's own radius. c_ring documents that its outermost
       * sample lies on, or at most one pixel outside, the radius it is given,
       * so the bezel's outline at 118 legitimately reaches 119 — measured and
       * reported rather than assumed away. Nothing here is clipped by the
       * 120-px aperture (aperture_out is the field that says that). */
      if (r2 > LK_RADIAL_BEZEL_OUT * LK_RADIAL_BEZEL_OUT)
        out_band += 1;
    }
  }
  printf("FRAME %-14s n=%2d em=%2d sel=%2d hash=0x%016llx draw=%.3f ms "
         "ink=%5d r2=%d..%d beyond_118=%d aperture_out=%d label_spill=%d "
         "widest_label=%dpx chord@75=%dpx label_r2=%d..%d\n",
         f->name, f->n, f->em, lk_radial_selection(&r), (unsigned long long)h,
         t1 - t0, ink, minr2, maxr2, out_band, out_ap, spill, maxw,
         chord_at((LK_RADIAL_RING_IN + LK_RADIAL_RING_OUT) / 2, f->n),
         lr_max > 0 ? lr_min : -1, lr_max);

  if (g_sheet_slot < SHEET_COLS * SHEET_ROWS) {
    const int col = g_sheet_slot % SHEET_COLS;
    const int row = g_sheet_slot / SHEET_COLS;
    for (y = 0; y < LK_COLOR_H; y++) {
      const size_t dst =
          (((size_t)(row * LK_COLOR_H + y) * (SHEET_COLS * LK_COLOR_W)) +
           (size_t)(col * LK_COLOR_W)) *
          3u;
      memcpy(g_sheet + dst,
             c->cc.work + (size_t)y * LK_COLOR_STRIDE * 3u,
             (size_t)LK_COLOR_W * 3u);
    }
    g_sheet_slot += 1;
  }
}

int main(int argc, char **argv) {
  const char *metrics = 0, *atlas = 0, *out = 0;
  lk_core *c;
  long atlas_len = 0;
  int aw, ah, i;
  static const frame_t frames[] = {
      /* the counts the contract asks to see */
      {"n3_em12", 3, 12, LK_RADIAL_LABEL_TANGENT, -1, 0, 0, LK_RADIAL_BAND_ALL},
      {"n6_em12", 6, 12, LK_RADIAL_LABEL_TANGENT, -1, 0, 0, LK_RADIAL_BAND_ALL},
      {"n8_em12", 8, 12, LK_RADIAL_LABEL_TANGENT, -1, 0, 0, LK_RADIAL_BAND_ALL},
      {"n12_em12", 12, 12, LK_RADIAL_LABEL_TANGENT, -1, 0, 0, LK_RADIAL_BAND_ALL},
      {"n16_em12", 16, 12, LK_RADIAL_LABEL_TANGENT, -1, 0, 0, LK_RADIAL_BAND_ALL},
      /* the same counts at a larger em: where does it stop fitting? */
      {"n6_em16", 6, 16, LK_RADIAL_LABEL_TANGENT, -1, 0, 0, LK_RADIAL_BAND_ALL},
      {"n8_em16", 8, 16, LK_RADIAL_LABEL_TANGENT, -1, 0, 0, LK_RADIAL_BAND_ALL},
      {"n12_em16", 12, 16, LK_RADIAL_LABEL_TANGENT, -1, 0, 0, LK_RADIAL_BAND_ALL},
      {"n16_em10", 16, 10, LK_RADIAL_LABEL_TANGENT, -1, 0, 0, LK_RADIAL_BAND_ALL},
      {"n8_em12_radial", 8, 12, LK_RADIAL_LABEL_RADIAL, -1, 0, 0, LK_RADIAL_BAND_ALL},
      /* a ROTATED ring: one detent, three damp ticks, so the grid is caught
       * between two parks and the labels are mid-turn */
      {"n8_rotated", 8, 12, LK_RADIAL_LABEL_TANGENT, -1, 1, 3, LK_RADIAL_BAND_ALL},
      {"n8_index", 8, 12, LK_RADIAL_LABEL_TANGENT, 4, 0, 0, LK_RADIAL_BAND_ALL},
      {"n12_index", 12, 12, LK_RADIAL_LABEL_TANGENT, 11, 0, 0, LK_RADIAL_BAND_ALL},
      /* selection styling: a different item selected */
      {"n12_sel3", 12, 12, LK_RADIAL_LABEL_TANGENT, -1, 3, 0, LK_RADIAL_BAND_ALL},
      {"n3_em16", 3, 16, LK_RADIAL_LABEL_TANGENT, -1, 0, 0, LK_RADIAL_BAND_ALL},
  };
  const int nframes = (int)(sizeof(frames) / sizeof(frames[0]));

  for (i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--metrics") == 0 && i + 1 < argc)
      metrics = argv[++i];
    else if (strcmp(argv[i], "--atlas") == 0 && i + 1 < argc)
      atlas = argv[++i];
    else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc)
      out = argv[++i];
    else {
      printf("usage: radialpreview --metrics H --atlas P [--out PREFIX]\n"
             "  --metrics  a generated sepia_metrics.h\n"
             "  --atlas    atlas.rgb (w*h*3 bytes, RGB, row-major, top-down)\n"
             "  --out      path PREFIX: writes PREFIX-sheet.ppm and one\n"
             "             PREFIX-<frame>.ppm per frame\n");
      return 2;
    }
  }
  if (metrics == 0 || atlas == 0 || out == 0)
    return fail("--metrics, --atlas and --out are required");

  if (parse_metrics(metrics) <= 0)
    return fail("cannot parse the metrics header");

  g_rgb = read_file(atlas, &atlas_len);
  if (g_rgb == 0)
    return fail("cannot read the atlas");
  /* The artefact's plane is square (one bake); the size is the file's area
   * under that assumption, and it must at least cover the face's bake. */
  aw = ah = 0;
  {
    long side = 1;
    while (side * side * 3 < atlas_len)
      side += 1;
    if (side * side * 3 == atlas_len) {
      aw = ah = (int)side;
    }
  }
  if (aw == 0)
    return fail("atlas is not a square RGB plane");

  c = lk_init(g_arena, sizeof(g_arena), &LK_PROFILE_KIN_BASE);
  if (c == 0)
    return fail("core init");
  lk_text_bind_metrics(c, &g_font);
  if (lk_text_bind_atlas(c, g_rgb, aw, ah) == 0)
    return fail("the atlas is refused by the sampler (extent vs bake_px)");
  printf("face: %d glyphs, %d kerns, upm %d, bake %d, atlas %dx%d\n",
         (int)g_font.glyph_count, (int)g_font.kern_count, (int)g_font.upm,
         (int)g_font.bake_px, aw, ah);

  for (i = 0; i < nframes; i++) {
    char path[1024];
    draw_frame(c, &frames[i]);
    snprintf(path, sizeof(path), "%s-%s.ppm", out, frames[i].name);
    if (write_ppm(path, c->cc.work, LK_COLOR_W, LK_COLOR_H) != 0)
      return fail("cannot write a frame");
    printf("  wrote %s\n", path);
  }
  {
    char path[1024];
    snprintf(path, sizeof(path), "%s-sheet.ppm", out);
    if (write_ppm(path, g_sheet, SHEET_COLS * LK_COLOR_W,
                  SHEET_ROWS * LK_COLOR_H) != 0)
      return fail("cannot write the sheet");
    printf("sheet: %s (%dx%d)\n", path, SHEET_COLS * LK_COLOR_W,
           SHEET_ROWS * LK_COLOR_H);
    printf("sheet hash 0x%016llx\n",
           (unsigned long long)fnv1a(g_sheet, sizeof(g_sheet)));
  }
  free(g_rgb);
  return 0;
}
