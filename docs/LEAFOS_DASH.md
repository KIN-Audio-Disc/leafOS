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

## 2. The v0.8.0 readback surface (carried forward in v0.9.0)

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
website keeps (v0.10.0, 45,967 B, `sha256 8bc4f32a…`). v0.10.0 adds the MSDF
DROP SHADOW (`lk_wasm_text_shadow_set/_get`, `lk_wasm_text_draw_shadowed`,
`lk_wasm_radial_shadow/_get` — GLYPH_RUN §4.1): one extra tap in the same
sampler, 0 B of per-pixel state, and shadow OFF is byte-identical by
construction, so every committed text and polar golden is unchanged. v0.9.0 had
added the ABSOLUTE ring surface (`lk_wasm_radial_select`, §5 below) to the
v0.8.0 readback set; the frame goldens moved with THAT release because the
backdrop became a SOLID background token and the selection became the device
accent. The device gates are the 42 host CTest rows and the node tests
(including `tests/leafos-dashboard.test.mjs` and the shadow's
`text-shadow-*` / `radial-shadow-off-golden` rows); the website gates are
`check`, `lint`, `test`, `build`, `format:check`, `device-pin` and the dashboard
route smoke.

## 5. The ring is an absolute slider (v0.9.0)

The HOME pie's sectors are FIXED in panel space (item 0 centred on the top
reading slot, clockwise). So the sector under the finger is a pure function of
the pointer angle, and the host does not accumulate anything:

```
rel   = (deg - 270 + 360) % 360          // deg: clockwise from +x
index = floor((rel + 180/n) / (360/n)) % n      n = 3 (LK_POLAR_ITEMS)
```

`lk_wasm_radial_select(index)` sets the model (one whole-sector push through
`nt_polar_i`) and answers with the selection; an out-of-range index is a
refusal that returns the current selection. `/kin` calls it on `pointerdown` and
on every drag sample over the copper annulus, and ONLY there — the SVG's
transparent corners are dead. `lk_wasm_radial_steps` is still exported for the
wheel's click cadence (detent count, gain, haptics), but it is OFF the selection
path: mixing the two was what made the first tap land on a neighbour.
