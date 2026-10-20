/* layers.c — the four draw layers: STUBBED for the UX redesign.
 *
 * The OS keeps ticking underneath (clock, events, motion, transitions,
 * save); nothing here paints anymore. Each stub below keeps its exact
 * signature + layer-visibility check and documents the contract the new
 * UI must fulfill — positions, palette, bounds, and the nautilus
 * algorithm reference where one exists. The designer programs these
 * bodies by hand from a p5.js prototype; the C port lands here.
 *
 * Standing contracts (do not break while re-skinning):
 * - Order: text / gfx (CDs) / menus+UI / indicator icons, composited
 *   source-over into the 240x240 working buffer; alpha is resolved here,
 *   pre-quantise (KIN_SPEC §8: alpha has no hardware meaning, so it
 *   never reaches the panel).
 * - Every layer reads core state only — screens stay data rows, never
 *   render code. Axis-aligned 6x8 c_text only (no rotated glyphs).
 * - Palette comes from the registry tokens (fg/bg/ac); the one exception
 *   is the polar selection band, fixed #FF5E00 (never a token, so theme
 *   edits cannot move it — see lk_polar_draw_menu).
 */
#include "leafos_core.h"
#include "vfx/cd_effect.h"

void lk_layer_gfx(lk_core *c) {
  /* STUB. Contract: the data-side disc face — full aperture, centre
   * 120,120, face radius 119: dark base + nested concentric groove bands
   * (CD data-side feel) + dark hub, then the orientation pip ORBITING the
   * face on the smoothed wheel position (96 steps/turn via integer trig —
   * nautilus nt_ring / lk_bam_sincos, never a 1-axis slider). ZOOM
   * transition scales the whole face rigidly; RISE/FEDE do not touch it.
   * Palette: near-black base/bands, accent pip. Bounds: the full 240 disc
   * is legal paint; the physical aperture crops it. */
  if (c == 0)
    return;
  if (c->reg.layers[0].visible == 0)
    return;
  /* CD data-side face (op cd_disc): the retired three.js look re-homed
   * as one integer primitive. Disabled by default (all committed scenes
   * stay byte-identical); the CD scenes arm it via lk_cd_config. */
  lk_cd_draw(c);
}

void lk_layer_text(lk_core *c) {
  /* STUB. Contract: per-screen text rows, 6x8, token fg (labels) / token
   * ac (values), transparent bg: HOME shows LeafOS + 48kHz + playing/paused
   * around y=190-202; LIBRARY shows "library" + ART line at y=30/44;
   * NOWPLAY mirrors the play state. RISE transition offsets rows upward
   * while active. Nothing may paint outside 0..240. */
  if (c == 0)
    return;
  if (c->reg.layers[1].visible == 0)
    return;
}

void lk_layer_menu(lk_core *c) {
  /* STUB. Contract, three branches by screen (HOME default):
   * - LIBRARY: eight crate rows at y=60+i*12, labels ART0..7, the
   *   selection row carries the accent box (x 52..188).
   * - NOWPLAY: progress bar x 20..220 at y=150, fill from selection.
   * - HOME flat strip (default OFF in polar mode): "play"/"library"/
   *   "nowplay" at pitch 50 from x=50, y=214 (the aperture chord there is
   *   x in [45,195] — boxes must fit), selection boxed in accent.
   * - HOME polar branch (menu_polar ON): see lk_polar_draw_menu.
   * FADE transition veils the full frame translucent black while active. */
  if (c == 0)
    return;
  if (c->reg.layers[2].visible == 0)
    return;
}

void lk_polar_draw_menu(lk_core *c) {
  /* STUB. Contract (ported from the /kin-ring web lab, deleted 2026-10-13;
   * algorithm home is
   * nautilus/nt_polar.* — reuse it, do not re-derive): the three HOME
   * items ride an arc of a large off-screen circle — centre (120, 500),
   * radius 320, reading slot at the circle top (120, 180), spacing 12deg
   * in BAM16 with the 1-2-3 wrap window. Labels sit AT arc positions but
   * render UPRIGHT in token fg (no rotated glyphs, no colour swap). The
   * selected cell is the fixed-orange (#FF5E00) rounded band walked
   * behind the parked label (integer arc walk, ~x 83..157, y 170..190).
   * Grid state: c->polar_phi (rendered) chases c->polar_cmd per tick;
   * c->polar_sel is 0..2. Every plot clipped to 0..240. */
  if (c == 0)
    return;
  if (c->reg.layers[2].visible == 0)
    return;
}

void lk_layer_ind(lk_core *c) {
  /* STUB. Contract: battery shell (x 200..224, y 8..18) + level steps
   * from volume; clock row mm:ss from the tick counter at (16, 8);
   * play-state dot at (120, 20) blinking on the half-second while
   * playing. Token fg/ac on transparent. (Grain marker removed
   * 2026-10-09, never re-add: determinism is proven by two-buffer
   * tests, not visible markers.) */
  if (c == 0)
    return;
  if (c->reg.layers[3].visible == 0)
    return;
}
