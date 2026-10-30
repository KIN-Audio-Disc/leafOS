/* scenes_core.c — the S2 golden scenes (LEAFOS S2 / D5).
 *
 * No RNG, no clock: a scene is a pure function of its scripted event
 * log, so its RGB222 hash is stable across runs and hosts. Together
 * they cover boot, idle, both rotate directions across the 0-degree
 * seam (host-unwrapped), tap play/pause, screen switches with entry
 * transitions, and a save / load round trip. */
#include "scenes_core.h"

#include "sim_input.h"
#include "cd.h"

static lk_event ev_rotate(int16_t d) {
  lk_event e;
  e.type = (uint16_t)LK_EV_ROTATE;
  e.a = d;
  e.b = 0;
  e.c = 0;
  return e;
}

static lk_event ev_tap(int16_t target) {
  lk_event e;
  e.type = (uint16_t)LK_EV_TAP;
  e.a = target;
  e.b = 0;
  e.c = 0;
  return e;
}

static void idle(lk_core *c, int n) {
  int i;
  for (i = 0; i < n; i++)
    lk_tick(c, 0, 0);
}

static void scene_boot(lk_core *c) { idle(c, 1); }

static void scene_idle_60(lk_core *c) { idle(c, 60); }

static void scene_rotate_cw(lk_core *c) {
  int i;
  for (i = 0; i < 8; i++) {
    lk_event e = ev_rotate(12);
    lk_tick(c, &e, 1);
  }
}

/* Seam crossing: raw wheel readings walk 90 -> 95 -> 2 -> 10 -> 95 on a
 * 96-step grid (two wrap crossings). The HOST shim unwraps to
 * +5, +3, +8, -11 (total +5); the core only adds. */
static void scene_rotate_seam(lk_core *c) {
  lk_wheel_cursor w;
  int raw[5] = {90, 95, 2, 10, 95};
  int i;
  lk_wheel_cursor_init(&w, LK_WHEEL_RANGE);
  for (i = 0; i < 5; i++) {
    int16_t d = lk_wheel_observe(&w, raw[i]);
    lk_event e = ev_rotate(d);
    lk_tick(c, &e, 1);
  }
}

static void scene_tap_toggle(lk_core *c) {
  lk_event e = ev_tap(0);
  lk_tick(c, &e, 1);
  idle(c, 5);
  lk_tick(c, &e, 1);
  idle(c, 5);
}

static void scene_to_library(lk_core *c) {
  lk_event e = ev_tap(1);
  lk_tick(c, &e, 1);
  idle(c, 40);
}

static void scene_nowplay(lk_core *c) {
  lk_event e = ev_tap(1);
  lk_tick(c, &e, 1);
  idle(c, 35);
  lk_tick(c, &e, 1);
  idle(c, 40);
}

/* Save / load round trip as a scene: scripted motion, snapshot, drift,
 * restore — the restored frame must equal the snapshot frame. */
static void scene_save_roundtrip(lk_core *c) {
  static uint8_t blob[64];
  uint64_t h1, h2;
  size_t n;
  int i, rc;
  /* The save blob is CORE state (LK01): the pie's live selection/angle is
   * deliberately outside it (same rule as the wheel and the CD face), so a
   * frame round trip through it is only meaningful with the menu off. The
   * menu's own persistence is not a save-blob promise. */
  lk_menu_polar_set(c, 0);
  for (i = 0; i < 4; i++) {
    lk_event e = ev_rotate(12);
    lk_tick(c, &e, 1);
  }
  idle(c, 10);
  n = lk_save(c, blob, sizeof(blob));
  if (n == 0)
    return;
  h1 = lk_frame_hash(c);
  idle(c, 40);
  rc = lk_load(c, blob, n);
  if (rc != 0)
    return;
  h2 = lk_frame_hash(c);
  /* Pin the round trip inside the scene log itself: a mismatch leaves
   * the core 40 ticks past the snapshot instead of restored. */
  if (h1 != h2) {
    lk_event e = ev_tap(2);
    lk_tick(c, &e, 1);
  }
}

/* CD face scenes (op cd_disc): the retired three.js look re-homed as one
 * integer primitive. cd_hover arms the HOVER preset (k=1 capture: the
 * step is exactly one turn per tick, so the disc reads frozen) and idles;
 * cd_spin arms a fixed per-tick step and spins 30 ticks (visible travel
 * through the envelope + groove + wear paths). Both are pure functions
 * of (config, tick count): D5 holds, same as every scene above. */
static void scene_cd_hover(lk_core *c) {
  /* The CD face is the NOW PLAY visual. The screen gate in lk_layer_gfx is
   * what keeps it off HOME/LIBRARY; these scenes request NOWPLAY so the
   * effect is drawn, and the menu is off so the face is the whole picture. */
  lk_menu_polar_set(c, 0);
  lk_screen_request(c, (uint8_t)LK_SCREEN_NOWPLAY);
  lk_cd_apply_preset(c, LK_CD_HOVER, 128, 0x17, 42);
  idle(c, 10);
}

static void scene_cd_spin(lk_core *c) {
  lk_menu_polar_set(c, 0);
  lk_screen_request(c, (uint8_t)LK_SCREEN_NOWPLAY);
  lk_cd_config(c, 1, 1820, 8192, 128, 0x1B, 7);
  idle(c, 30);
}

const char *const core_scene_names[] = {
    "boot",       "idle_60",    "rotate_cw", "rotate_seam",
    "tap_toggle", "to_library", "nowplay",   "save_roundtrip",
    "cd_hover",   "cd_spin",
};

const int core_scene_total =
    (int)(sizeof(core_scene_names) / sizeof(core_scene_names[0]));

static void (*const core_scene_fns[])(lk_core *) = {
    scene_boot,       scene_idle_60,    scene_rotate_cw, scene_rotate_seam,
    scene_tap_toggle, scene_to_library, scene_nowplay,   scene_save_roundtrip,
    scene_cd_hover,   scene_cd_spin,
};

void core_scene_run(int idx, lk_core *c) {
  if (idx >= 0 && idx < core_scene_total)
    core_scene_fns[idx](c);
}

static int name_eq(const char *a, const char *b) {
  while (*a != '\0' && *a == *b) {
    a++;
    b++;
  }
  return *a == *b;
}

int core_scene_index(const char *name) {
  int i;
  for (i = 0; i < core_scene_total; i++) {
    if (name_eq(core_scene_names[i], name))
      return i;
  }
  return -1;
}

/* The HOME pie-menu scenes (menu_polar ON). Same determinism deal as above
 * (D5): pure functions of (flag toggles, event log, tick count).
 *
 *  polar_enable:    enable + 10 idle ticks (parks item 0, already settled)
 *  polar_rotate:    enable + 5 idle + 4x ROTATE(+12) (mid-damp: the finger
 *                   target is live, the rendered ring still lags)
 *  polar_settle:    enable + 4x ROTATE(+12) + 120 idle (release: the same
 *                   damp glides the selected sector into the slot and snaps)
 *  polar_roundtrip: enable + 30 idle + disable + 30 idle (back on the empty
 *                   backdrop; the menu leaves no trace when off) */
static void scene_polar_enable(lk_core *c) {
  lk_menu_polar_set(c, 1);
  idle(c, 10);
}

static void scene_polar_rotate(lk_core *c) {
  int i;
  lk_menu_polar_set(c, 1);
  idle(c, 5);
  for (i = 0; i < 4; i++) {
    lk_event e = ev_rotate(12);
    lk_tick(c, &e, 1);
  }
}

static void scene_polar_settle(lk_core *c) {
  int i;
  lk_menu_polar_set(c, 1);
  idle(c, 5);
  for (i = 0; i < 4; i++) {
    lk_event e = ev_rotate(12);
    lk_tick(c, &e, 1);
  }
  idle(c, 120);
}

static void scene_polar_roundtrip(lk_core *c) {
  lk_menu_polar_set(c, 1);
  idle(c, 30);
  lk_menu_polar_set(c, 0);
  idle(c, 30);
}

const char *const polar_scene_names[] = {
    "polar_enable", "polar_rotate", "polar_settle", "polar_roundtrip",
};

const int polar_scene_total =
    (int)(sizeof(polar_scene_names) / sizeof(polar_scene_names[0]));

static void (*const polar_scene_fns[])(lk_core *) = {
    scene_polar_enable, scene_polar_rotate, scene_polar_settle,
    scene_polar_roundtrip,
};

void polar_scene_run(int idx, lk_core *c) {
  if (idx >= 0 && idx < polar_scene_total)
    polar_scene_fns[idx](c);
}

int polar_scene_index(const char *name) {
  int i;
  for (i = 0; i < polar_scene_total; i++) {
    if (name_eq(polar_scene_names[i], name))
      return i;
  }
  return -1;
}
