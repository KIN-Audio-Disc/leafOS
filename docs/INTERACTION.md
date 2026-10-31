# INTERACTION — the laws behind the wheel

Status: **contract, 2026-10-31.** This is the "why" behind the shape in
`docs/RADIAL_OS.md`. That document says the OS is a polar pie; this one names
the human-factors rules that make a pie a usable menu rather than a spinning
picture.

The rule is simple: **a named law is a design constraint, not a quote.** Every
section below says what the law predicts, where it lands in leafOS, and which
test or source file makes the claim checkable.

## 1. The laws that actually bind this product

| law | what it predicts | where it lands in leafOS | the check |
|---|---|---|---|
| **Fitts's law** — `T = a + b · log2(1 + D/W)` | Time to acquire a target grows with distance and shrinks with target width. Wide, close targets are cheap; a target that moves while it is being acquired is not a target. | The HOME pie has **three** sectors (`LK_POLAR_ITEMS`), 120° wide at the item band's mid radius. The wheel's 24 detents (15° per click) give a wide, stable acquisition surface. **The sectors are fixed in screen space**; the wheel moves the selection highlight, not the world. A finger already on a sector never has to chase it. | `tests/test_radial.c` `radial-selection-moves`, `radial-seam`; the fixed-angle assertion in `src/radial.c` `lk_radial_angle()`. |
| **Hick's law** (Hick–Hyman) — `T = a + b · log2(n + 1)` | Choice time grows logarithmically with the number of equally likely choices. | Three sectors at HOME, not eight or sixteen. Depth is **one ring at a time**; a new ring replaces the old one rather than nesting choices. LIBRARY and NOW PLAY are separate screens, not extra sectors competing at landing. | `LK_POLAR_ITEMS = 3`; `docs/RADIAL_OS.md` §3/§9. |
| **Steering law** — `T = a + b · (D/W)` | Passing through a narrow channel costs time proportional to length / channel width. | The ring drag is an **absolute** slider sample; the wheel's detent engine (`nt_wheel`) does the seam, quantisation and hysteresis. The user never has to steer a cursor through a narrow visual channel, and there is no invisible tunnel to fall out of. | `src/wheel.c`, `src/radial.c`; `radial-scroll-*` gates. |
| **Doherty threshold** — ~400 ms | Feedback inside ~400 ms keeps flow; longer feels like a stall. | A detent click and an 8 ms haptic fire on the same sample that moves the selection. The panel's tick is 60 Hz (16.7 ms). The click cadence is a gear policy, not a frame-rate side effect. | `clickCadence.ts`; `tests/click-cadence.test.mjs`; `lk_tick` at 60 Hz. |
| **Miller's 7 ± 2** | Short-term memory holds a small number of chunks; more choices need grouping. | Three visible sectors, one hub label, one bezel tick per item. The ring's count can be 3..16, but a 16-item ring is a different information density and the labels stop fitting (measured in `radial-labels-rotated`). | `LK_RADIAL_ITEM_MIN/MAX`; `radial-labels-rotated` prints label spill. |
| **Jakob's law** | Users spend most of their time on other products; familiar mental models win. | The wheel is a **clickwheel**, not a touchpad. Detents are clicks, tap is activate, long-press is out one level. The pie reads like a physical wheel because the PCB is a ring — but the PCB does not rotate. | `docs/RADIAL_OS.md` §4; `src/layers.c` HOME gate. |
| **Tesler's law** (conservation of complexity) | Complexity cannot be removed, only moved. | The hard parts — seam unwrap, velocity, hysteresis, phase lock, detent quantisation — live in the firmware/nautilus, not in the visitor's head or in a host-side re-derivation. The dashboard exposes readback, not a second implementation. | `panelHost.ts`; `wasm_bridge.c`; `src/wheel.c`. |
| **Recognition over recall** | Recognising an option beats remembering a command. | Labels are on the sectors; the hub repeats the focused label; the bezel marks the selected item. The dashboard's inspector shows the same numbers the device owns. | `lk_layer_menu`; `docs/LEAFOS_DASH.md`. |
| **Direct manipulation** | The object under the hand responds as if physical. | The finger's angle is the absolute Slider Position; the selection follows the nearest sector. The PCB's copper lifts under the cursor; the finger turns accent over the traces. | `kin/+page.svelte` `ringAngle`/`driveWheel`; `kin.css`. |
| **Feedback** | Every action has an immediate, perceivable result. | The accent selection, click cadence, 8 ms vibration on touch, the dashboard console line for every host call. | `src/radial.c` `sector_ink`; `clickSound.ts`; `console.ts`. |
| **Consistency** | The same gesture means the same thing everywhere. | One rotation path (`lk_apply_rotation`), one selection model (`nt_polar_i`), one detent engine (`nt_wheel`). The dashboard's rotate buttons use the same host call as the ring. | `src/input.c`; `DashApi.rotate`. |
| **Poka-yoke** | Make the invalid state hard or impossible. | The count clamps to 3..16; `lk_radial_arm(0)` draws nothing; a stale document is refused rather than guessed; a theme colour that is not a hex is repaired at the boundary. | `lk_radial_init`, `normaliseDoc`, `normaliseTheme`. |
| **Gestalt: proximity / similarity** | Things that belong together look together. | Bands are radial regions: hub (context), item ring (choices), bezel (position), rim (frame). The selected sector is the only full-accent fill; unselected sectors alternate two accent tints so `n` reads as `n`. | `band_hub` / `band_item` / `band_bezel`; `sector_ink`. |
| **Power law of practice** | Repeated actions get faster with practice. | A stable three-sector layout and a stable 24-detent grid are learnable. A layout that rotates with the finger is not: the target's screen position changes every drag. | This document; `lk_radial_angle()` fixed. |
| **Serial position** | First/last items are easiest to remember. | PLAY/PAUSE is the first sector and the transport is also reachable by tap; LIBRARY and NOW PLAY are distinct, stable positions. | `k_home_play` / `k_home_pause` in `src/layers.c`. |

## 2. The fixed-sector decision (2026-10-31)

Earlier the HOME ring rotated one sector per detent and parked the selected
sector at the top slot. That is a **carousel**: the label under the finger
moves away, and the same screen position means a different item after every
click. It is a valid physical-wheel metaphor, but it violates the two laws this
product cares about most:

- **Fitts:** the target moves while it is being acquired; distance and width are
  not stable.
- **Power law:** practice cannot build a stable spatial map of a layout that
  re-labels itself.

So the shipped behaviour is:

- **Sectors are fixed in panel space.** `lk_radial_angle()` returns the grid's
  leading edge; it does not read `phi`.
- **The wheel moves the selection highlight**, the hub label and the bezel's
  extended tick. It does not rotate the picture.
- **The model is unchanged.** `nt_polar_i` still owns the window, seam, nearest
  item, command angle and damped `phi`; the host code and the gates still prove
  one detent = one item. `phi` is now a selection coordinate, not a screen
  coordinate.
- **The reading slot is the top of the panel for item 0**, and the item ring is
  symmetric around the circle. The selected item is wherever its fixed sector
  is; the hub names it. There is no requirement that the selected sector be at
  12 o'clock.

This is the interaction contract the C source and the dashboard both follow.
If a later change wants a carousel back, it is a new named decision, not a
silent re-use of `phi` in the renderer.

## 3. What the wheel is not

- **Not a spinner.** The PCB is static. The ring artwork never rotates.
- **Not an inertial list.** No flick coasting; the detent engine has reversal
  hysteresis, not momentum. `RADIAL_OS.md` §7.
- **Not a nested pie.** Depth is a ring replacement, not rings inside rings.
  Hick's law is the reason.
- **Not a hidden gesture surface.** Tap and long-press are the only gestures;
  both are named in the dashboard. SWIPE is a documented core stub, not a
  feature to discover.
- **Not a host-side physics model.** The browser sends an absolute angle and
  reads the grid steps; `nt_wheel` and `nt_polar_i` own the math. A host that
  recomputes a damp or a detent is a second implementation and a defect.

## 4. A checklist for a new interaction

Before a control ships, answer these in the change:

1. **Which law?** Name the law the control serves (Fitts, Hick, steering,
   Doherty, recognition, feedback). If none, it is decoration.
2. **What is the target, and does it move?** State the target's width and screen
   stability. A target that moves while the finger is on it needs a written
   reason.
3. **How many choices at this level?** If more than 3 at HOME, prove the labels
   fit at the smallest supported count and say what was grouped away.
4. **What is the feedback, and when?** Name the visual, the click/haptic and the
   readback. The Doherty threshold is 400 ms.
5. **What is the refusal?** A control with no possible failure is suspicious; a
   control with a failure that is not shown is worse. The dashboard prints the
   device's reason string.
6. **Where is the test?** A C gate, a node test, or a measured transcript. An
   interaction claim without one is a sketch.

## 5. Pointers

- Shape and bands: `docs/RADIAL_OS.md`.
- Detents, seam, velocity: `nautilus/docs/NT_SCROLL.md`, `src/wheel.c`.
- Pie render: `src/radial.c`, `src/layers.c`.
- Host contract: `docs/LEAFOS_DASH.md`, `apps/store/src/lib/leafos/panelHost.ts`.
- The dashboard's readback: the inspector and `leafos.spark` in the /kin
  dashboard.
