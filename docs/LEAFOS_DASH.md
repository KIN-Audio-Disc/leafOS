# LEAFOS_DASH — the dashboard's device contract

Status: **live contract for the `/kin` dashboard console.** The dashboard is not a
second engine: it is a browser host of the pinned wasm, in the same family as
`/kin` and `/play`. On `/kin` the page owns one `PanelHost`, the `panel` and
`cursor` tasks and the device canvas; the console adds one readback task
(`dash`) and never re-implements the renderer, the wheel or the CD phase lock.

## 1. Where it lives

The code is in the website repo at `apps/store/src/routes/kin/+page.svelte` and
`apps/store/src/lib/leafos/dash/` because that is where the pinned wasm, the
Discogs proxy, Tweakpane and the shop gate already are. The console shell lives
in `.../dash/shell/` (DashConsole, DeviceStage, TimelineBar, dash.css); this repo
owns the **device side**: the ABI below, the fixed-sector radial contract, the
CD NOW PLAY gate, and the pin.

## 2. The v0.8.0 readback surface

Every control with a setter has a read side, because a host mirror is the drift
class this release removes. All of the following are state-only: no render, no
tick, no allocation, no float, no RNG.

| export | reads |
|---|---|
| `lk_wasm_token_get(slot)` | one fg/bg/ac row packed `r<<24|g<<16|b<<8|a` |
| `lk_wasm_token_dither_get()` | dither 0/1 |
| `lk_wasm_menu_polar_get()` | radial HOME menu 0/1 |
| `lk_wasm_motion_pos()` | the signed grid-step odometer |
| `lk_wasm_overflow()` / `_clear()` | the sticky input-overflow flag |
| `lk_wasm_transition(field)` | active / kind / from / to / prog_q16 |
| `lk_wasm_layer_visible(slot, on)` / `_get(slot)` | the four registry layers |
| `lk_wasm_cd_get(field)` | enable / phase / step / light / gain / flags / seed |
| `lk_wasm_wheel_period()` / `_detents_cfg()` / `_reversal()` | the clamped wheel config |

The existing setters (`token_*`, `screen_req`, `menu_polar`, `cd_*`,
`wheel_cfg`, text, cover, save/load, radial steps) are unchanged.

## 3. The CD face is a NOW PLAY visual

`lk_layer_gfx` draws the CD effect **only** when
`c->screen == LK_SCREEN_NOWPLAY` (leafos v0.6.0). It is not a global overlay and
the dashboard must not present it as one: preview it by requesting screen 2,
arm/park it through `lk_wasm_cd_preset`/`lk_wasm_cd_config`, and read the armed
state back through `lk_wasm_cd_get`. The face can never cover HOME or LIBRARY.

## 4. Pin and gates

`dist/leafos-core.wasm` + `dist/leafos-core.pin.json` are the only artefacts the
website keeps (v0.8.0, 43,280 B, `sha256 e073b563…`). The device gates are the
34 host CTest rows and the 33 node tests (including
`tests/leafos-dashboard.test.mjs`); the website gates are `check`, `lint`,
`test`, `build`, `format:check`, `device-pin` and the dashboard route smoke.
