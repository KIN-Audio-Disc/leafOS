/* screens/browse/page.c — BROWSE's whole frame in one hook:
 *   wash -> cover -> the carousel face -> the scrim -> the status band
 * The order, and why the face lives here while the cursor model stays in
 * src/browse.c, are docs/SCREEN.md, "BROWSE is the third row on `draw`".
 * No flush is taken between the face and the scrim: the carousel is immediate
 * canvas paint and opens no segment. */
#include "leafos_core.h"

#include "leafos_browse.h"    /* lk_browse_draw: exported, defined here */
#include "leafos_coverflow.h" /* the face this page paints */
#include "../layout.h"        /* wash, cover site, scrim — called in this page's order */

/* The face. The carousel's geometry and its tile art live in src/coverflow.c;
 * this is BROWSE's entry point into them. The exported name is unchanged —
 * the page calls it below, and the host can still call it — but its body is
 * now owned by the page whose picture it paints. */
void lk_browse_draw(lk_core *c) {
  lk_coverflow_draw(c);
}

void lk_browse_page_draw(lk_core *c) {
  int face_on;
  if (c == 0)
    return;
  /* The two gates lk_layer_menu applied, in its order: the menu layer's
   * visibility, then the polar-menu switch. */
  face_on = c->reg.layers[2].visible != 0 && c->menu_polar != 0;

  lk_layout_wash(c);
  lk_layout_cover(c);

  if (face_on)
    lk_browse_draw(c);

  lk_layout_scrim(c);

  lk_layer_ind(c);
}
