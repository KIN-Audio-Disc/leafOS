# SCREEN — one layout, one page per screen, discovered by file

The contract for how leafOS draws a screen. It exists because the previous shape
scattered one decision across four files and answered the same capability question
three different ways; the measured cost is in "Why this exists" below, and the
migration order is at the end so the change can land in steps that each keep the
frame byte-identical.

Authority split, and nothing else may answer these:

| question | authority |
|---|---|
| where is a control, what does a tap resolve to, which screen does a link reach | **kestrel** (`kestrel_resolve`, `kestrel_screen_*`; see `INTERACTION.md`) |
| what a screen IS — its name line, its capabilities, which hooks draw it | **this file**, materialised into `screens/generated/pages.h` |
| the frame's order — wash, cover, scrim, chrome, page, quantise | `lk_draw` (`src/draw.c`) and `screens/layout.c` |
| what a pixel is | `DISPLAY.md` |

## The shape

```
screens/
  layout.c              the chrome every screen gets, drawn once
  layout.h              its declarations (internal to src/, not published)
  home/page.c           only what HOME adds
  browse/page.c
  playing/page.c
  playlist/page.c
  history/page.c
  settings/page.c
  generated/pages.h     GENERATED — do not edit, do not commit by hand
  generate.py           walks the directories, emits pages.h
```

**Adding a screen is adding a directory.** Nothing in `layers.c`, `input.c` or
`tick.c` is edited, because none of them names a screen.

### What a page file looks like

```c
/* screens/playing/page.c — the transport face. */
#include "leafos_screen.h"

static void gfx(lk_core *c) { /* wedges, cover, dividers — the page's own cells */ }
static void ctrl(lk_core *c) { /* the four glyphs and the bar */ }
static void text(lk_core *c) { /* state row, time row */ }

LK_PAGE(playing, LK_SCREEN_PLAYING,
        .name  = "PLAYING",
        .caps  = LK_CAP_MEDALLION | LK_CAP_WEDGES | LK_CAP_COVER,
        .arc   = LK_ARC_SEEK,
        .param = LK_PARAM_SEEK,
        .gfx = gfx, .ctrl = ctrl, .text = text);
```

### The interface, one struct

```c
typedef struct {
  const char *name;        /* the screen's own name line; NULL draws none */
  uint16_t caps;           /* LK_CAP_* — capability flags, NEVER a screen test */
  uint8_t arc;             /* LK_ARC_* — which parameter the status arc shows */
  uint8_t param;           /* LK_PARAM_* — which parameter the wheel drives */
  void (*gfx)(lk_core *);  /* below the scrim */
  void (*menu)(lk_core *); /* above the scrim, below ctrl */
  void (*ctrl)(lk_core *);
  void (*text)(lk_core *);
  void (*ind)(lk_core *);
} lk_screen_page;
```

`caps` bits are the answers to the questions the tree currently asks inline:

```
LK_CAP_MEDALLION   this screen carries the centred medallion
LK_CAP_WEDGES      this screen's wedge band is a DRAWN control
LK_CAP_COVER       this screen shows release art
LK_CAP_LIST        this screen is a scrolling list (the wheel steps rows)
LK_CAP_BEZEL       the bezel/back bar is drawn
```

### Why generated, not hand-written

The table must be complete and index-correct, and a hand-written table drifts the
first time someone adds an enum value. So `generate.py` walks the directories,
emits `pages.h`, and the **gate runs `python3 screens/generate.py --check`**, the
same pattern `genops.py --check` uses for the op table: a stale artefact is a red
build, not a surprise at runtime. The generated header carries a `_Static_assert`
per row tying the row's index to its `LK_SCREEN_*` value, so a mis-numbered page
cannot compile.

Screen ids are **wire-visible** (`input_state`, the wasm exports), so the enum
order is frozen; the generator maps a directory to an existing id and refuses a
directory whose id has no enum value.

### Inheritance, concretely

`lk_draw` calls the layout's verbs — `lk_layout_wash`, `lk_layout_cover`,
`lk_layout_scrim` in `screens/layout.c` — in the frame's one order, with the
page's `gfx/menu/ctrl/text/ind` hooks between them. The layout owns, in this
order and for every screen:

1. the backdrop wash
2. release art, if `LK_CAP_COVER`
3. the medallion, if `LK_CAP_MEDALLION`
4. the page's `gfx` and `menu` hooks
5. the touch scrim
6. the page's `ctrl`, `text`, `ind`
7. the bezel and status band, if `LK_CAP_BEZEL` — with the status arc chosen by
   `arc`
8. quantise

A page draws **only its own cells**. It does not wash, does not draw a name line,
does not know what the status band is doing. That is the whole of the inheritance:
the layout is the parent, the page is the child, and the page cannot opt out of the
frame's order.

## Why this exists — the measured cost of the old shape

Counted in the tree before this architecture, not estimated:

- **43 decisions on `c->screen`** in four files that are not a screen unit:
  19 `layers.c`, 19 `input.c`, 2 `tick.c`, 1 `draw.c`, plus 2 in `screens.c`.
  By kind: 22 page-dispatch, 20 capability-query, 1 guard. **Only 4 behind a
  named predicate.** A seventh screen needed six edits.
- **Six implementations of "this screen names itself"**: three centred hub copies
  (`layers.c` `home_hub_label`, `stub_name`, `radial.c` `band_hub_label`) and three
  left-lobe copies (`lk_playing_text_state`, `screens_playlist.c` `pl_title`,
  `screens_history.c`'s draw), and **BROWSE had none**.
- **Three disagreeing answers about the medallion**: the engine's
  `kestrel_screen_has_medallion()` says one screen, the renderer drew it on three,
  `draw.c`'s table said none, and the engine function had **zero adopters**.
- **Two disagreeing answers about wedges**: the renderer said PLAYING only, the
  input path said every screen except HOME and BROWSE — so SETTINGS was live
  transport while drawing nothing.
- **A volume arc on four screens that should not show one**, because
  `param` defaulted to the volume and the gate was only `param > 0`.
- **One cursor field with three meanings**, decoded by none of them in the shared
  readback.

Each of those is a question the page could have answered about itself. That is the
architecture argument, and it is why the migration below moves the answers into
the page rather than tidying the switches.

## The migration, in steps — numbered the queue's way

Never a rewrite. The numbers below are `queue.json`'s items, so a step can be
dispatched by name: `leafos.screen-table`, `leafos.screen-layout-hoist`,
`leafos.screen-caps`, `leafos.screen-input-caps`. Three of them are refactors:
they end with `./scripts/gate.sh` green and every committed frame hash unmoved,
and if one of them needs a re-baseline it was not a refactor. Step 3 is the one
step where pixels are MEANT to move, and it says which and why.

1. **The table, generating over the existing functions.** `screens/generate.py`
   plus `pages.h` plus the five hooks pointed at the functions that already exist
   (`home_ring_face`, `lk_browse_draw`, …). `lk_layer_*` keep their bodies and read
   the table instead of switching. No pixel may move; this step only replaces the
   *decisions*.
2. **Hoist the layout.** Move wash, cover, scrim, bezel and status band into
   `screens/layout.c` and delete them from `lk_draw` and `lk_layer_ind`. Still
   byte-identical.
3. **Capabilities get names.** Write `caps`, `arc` and `param` into the rows of
   `src/screens/pages.json`, so medallion, wedge band and parameter presence are
   each answered once instead of decided inline (three answers for the medallion,
   two for the wedges, and a parameter that is a DEFAULT rather than a
   capability). THIS STEP MOVES PIXELS, BY DESIGN: the phantom volume arc that
   four screens paint because `param` starts at `c->volume` and is guarded only
   by `param > 0` (`screens/layout.c` `lk_layer_ind`) goes out with it, so the
   frames it touched are re-baselined in the same change that names that reason
   — never to make a red run green.
4. **Delete the switches in `input.c` and `tick.c`**, reading `param`/`caps` from
   the page instead. This is where the interaction bugs die: the arc follows
   `arc`, the medallion follows `caps`, and `kestrel_screen_has_medallion` — which
   exists in the pin, `third_party/kin-engines/kestrel/include/kestrel/kestrel.h`,
   with zero adopters in leafOS — gets its first adopter or is deleted as wrong.
   It changes what a tap resolves to, not what the frame paints.

Two pieces of the migration are NOT queue-numbered, because the queue carries no
item for them:

- **Move one page at a time** into `screens/<name>/page.c` — a pure move, one
  screen per change, gate green each time and every frame hash unmoved. It can
  run any time after step 1, since the table already names the hooks.
  (`pages.json`'s note still calls this "step 3": that is the old numbering, and
  under the queue's numbering it is this item.)
- **The cursor** (one int, three meanings) is the last one and needs its own
  decision: either the page owns its cursor readback, or the encodings are
  unified. It is not a mechanical move, so it is a decision, not a step.

## What must not move

- the `LK_SCREEN_*` numbering (wire-visible)
- any committed frame hash (byte-identity is the gate for every refactor step
  above; step 3 re-baselines the frames it is meant to change, and names them)
- the layout's ORDER — the scrim sits between the page's face and its controls, and
  that is an interaction decision (`INTERACTION.md` §4c), not a drawing one
- integer-only, allocation-free, no clock in the draw path (`AGENTS.md` §2)
