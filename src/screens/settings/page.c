/* screens/settings/page.c — SETTINGS' page: the centre composer and the
 * screen's own name line.
 *
 * ── THIS FILE IS A MOVE, NOT A REWRITE ────────────────────────────────────
 *
 * docs/SCREEN.md, "Move one page at a time", third of three: SETTINGS' page
 * leaves src/layers.c for its own directory, cut out BYTE FOR BYTE. Every
 * committed frame hash is unmoved, which is the whole proof that this is a
 * move and not a redraw.
 *
 * WHAT MOVED, AND FROM WHERE (`git show <parent>:src/layers.c`, the line
 * numbers this file's own commit cites):
 *   lk_settings_menu <- src/layers.c:308-313  (was stub_face)
 *   lk_settings_ctrl <- src/layers.c:315-347  (was stub_name)
 *
 * ── THE PAGE'S HOOKS ARE ITS OWN SYMBOLS ──────────────────────────────────
 *
 * `lk_settings_menu` and `lk_settings_ctrl` are the SETTINGS row's `menu` and
 * `ctrl` hooks in src/screens/pages.json, so the table in
 * screens/generated/pages.h names THIS file's functions instead of static
 * bodies of src/layers.c, which declares them (it is the one TU that includes
 * the table). The interface is docs/SCREEN.md's one struct, `lk_screen_page`,
 * unchanged: two of its five `void (lk_core *)` slots.
 *
 * The rename `stub_face`/`stub_name` -> `lk_settings_menu`/`lk_settings_ctrl`
 * is the whole naming change: "stub" named a shape the row no longer has to
 * share, and only SETTINGS names these two bodies (one row, one file).
 *
 * ── WHAT THE PAGE OWNS ────────────────────────────────────────────────────
 *
 * The page draws only its own cells, and here that is almost nothing on
 * purpose: the face IS the shared medallion composer (src/layers.c
 * lk_medallion_draw, which stays there because three screens call it), and
 * the back bar, the status band and the hint are the layout's
 * (src/screens/layout.c lk_layer_ind). No glyphs, no ring, no grid: the page
 * must not invent affordances the router does not dispatch.
 *
 * Integer only, allocation-free, no clock in the draw path (AGENTS.md §2).
 */
#include "leafos_core.h"

/* The polar geometry the name line is placed with (LK_RADIAL_CX/CY,
 * LK_RADIAL_LABEL_CAP_Q8). Two directories up: this file lives in
 * src/screens/settings/ and radial.h is src/, and `src/` is deliberately NOT
 * on the include path of every target (a quoted include is resolved beside
 * the including file, the same reason src/screens/layout.c writes
 * "../radial.h"). */
#include "../../radial.h"

/* ── THE PAGE'S OWN CURSOR READBACK (docs/SCREEN.md, 'The cursor') ─────────
 *
 * SETTINGS declares LK_PARAM_NONE (no wheel, no ring, no grid), so the shared
 * readback's answer for this row was always the fall-through `c->selection` —
 * the legacy screen-selection int, which is the third of the three encodings
 * and the one this page keeps untouched. The answer does not change, and no
 * encoding moves: the function returns the field exactly as it is stored, so
 * the save blob (src/save.c, i16 in place) and every frame hash are unmoved. */
int32_t lk_settings_cursor_readback(const lk_core *c) {
  return c == 0 ? 0 : c->selection;
}

/* A stub screen's face: the one centre composer (the medallion), nothing
 * else. The medallion IS the album art surface, so a stub with a bound cover
 * still shows the record — the screen chrome (back bar, status, hint) lives
 * in screens/layout.c lk_layer_ind. No glyphs, no ring, no grid: the stub must
 * not invent affordances the router does not dispatch. */
void lk_settings_menu(lk_core *c) { (void)lk_medallion_draw(c); }

/* The stub's name line: the registry row's own name, uppercased into a
 * stack buffer (the table is lowercase vocabulary; case is presentation),
 * centred in the hub at the label step capped at 14 — the same cap the HOME
 * hub keeps. Drawn only when the art is not showing: the composer owns
 * those pixels. */
void lk_settings_ctrl(lk_core *c) {
  const char *src;
  char name[LK_SCREEN_NAME];
  int i, em, cap;
  lk_text_style_t st;
  if (c->screen >= c->reg.n_screens)
    return;
  if (c->cover_src != 0 && c->cover_stride >= LK_COLOR_W && c->cover_h > 0)
    return;
  src = c->reg.screens[c->screen].name;
  for (i = 0; i < (int)LK_SCREEN_NAME - 1 && src[i] != '\0'; i++) {
    char ch = src[i];
    name[i] = (ch >= 'a' && ch <= 'z') ? (char)(ch - 32) : ch;
  }
  name[i] = '\0';
  if (i == 0)
    return;
  em = LEAFOS_STYLE_TYPE_LABEL_EM_PX;
  if (em > 14)
    em = 14;
  cap = (em * LK_RADIAL_LABEL_CAP_Q8) >> 8;
  st.tracking_q8 = 0;
  st.word_q8 = 0;
  st.align = LK_TEXT_ALIGN_CENTRE;
  st.flags = 0;
  (void)lk_text_draw_styled(c, LK_RADIAL_CX, LK_RADIAL_CY + cap, name, i, em,
                            0, (uint8_t)LK_TOKEN_TEXT, &st);
}
