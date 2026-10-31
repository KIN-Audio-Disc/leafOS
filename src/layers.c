/* layers.c — the four draw layers. The HOME menu is LIVE (the pie); the
 * other three bodies are still the documented stubs the UX redesign owns.
 *
 * The OS keeps ticking underneath (clock, events, motion, transitions,
 * save). The menu layer now paints the product's landing screen; each
 * remaining stub keeps its signature + layer-visibility check and documents
 * the contract the rest of the UI must fulfill — positions, palette, bounds,
 * and the nautilus algorithm reference where one exists.
 *
 * Standing contracts (do not break while re-skinning):
 * - Order: text / gfx (CDs) / menus+UI / indicator icons, composited
 *   source-over into the 240x240 working buffer; alpha is resolved here,
 *   pre-quantise (KIN_SPEC §8: alpha has no hardware meaning, so it
 *   never reaches the panel).
 * - Every layer reads core state only — screens stay data rows, never
 *   render code. Axis-aligned 6x8 c_text only (no rotated glyphs) applies
 *   to the stubs; the pie menu's labels go through the glyph-run engine.
 * - Palette is the THREE SYSTEM COLOURS and nothing else (owner directive
 *   2026-10-31): LK_TOKEN_TEXT (slot 0, fg — every label), LK_TOKEN_BASE
 *   (slot 1, bg — the SOLID backdrop wash, never a gradient) and
 *   LK_TOKEN_SELECTION (slot 2, ac — the radial selection and the bezel tick,
 *   so the Look presets reach the panel and nothing in the frame is a fixed
 *   colour). A tint is an integer blend of two of the three; there is no
 *   fourth colour, no gradient and no second colour system. The dashboard's
 *   Theme (tab 9) is the host's SHELL/stage/PCB chrome and is not a device
 *   palette: no layer here reads a CSS token.
 */
#include "leafos_core.h"
#include "cd.h"
#include "radial.h"

/* The HOME pie's three labels. PLAY/PAUSE is the live transport, so the
 * first slot is swapped on the transport bit; LIBRARY and NOW PLAY name the
 * screens the other two sectors request. These are the ring's OWN strings
 * (radial.c never hard-codes copy): the caller owns them. */
static const char *const k_home_play[LK_POLAR_ITEMS] = {"PLAY", "LIBRARY",
                                                        "NOW PLAY"};
static const char *const k_home_pause[LK_POLAR_ITEMS] = {"PAUSE", "LIBRARY",
                                                         "NOW PLAY"};

void lk_layer_gfx(lk_core *c) {
  /* STUB. Contract: the data-side disc face — full aperture, centre
   * 120,120, face radius 119: dark base + nested concentric groove bands
   * (CD data-side feel) + dark hub, then the orientation pip ORBITING the
   * face on the smoothed wheel position (96 steps/turn via integer trig —
   * nautilus nt_ring / lk_bam_sincos, never a 1-axis slider). ZOOM
   * transition scales the whole face rigidly; RISE/FEDE do not touch it.
   * Palette: LK_TOKEN_BASE ground/bands (tints of it), LK_TOKEN_SELECTION
   * pip. Bounds: the full 240 disc
   * is legal paint; the physical aperture crops it. */
  if (c == 0)
    return;
  if (c->reg.layers[0].visible == 0)
    return;
  /* CD data-side face (op cd_disc): the retired three.js look re-homed
   * as one integer primitive. It is the NOW PLAY visual, not a global
   * overlay: HOME is the pie and LIBRARY is the crate/cover, so an armed
   * face must never cover either. The screen gate is here, in the layer,
   * because the effect's own enable bit is a host/config noun (the Disc
   * tab and the dashboard both set it). */
  if (c->screen == (uint8_t)LK_SCREEN_NOWPLAY)
    lk_cd_draw(c);
}

void lk_layer_text(lk_core *c) {
  /* STUB. Contract: per-screen text rows, 6x8, LK_TOKEN_TEXT (labels) /
   * LK_TOKEN_SELECTION (values), transparent ground: LIBRARY shows
   * "library" + ART line at
   * y=30/44; NOWPLAY mirrors the play state. HOME's text is the pie's own
   * hub + sector labels (lk_layer_menu), not this layer. RISE transition
   * offsets rows upward while active. Nothing may paint outside 0..240. */
  if (c == 0)
    return;
  if (c->reg.layers[1].visible == 0)
    return;
}

void lk_layer_menu(lk_core *c) {
  /* The HOME pie menu (docs/RADIAL_OS.md §3). Four bands, one selected
   * sector, labels tangent to each bisector; the hub shows the focused
   * label. The wheel/scroll input has already moved the model by the time
   * this runs (lk_tick → lk_radial_home_tick), so this body is pure
   * composition: choose the label table from the transport bit, arm the
   * context (idempotent), draw all three bands.
   *
   * LIBRARY / NOWPLAY remain the documented stubs: the pie is the landing
   * screen and those screens are the next UX pass. */
  if (c == 0)
    return;
  if (c->reg.layers[2].visible == 0)
    return;
  if (c->menu_polar != 0 && c->screen == (uint8_t)LK_SCREEN_HOME) {
    lk_radial_labels(&c->radial, c->playing != 0 ? k_home_pause : k_home_play,
                     LK_POLAR_ITEMS);
    lk_radial_em(&c->radial, LK_RADIAL_EM_DEFAULT);
    lk_radial_label_mode(&c->radial, LK_RADIAL_LABEL_TANGENT);
    lk_radial_arm(&c->radial, 1);
    lk_radial_draw(c, &c->radial, LK_RADIAL_BAND_ALL);
  }
}

void lk_layer_ind(lk_core *c) {
  /* STUB. Contract: battery shell (x 200..224, y 8..18) + level steps
   * from volume; clock row mm:ss from the tick counter at (16, 8);
   * play-state dot at (120, 20) blinking on the half-second while
   * playing. LK_TOKEN_TEXT / LK_TOKEN_SELECTION on the transparent ground. (Grain marker removed
   * 2026-10-09, never re-add: determinism is proven by two-buffer
   * tests, not visible markers.) */
  if (c == 0)
    return;
  if (c->reg.layers[3].visible == 0)
    return;
}
