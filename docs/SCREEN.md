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
| what a screen IS — its name line, its capabilities, which hooks draw it | **this file**, written as the row of `screens/table.h` |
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
  table.h               the page table: one static const array of rows, in C,
                        beside the one accessor that reads it (`lk_page`)
```

**Adding a screen is adding a directory.** Nothing in `layers.c`, `input.c` or
`tick.c` is edited, because none of them names a screen.

### What a page file looks like

```c
/* screens/settings/page.c — a page that draws its whole frame in one hook. */
#include "leafos_screen.h"

static void menu(lk_core *c) { /* the one centre composer — below the scrim */ }
static void ctrl(lk_core *c) { /* the row's name line — above the scrim */ }

LK_PAGE(settings, LK_SCREEN_SETTINGS,
        .name  = "SETTINGS",
        .caps  = LK_CAP_MEDALLION | LK_CAP_BEZEL,
        .arc   = LK_ARC_NONE,
        .param = LK_PARAM_NONE,
        .draw = draw);   /* draw() calls menu() then scrim() then ctrl() */
```

A page that draws its WHOLE picture names one hook instead of several:

```c
/* screens/home/page.c — the ring, read top to bottom. */
static void draw(lk_core *c) {
  lk_layout_wash(c);
  lk_wedge(c, 120, 120, 116, 26, a0, a1, ink);   /* the sector */
  lk_sketch_flush(c);                             /* ops -> pixels */
  (void)lk_medallion_draw(c);
  lk_layout_scrim(c);
  lk_layer_ind(c);
}

LK_PAGE(home, LK_SCREEN_HOME, .name = "HOME",
        .caps = LK_CAP_MEDALLION, .arc = LK_ARC_VOLUME,
        .param = LK_PARAM_VOLUME, .draw = draw);
```

`.draw` is the ONLY frame slot a row has: a page that names it draws everything
it draws, and `lk_draw` brackets that one call (`API.md` is the contract for the
verbs inside it). There is no pass list left to be an alternative to.

**That sketch is the target shape, and the tree is not there yet.** Measured
state after the page moves: there is no `leafos_screen.h` and no `LK_PAGE`
macro in this tree, so a page does not register itself. What a moved page is
today, in the six files that exist (`home/`, `browse/`, `playing/`,
`playlist/`, `history/`, `settings/`): the page's hooks are ordinary functions
named `lk_<dir>_<hook>` (`lk_home_draw`, `lk_browse_page_draw`,
`lk_playing_draw`, `lk_playlist_page_draw`, `lk_history_page_draw`,
`lk_settings_page_draw`), the row in `screens/table.h` names them, in C, so the
compiler type-checks each one against the struct below and a hook whose
signature drifted does not build. Nothing invented a second registration shape
to get there; the struct below is the same struct, with `draw` as its one frame
slot.

**All six pages have moved, and EVERY row is on `draw`.** `home/page.c`,
`playing/page.c` and `settings/page.c` are cuts of what `src/layers.c` used to
hold, and `browse/page.c`, `playlist/page.c` and `history/page.c` are cuts of
the sequence `src/layers.c` and `src/draw.c` ran around their faces — the narrow
three of the six, because they own BROWSE's, PLAYLIST's and HISTORY's frames and
CALL their painters, which are still `src/browse.c`'s,
`src/screens_playlist.c`'s and `src/screens_history.c`'s (see the BROWSE,
PLAYLIST and HISTORY paragraphs below). Those three faces are exported bodies in
units this migration does not touch (`lk_browse_draw`, `lk_playlist_draw`,
`lk_history_draw`, declared in `include/leafos/leafos_browse.h` and
`include/leafos/leafos_core.h`), so each of those ports was a change to the
FRAME and not to the picture.

`settings` was the LAST of the six, and it is the one that emptied the legacy
column list: its row names `draw: lk_settings_page_draw` and neither `menu` nor
`ctrl`. **The deletion landed with it**: `leafos.screens-last-legacy-pass`
removed the four `lk_layer_*` routing functions (`lk_layer_gfx`, `lk_layer_text`,
`lk_layer_menu`, `lk_layer_ctrl`), the `gfx`/`menu`/`ctrl`/`text` columns of
`lk_screen_page`, the `face` field and the `LK_PAGE_FACE_*` enum, and `lk_draw`'s
five-pass `else` arm. So `draw` is the only frame slot a row has, and every
parity row that used to diff the old sequence against the page is a FRAME PIN
holding the numbers it proved (`tests/test_playing_parity.c`,
`test_browse_parity.c`, `test_playlist_parity.c`, `test_history_parity.c`,
`test_settings_parity.c`).

### The interface, one struct

```c
typedef struct {
  const char *name;        /* the screen's own name line; NULL draws none */
  uint16_t caps;           /* LK_CAP_* — capability flags, NEVER a screen test */
  uint8_t arc;             /* LK_ARC_* — which parameter the status arc shows */
  uint8_t param;           /* LK_PARAM_* — which parameter the wheel drives */
  void (*draw)(lk_core *); /* THE frame: the page's whole picture, one hook */
  void (*ind)(lk_core *);
  int32_t (*cursor)(const lk_core *); /* the page's own cursor readback */
} lk_screen_page;
```

**`draw` is the ONLY frame slot, and it is where the frame's order lives.** A
row that names it draws its entire picture in one function — through the sketch
verbs (`API.md`, `include/leafos/leafos_sketch.h`), calling the layout's chrome
verbs itself in the order its picture needs — and `lk_draw` runs that one hook
and closes the sketch's segment. There are no legacy passes left to replace: the
five columns (`face` and `gfx`/`menu`/`ctrl`/`text`) and the four `lk_layer_*`
routing functions were deleted in `leafos.screens-last-legacy-pass`, so a row
that names no `draw` draws nothing and `tests/test_screen_table.c` fails the gate
on it.

HOME is the first row to use it, and the reason it exists: HOME's picture is ONE
picture, read top to bottom — wash, six ring sectors as filled wedges, six
separators, blead, medallion, scrim, six labels + hub name, bezel + status band
— and splitting that across `menu` (below the scrim) and `ctrl` (above it) was a
split of the LAYOUT's pass list, not of the screen's drawing. The five passes
are deleted, with the `face` field that chose between two of them and the four
`lk_layer_*` routing functions (`leafos.screens-last-legacy-pass`): a page moved
to `draw` one screen per change, and the deletion is the commit after the last
port, so a row can never name a pass that no longer exists.

**PLAYING is the second row on `draw`, and its port is the one that had to be
PROVED rather than declared.** Three of its emissions changed substrate — the
panel rim from `c_ring` to `lk_stroke` + `lk_ring`, the four glyph bars and the
LIKED pip from `c_rect` to `lk_fill` + `lk_box`, and the CD plate from a canvas
`c_cd_disc` to op 11 `cd_disc` — and the claim is that NOT ONE PIXEL moved.
`tests/test_playing_parity.c` was how that became a measurement instead of a
sentence: it ran the frozen legacy painter and `lk_playing_draw` over the same
core in nine states — at rest, paused, a fresh touch, a scrub with the plate
armed, a liked record, each layer switch off, the menu switch off, a bound
cover — and diffed the RGB888 work buffer (57,600 positions, finer than the
panel) plus `gfx_ops`, `touched_pixels`, `cycles_est` and the RGB222 frame hash.
Zero differ. The painter is deleted now; that row is a FRAME PIN and every one
of those numbers is a constant it asserts, so "did not move" is still a gate.
The order it reads in:
wash → the 1:1 art site (a no-op on this row: PLAYING's art IS the centre
medallion) → the panel rim as one stroked ring → `lk_medallion_draw`, the shared
centre composer (rotating cover, the mounted pack's medallion, the dark disc,
or the CD plate while a rewind / fast-forward hold is live — one op, flushed by
`lk_cd_draw` itself so the scrim lands OVER it) → the touch scrim → the four
dividers, the four glyphs and the pip → the two text rows → `lk_layer_ind`. The
two layer gates are the ones the passes carried: `layers[0]` owns the face and
its controls, `layers[1]` the text rows; the menu switch owns nothing here,
because this row never had a `menu` hook.

What PLAYING deliberately still leaves on the canvas, each with the blocker
that owns it. The TWO TEXT ROWS and their black tab: the MSDF façade
(`lk_text_draw_styled` / `_shadowed`) is `leafos.text-blit-on-wire`'s fork to
decide, and a run plus the plate it sits on are one drawing. The COVER AND PACK
ART inside the composer: the resource store's 2 KiB LOD window cannot hold a
176x176 medallion (`gyrfalcon.res-store-budget`). And the 1-PX STROKES — the
twelve divider lines and the glyph marks — which are still `c_line` because the
wire's ONLY line op (`line`, 5) carries a frozen RGB565 colour and no alpha, so
the SELECTION token (80,140,255) would land as its round trip (82,142,255) and
flip the error-diffusion decision at one Bayer cell: measured, that is 252
work-buffer positions and 22 panel bytes on every PLAYING frame, which is a
repaint and not a port. The parity row's "teeth" arm measures both numbers and
asserts the drift is EXACTLY the round trip and nothing else — so the day a
line verb carries 8-bit ink, that arm goes red, and the strokes can move.

**BROWSE is the third row on `draw`, and the narrowest port of the three:
NOTHING in it changed substrate.** The page (`screens/browse/page.c`,
`lk_browse_page_draw`) owns the frame's SEQUENCE and only that — wash → the
1:1 art site (a no-op on this row) → the grid face → the touch scrim →
`lk_layer_ind` — and the grid itself is still `lk_browse_draw`, the EXPORTED
painter in `src/browse.c` (`include/leafos/leafos_browse.h`), called by the page
and named by no row any more. The hook is `lk_browse_page_draw` and not
`lk_browse_draw` for exactly that reason: one name is the picture, the other is
the frame the picture sits in, and the painter the host can still call did not
move, re-spell or rename a single emission. The two menu gates — 
`reg.layers[2].visible`, then `c->menu_polar`, which the deleted menu pass
applied — are the page's now, in that order; off either, BROWSE is the wash, the
scrim and the band, which is the
frame the layer switches pinned before the port. `tests/test_browse_parity.c` is
a FRAME PIN now, and it holds the numbers that comparison produced: it builds
the same ten states (an empty grid, one item, twelve items, the cursor moved off
the first row, the filter off, the filter on, the cursor on the last item, the
menu layer hidden, the polar switch off, and a touched frame so the scrim is
painted at a non-zero alpha), calls the shipped `lk_browse_page_draw` once and
asserts the RGB222 frame hash, an FNV-1a digest of the RGB888 work buffer,
`gfx_ops`, `touched_pixels` and `cycles_est` — all captured before the legacy
sequence was deleted, when the two agreed in every state. A second arm pins both
switches against a chrome-only reference painter, so "gated off" means the three
chrome verbs and nothing else, and a third one pins HOME's boot frame and
PLAYING's settled frame BY VALUE, because a port that moved no pixel of its own
screen could still have moved another's.

What BROWSE still leaves on the canvas, and why this port could not have moved
it: the 52 px placeholder tiles and the cursor frame are `c_rect` /
`c_rect_outline`, the pack tile art is `lk_pack_draw_tile` (the blit dither's
own canvas walk), and the captions and crate identity handles are
`lk_text_draw_styled` — the MSDF façade, which is `leafos.text-blit-on-wire`'s
fork to decide. All of them are inside `lk_browse_draw`, which this change does
not touch, so nothing moved onto the wire: no new op, no opcode, no export. The
MOUNTED frame's proof is `tests/test_pack_bind.c`'s committed BROWSE pins
(`BROWSE_PLACEHOLDER`, `pack-mounted-frames`), and they are unchanged by this
port — a stronger statement about the tile-art path than a second parity arm,
because a committed hash cannot be re-derived from the code under test.

**PLAYLIST is the fourth row on `draw`, and it is BROWSE's port applied to a
list: NOTHING in it changed substrate.** The page
(`screens/playlist/page.c`, `lk_playlist_page_draw`) owns the frame's SEQUENCE
and only that — wash → the 1:1 art site (a no-op on this row) → the list face →
the touch scrim → `lk_layer_ind` — and the list itself is still
`lk_playlist_draw`, the EXPORTED painter in `src/screens_playlist.c`
(`include/leafos/leafos_core.h`), called by the page and named by no row any
more. The hook is `lk_playlist_page_draw` and not `lk_playlist_draw` for exactly
BROWSE's reason: one name is the picture, the other is the frame the picture
sits in, and the painter the host can still call did not move, re-spell or
rename a single emission. The two menu gates —
`reg.layers[2].visible`, then `c->menu_polar`, which the deleted menu pass
applied — are the page's now, in that order; off either, PLAYLIST is the wash,
the scrim and the band, which is the
frame the layer switches pinned before the port. `tests/test_playlist_parity.c`
is a FRAME PIN now: it builds the same ten states (an empty image, one row, more
rows than the six-row window with the viewport following, the EDIT pane open on
its first row, the EDIT pane open on the LAST row of the LAST playlist, a refused
delete, a refusal through the screen's own tap, the menu layer hidden, the polar
switch off, and a touched frame so the scrim is painted at a non-zero alpha),
calls the shipped `lk_playlist_page_draw` once and asserts the RGB222 frame hash,
an FNV-1a digest of the RGB888 work buffer, `gfx_ops`, `touched_pixels` and
`cycles_est` — all captured before the deletion. A second arm pins both switches
against a chrome-only reference painter, a third turns "a refusal writes nothing"
into a pixel claim (the refused core paints its pre-refusal twin's frame, both
now through the shipped page), a fourth pins the PACKED
cursor encoding on both sides of `LK_PLAYLIST_EDIT_BASE` — `lk_playlist_cursor_readback`
still answers the int as stored, never a decode — and a fifth pins HOME's boot
frame, PLAYING's settled frame and BROWSE's twelve-item frame BY VALUE, because
a port that moved no pixel of its own screen could still have moved another's.

What PLAYLIST still leaves on the canvas, and why this port could not have moved
it: the 3 px SELECTION cursor bar is still `c_line` in `src/screens_playlist.c`.
The wire's only line verb (`line`, op 5) carries a frozen RGB565 colour word and
no alpha, so the SELECTION token (80,140,255) would land as its round trip
(82,142,255) and flip the error-diffusion decision at a Bayer cell — the
PLAYING-divider argument, and its teeth arm measures the exact drift
(`tests/test_playing_parity.c`, arm 3). Row names, counts and the entry identity
handles are `lk_text_draw_styled`, the MSDF façade, which is
`leafos.text-blit-on-wire`'s fork to decide. All of them are inside
`lk_playlist_draw`, which this change does not touch, so nothing moved onto the
wire: no new op, no opcode, no export. And the packed cursor encoding did not
move either: `c->selection` still carries two panes in one int (below
`LK_PLAYLIST_EDIT_BASE` a LIST row, at or above it slot/row), the page neither
reads nor writes it, and the readback answers what it always answered.

**HISTORY is the fifth row on `draw`, and it is the third of the narrow ports:
NOTHING in it changed substrate either.** The page
(`screens/history/page.c`, `lk_history_page_draw`) owns the frame's SEQUENCE and
only that — wash → the 1:1 art site (a no-op on this row) → the timeline face →
the touch scrim → `lk_layer_ind` — and the timeline itself is still
`lk_history_draw`, the EXPORTED painter in `src/screens_history.c`
(`include/leafos/leafos_core.h`), called by the page and named by no row any
more. The hook is `lk_history_page_draw` and not `lk_history_draw` for exactly
BROWSE's and PLAYLIST's reason: one name is the picture, the other is the frame
the picture sits in, and the painter the host can still call did not move,
re-spell or rename a single emission. The two menu gates —
`reg.layers[2].visible`, then `c->menu_polar`, which the deleted menu pass
applied — are the page's now, in that order; off either, HISTORY is the wash,
the scrim and the band, which is the
frame the layer switches pinned before the port. `tests/test_history_parity.c` is
a FRAME PIN now: it builds the same seven states (an empty history, the
COMMITTED seven-session fixture loaded through `lk_user_load` with four rows and
their four separator rules in view, a session MID-RUN so the picture is the title
and zero rows, the cursor moved to the last row so the viewport follows and the
fixture's one UNTIMED session scrolls into view, the menu layer hidden, the polar
switch off, and a touched frame so the scrim is painted at a non-zero alpha),
calls the shipped `lk_history_page_draw` once and asserts the RGB222 frame hash,
an FNV-1a digest of the RGB888 work buffer, `gfx_ops`, `touched_pixels` and
`cycles_est` — all captured before the deletion. A second arm pins both switches
against a chrome-only reference painter, a third reads the painted frame back
rather than trusting the model
(each visible row's rule inks the full 189-position inscribed width, the 3 px
accent bar is on the cursor row and no other, and the UNTIMED stamp is in the
window only after the cursor moves), a fourth pins the ROW-INDEX cursor encoding
— `lk_history_cursor_readback` answers `c->selection` as stored, unclamped,
while `lk_history_cursor` clamps what it draws — and a fifth pins HOME's boot
frame, PLAYING's settled frame, BROWSE's twelve-item frame and PLAYLIST's
eight-row frame BY VALUE, and walks EVERY `LK_SCREEN_*` id asserting the row
names `draw` (the legacy half of that claim used to be a `k_legacy[]` array
holding SETTINGS as the last unported row; the deletion removed the columns, so
there is nothing left for a row to name and the compile carries that half),
because a port that moved no pixel of its own screen could still have moved
another's.

The fixture is TEST ONLY and is not regenerated or re-baselined by this change:
the frame pin READS `tests/fixtures/history.synthetic.bin` through `lk_user_load`,
so the picture it holds is the one the pinned module wrote.

What HISTORY still leaves on the canvas, and why this port could not have moved
it: the FOUR 1 px SEPARATOR RULES (one per visible row, x 26..214 at the row's
top) and the 3 px SELECTION accent bar on the cursor row are `c_line` in
`src/screens_history.c`. The wire's only line verb (`line`, op 5) carries a
frozen RGB565 colour word and no alpha, so the SELECTION token (80,140,255)
would land as its round trip (82,142,255) and flip the error-diffusion decision
at a Bayer cell — the PLAYING-divider argument, and its teeth arm measures the
exact drift (`tests/test_playing_parity.c`, arm 3). The title, the row stamps
(including the UNTIMED refusal to invent a `00:00`) and the `R<id>T<n>` entry
handles are `lk_text_draw_styled`, the MSDF façade, which is
`leafos.text-blit-on-wire`'s fork to decide. All of them are inside
`lk_history_draw`, which this change does not touch, so nothing moved onto the
wire: no new op, no opcode, no export. And the cursor encoding did not move
either: `c->selection` is still a plain row index on this screen, the page
neither reads nor writes it, and the readback still reports what is stored.

**SETTINGS is the SIXTH and last row on `draw`, and it is the first port whose
frame expresses the SCRIM'S POSITION rather than inheriting it.** The page
(`screens/settings/page.c`, `lk_settings_page_draw`) owns the frame's sequence —
wash → the 1:1 art site (a no-op on this row) → **the centre composer, BELOW the
scrim**, under `reg.layers[2].visible && c->menu_polar` → the touch scrim →
**the name line, ABOVE the scrim**, under the SAME two gates → `lk_layer_ind`.
The four ports before it drew a face below the scrim and had no `ctrl` hook at
all (BROWSE, PLAYLIST, HISTORY) or owned both halves for other reasons
(HOME, PLAYING); SETTINGS is the row whose whole picture is the split itself: a
touch dims the composer it is about to change and never the label that names
it, because that is what `docs/INTERACTION.md` §4c says a scrim is for. Both
halves are still the FROZEN bodies — `lk_settings_menu` (a call to
`lk_medallion_draw`) and `lk_settings_ctrl` (the uppercased name line through
`lk_text_draw_styled`) keep their bodies and their declarations, and the page
CALLS them rather than re-spelling one emission of them. So the row names
`draw: lk_settings_page_draw` and NEITHER legacy column — and it emptied the
legacy list on every row, after which the columns themselves were deleted.

`tests/test_settings_parity.c` is a FRAME PIN now: it builds the same six states
— settled with no art, settled with a bound cover (the composer draws IT and the
name line early-returns), the menu layer off, the polar switch off, a TOUCHED
frame with no art bound (the scrim at a non-zero alpha BETWEEN the two halves,
and the only state where the name line is drawn at all), and a bound cover with a
touch — calls the shipped `lk_settings_page_draw` once and asserts the RGB222
frame hash, an FNV-1a digest of the RGB888 work buffer, `gfx_ops`,
`touched_pixels` and `cycles_est`, all captured before the legacy sequence was
deleted. A second arm pins both switches against a chrome-only reference
painter, a THIRD measures the ORDER rather than asserting it (the settled frame
inks pixels, the name line inks on its own, and painting the same shapes with the
name line UNDER the scrim moves 461 of them, so the touched state has teeth), a
fourth pins the legacy selection int as stored (negative values included), and a
fifth pins HOME's boot frame, PLAYING's settled frame, BROWSE's twelve-item
frame, PLAYLIST's eight-row frame and HISTORY's empty frame BY VALUE **and walks
every `LK_SCREEN_*` id asserting the row names `draw`** — the legacy half of
that claim is the compile's now, because the columns are gone.

This is NOT a complete port, and it says so rather than implying otherwise. TWO
things still ride neither the wire nor the page's own code:

- **the centre composer's cover / medallion ART** is canvas paint inside
  `lk_medallion_draw` (`src/layers.c`) — the pack's dithered blit, the cover's
  176x176 area-averaged snapshot and the unbound placeholder's two `pen_disc`
  ops. The resource store cannot hold a **61,952 B** medallion against its
  **2,048 B** LOD window (`gyrfalcon.res-store-budget`), so that art moves when
  the budget does, not when a page does;
- **the name line** is `lk_text_draw_styled`, the MSDF façade, which is
  `leafos.text-blit-on-wire`'s fork to decide.

Both are inside bodies this change does not touch, so nothing moved onto the
wire: no new op, no opcode, no export. And the legacy selection int did not move
either: this row declares `LK_PARAM_NONE`, the page neither reads nor writes
`c->selection`, and `lk_settings_cursor_readback` answers what it always
answered.

**`lk_draw` IS THE FRAME'S BRACKET, AND NOTHING ELSE.** Its whole body is
`c_dirty_reset(&c->cc)`, `if (lk_screen_draw_whole(c)) { lk_sketch_flush(c); }`,
`c_quantize_frame(...)` — reset the per-frame counters, run the page's one hook,
close the sketch segment it may have left open, write the panel. The five-pass
`else` arm is deleted with the passes, so a screen with no row draws nothing and
`lk_screen_draw_whole` answers 0. The page table itself is still included by
exactly one TU (`src/layers.c`), which is why "does this row have a `draw`" is
asked through that seam and not by a second copy of the table in `src/draw.c`.

`caps` bits are the answers to the questions the tree currently asks inline:

```
LK_CAP_MEDALLION   this screen carries the centred medallion
LK_CAP_WEDGES      this screen's wedge band is a DRAWN control
LK_CAP_COVER       this screen shows release art 1:1, not as the medallion
LK_CAP_LIST        this screen is a scrolling list (the wheel steps rows)
LK_CAP_BEZEL       the bezel/back bar is drawn
```

`arc` and `param` are separate fields because they answer separate questions,
and the list screens are where the two answers differ: a wheel that steps a row
moves a **cursor**, and a cursor has no arc — the rows under the finger already
are the position display — so `param = LK_PARAM_CURSOR, arc = LK_ARC_NONE` is a
legal row. `LK_PARAM_NONE` is a screen that claims no wheel at all, and
`LK_ARC_NONE` is a screen that owns no continuous parameter. Neither is a
default: a default is how `c->volume` became four arcs.

### The cursor: the page owns the readback, the encodings do not move

`cursor` is the READBACK slot and the only one that is not a drawing pass: it
takes the core by **const** pointer and returns an `int32_t`, because it is
*asked* rather than *called to draw*. It is otherwise the same shape as `draw` —
a field of this struct, filled by the row in `src/screens/table.h` and read
through `lk_screen_cursor` (`src/layers.c`).

`c->selection` is **one int with three encodings**, and none of them changed:

| screen | what the readback answers | where the encoding is written |
|---|---|---|
| HOME | `c->home_sel` — the ring sector, while the ring is armed (`menu_polar != 0`); otherwise the legacy field, which is the readback's fall-through | `src/input.c` sectors/links, `lk_home_select_bam`; the ring painter reads the same byte |
| BROWSE | the grid index, `row * LK_BROWSE_COLS + col` — returned as stored | `src/browse.c` `lk_browse_move`/`lk_browse_step` |
| PLAYING | `c->selection`, the legacy field | outside this page (no wheel; `LK_PARAM_SEEK`) |
| SETTINGS | `c->selection`, the legacy field | outside this page (no wheel; `LK_PARAM_NONE`) |
| PLAYLIST | the **packed** two-pane int, as stored: below `LK_PLAYLIST_EDIT_BASE` a LIST row; at or above it `slot = selection / 256 - 1, cursor = selection % 256` | `src/screens_playlist.c` (`lk_playlist_step`, `lk_playlist_tap`, `lk_playlist_open_slot`) |
| HISTORY | `c->selection`, the raw row index — not clamped, because a readback reports what is stored while the render clamps what it draws | `src/screens_history.c` `lk_history_step`/`lk_history_tap` |

The seam is `lk_screen_cursor` (`src/screens/layout.h`, resolved in
`src/layers.c`), and the reader is `lk_selection` (`src/tick.c`), which is what
the wasm export `lk_wasm_selection` returns. Before this change that reader did
the decoding itself: a `c->screen == LK_SCREEN_HOME` test, then a capability
test (`LK_PARAM_CURSOR` and not `LK_CAP_LIST` means the grid), then the legacy
field as the fall-through. The decode now sits in the unit that **writes** the
encoding, and the reader resolves a slot and calls it.

**Why this direction, and not unifying the encodings.** Unifying them means
picking one meaning for one field and moving every writer and reader of the
other two — and the three are not variants of one idea. HOME's sector is a
position on a ring the engine resolves by angle; BROWSE's cell index is
row-major arithmetic over a virtual grid whose row count is unbounded;
PLAYLIST's packed int is a *deliberate* union of "which pane" and "where in
it", so that neither pane needs a store — unpacking it into two fields adds
bytes to `lk_core`, whose size is pinned to the byte by
`tests/test_text_raster.c`, and adds a second thing that can disagree with the
pane the picture is drawing. A unification is therefore not a rename: it is a
model change with a save-blob consequence, and it would have to move
`home_sel`, `browse.cursor` and the packing in the same commit. The readback
direction asks nothing of any of them: it moves one *decode site* onto the page
that owns it, which is the same move this whole file is about, and it leaves
every encoding, every frame hash, the save blob's `i16` layout
(`src/save.c`) and `sizeof(lk_core)` exactly where they were. If the encodings
are ever unified, that decision is free to happen later and this seam is where
it would land — it is not blocked by, and does not pre-empt, that choice.

### Declared, not obeyed — the state this table is in

**Nothing reads `caps`, `arc` or `param`.** No predicate exists, `layout.c`
`lk_layer_ind` still paints its `param = c->volume` default, and `input.c` still
switches on `c->screen`. Every frame in the gate is therefore byte-identical to
the commit before the fields appeared, and every golden hash is unmoved — which
is the evidence that the capabilities were *named* and nothing was *redrawn*.
The pixel move step 3 owes (below) has not happened, and re-baselining a frame
to make this declaration land would be evidence that it did.

### The value each row declares, and what it was read from

Read off the code that decides today, one row at a time. `caps` is the paint
fact, `param` is what `input.c` `lk_apply_rotation` does with a turn, `arc` is
what the band is supposed to be showing.

| row | caps | arc | param | read from |
|---|---|---|---|---|
| HOME | `MEDALLION` | `VOLUME` | `VOLUME` | `screens/home/page.c` `lk_home_draw` (the row's `draw` slot; calls `lk_medallion_draw`); `input.c:100-106` (a turn adds to `c->volume`); `layout.c:551-553` (the arc starts at `c->volume`) |
| BROWSE | `BEZEL` | `NONE` | `CURSOR` | `layout.c:261` (the back bar on every non-HOME screen); `input.c:108-148` (a detent is one cell, row-major); `browse.c` has no `lk_medallion_draw` call — the grid covers the centre |
| PLAYING | `MEDALLION \| WEDGES \| BEZEL` | `SEEK` | `SEEK` | `screens/playing/page.c` `lk_playing_draw` (the row's `draw` slot; calls `lk_medallion_draw`; the four dividers and the glyphs ARE the drawn control and the hit region, drawn by `lk_playing_dividers`/`lk_playing_glyphs` inside it); `layout.c:261`; `input.c:150-171`; `layout.c:552` (the borrow) |
| PLAYLIST | `LIST \| BEZEL` | `NONE` | `CURSOR` | `input.c:181-184` (one detent is one row); `layout.c:261` |
| HISTORY | `LIST \| BEZEL` | `NONE` | `CURSOR` | `input.c:185-188`; `layout.c:261` |
| SETTINGS | `MEDALLION \| BEZEL` | `NONE` | `NONE` | `screens/settings/page.c` `lk_settings_menu` IS the composer, nothing else; `layout.c:261`; `input.c:190-194` (no screen claims the wheel, so a turn is refused as `LK_REASON_NO_RING`) |

`LK_CAP_COVER` is on no row, and that is a measurement rather than a hole:
`layout.c:127` (`k_screen_cover`) is all zeroes — no screen blits a full-frame
cover since v0.12.0, and art reaches a screen only through the centre medallion,
which is `LK_CAP_MEDALLION`. The row stays because "which screens show art 1:1"
is a real capability a future screen could turn on.

**These flags are not a screen id under another name, and this table proves it:**
PLAYLIST and HISTORY carry an identical `(caps, arc, param)` triple and are two
different screens. What a flag says is checkable per screen by a predicate or a
pixel count, so it can be *wrong*; an id cannot.

### Where the declaration and today's paint disagree

Four rows declare `arc = NONE` while the shipped frame paints an arc on them.
`layout.c:551-553` starts `param` at `c->volume` and guards only `param > 0`, so
BROWSE, PLAYLIST, HISTORY and SETTINGS each paint a 16,448 BAM (90.35°) volume
indicator in the bezel band — `test_frame_golden.c:80-81` says so in as many
words ("the status band's volume and battery arcs on EVERY screen"). The
declaration states the capability (none of the four owns a volume control); the
pixels still show the default. That gap is the whole of step 3's pixel move and
is filed as `leafos.phantom-volume-arc`. It is also why PLAYING declares
`SEEK` while the code draws volume there for all but the ~`LK_PARAM_TICKS` after
a turn: the arc that follows the wheel is the capability, and the persistent
volume arc under it is the same defect wearing the other value.

### The medallion: three answers, and which one this field carries

Historically three, and they are not the same question:

1. **Paint** — does a live screen's face call the centre composer?
   `screens/home/page.c` `lk_home_draw`, `screens/playing/page.c`
   `lk_playing_draw`, `screens/settings/page.c` `lk_settings_menu` (which is the
   composer and nothing else). **Three.**
2. **Hit** — is a touch in the centre zone swallowed? `kestrel_screen_medallion`
   (`third_party/kin-engines/kestrel/views/generated/views.c:46-53`, consumed at
   `third_party/kin-engines/kestrel/src/hit.c:27` and `:61`) is 1 for PLAY and 0
   for the rest, and `input.c:238-244` feeds it every screen's centre. **One.**
3. **None** — no row anywhere said a screen *lacks* a medallion, which is how the
   flag came to exist with zero adopters.

`LK_CAP_MEDALLION` carries **axis 1**, the paint fact, because that is what the
layout will read (`lk_layout`'s step 3 draws "the medallion, if
`LK_CAP_MEDALLION`") and because axis 1 is the one that is true of three rows.
Axis 2 stays kestrel's and is *not* folded in: both facts are true at once —
HOME paints a medallion whose centre falls through to the top wedge
(`tests/test_core.c:3549-3556` pins exactly that) and SETTINGS paints one with
no wedge at all — so a single boolean would have to lie about HOME or SETTINGS
on one axis or the other. **The flag is therefore proposed and not wired**, and
step 4 is where the hit axis gets its own consumer. `radial.c:1387`
(`band_hub_face`) calls the same composer and is not a fourth answer: it is the
standalone radial renderer, which never runs on a live screen.

### The screen test each capability replaces

- `MEDALLION` → `tests/test_core.c:3492-3580` ("ONE medallion on every screen",
  whose item 3 probes HOME/BROWSE/PLAYING by hand) and the per-screen face
  prose in `tests/test_frame_golden.c:746-757`.
- `WEDGES` → `tests/test_core.c:3028` ("PLAYING wedges: kestrel's table") and
  `tests/test_browse.c:287` (zone `WEDGES` resolved for PLAY).
- `LIST` → `tests/test_screens_lists.c:624` ("the input wiring: the wheel is the
  cursor, the surface is the rows").
- `param` → `tests/test_core.c:2837-2908` ("the wheel is the CONTEXT PARAMETER":
  HOME volume, PLAYING seek, BROWSE cursor, each named by screen).
- `arc` → `tests/test_frame_golden.c:80-81`, the measured statement that the
  volume arc is on every screen.
- `BEZEL` → no screen test exists. The back bar's *geometry* is pinned
  (`tests/test_layers.c:311`, `test_core.c:118`) and its per-screen rule is one
  line at `layout.c:261`; the goldens are the only witness that it is drawn on
  five screens and not on HOME. A capability with no test of its own is exactly
  what a declared flag is for.
- `COVER` → `tests/test_core.c:2372` ("HOME's cover is the medallion circle, not
  the whole frame"), the 1:1-art absence stated as a measurement.

### Why the table is C and not generated

The table was generated from a JSON declaration once, and the argument that put
it there was that a hand-written table drifts the first time someone adds an enum
value. The migration did not know it would end six rows large. At six rows that
trade is the wrong way round: a second language, a code generator and a freshness
check (a `--check` row re-running the emitter to prove the committed header
matched the JSON that produced it) all existed to keep ONE declaration in step
with itself, and the declaration is now one `static const` array of designated
initialisers in `screens/table.h`, read by `lk_page` — one accessor, in the same
file, with no artefact in between.

It is a header rather than a `table.c` for a measured reason, and the reason is
the gate's: a row's initialiser names a function, and the compiler must be able
to see it. Defined in a TU of its own the array would be an `extern const` the
compiler cannot fold at the use site, and the module this repo publishes moves
by 61 bytes because one capability predicate stops inlining — which `npm test`'s
byte-drift row reports as a stale artefact. The table therefore sits where its
accessor inlines, and the shape is the previous one minus the emitter.

The C table buys what the emitter could not: **the compiler sees the hook
signatures.** A row names a function, so the initialiser is type-checked against
`lk_screen_page` in `table.h`, and a page whose hook drifted from the struct does
not build — where the emitter copied a name as text and could only re-generate and
diff to notice anything at all. The checks that used to be the generator's job are
now the compiler's or the gate's, and each says which it is:

| claim | where it is enforced |
|---|---|
| every `LK_SCREEN_*` id has a row | `screens/table.h`'s `_Static_assert` on the element count, the explicit `[LK_SCREEN_COUNT]` bound (a row past the enum does not compile), and `tests/test_screen_table.c` walking every id through `lk_page` — a gap row is zeroed, and that test rejects a row that draws nothing |
| row index == `LK_SCREEN_*` value | `_Static_assert` per id in `screens/table.h`: the enum is **wire-visible** (`input_state`, the wasm exports), so its order is frozen |
| every hook is callable with `lk_core *` | the compiler: a row's initialiser is checked against the struct, so no runtime check is added |
| a row that draws nothing is a build failure | `tests/test_screen_table.c`: a row with no `draw` names no frame slot at all, so the gate rejects it. It is a gate, not a `_Static_assert`, because reading a member of a `const` aggregate is not an integer constant expression to `arm-none-eabi-gcc` (measured: "expression in static assertion is not constant"); `screens/table.h`'s header carries the same note

### Inheritance, concretely

**The page is the caller; the layout is the library.** `src/screens/layout.c`
owns the chrome verbs and the status band — `lk_layout_wash`, `lk_layout_cover`,
`lk_layout_scrim`, `lk_layout_bezel`, `lk_layer_ind` (declared in
`screens/layout.h` and, for the band, `include/leafos/leafos_core.h`) — and each
page CALLS them in the order its picture needs:

```c
void lk_playing_draw(lk_core *c) {
  lk_layout_wash(c);          /* 1  the backdrop */
  lk_layout_cover(c);         /* 2  the 1:1 art site, where the row allows it */
  if (face_on) {              /* 3  the page's own face and centre */
    playing_rim(c);
    (void)lk_medallion_draw(c);
  }
  lk_layout_scrim(c);         /* 4  the touch scrim, OVER the face */
  if (face_on) {              /* 5  the controls, ABOVE the scrim */
    playing_controls(c);
    (void)lk_sketch_flush(c);
  }
  if (rows_on) { ... }        /* 6  the page's text rows */
  lk_layer_ind(c);            /* 7  the bezel and status band */
}
```

`lk_draw` (`src/draw.c`) no longer sequences any of that: it resets the
per-frame counters, calls the row's one hook through `lk_screen_draw_whole`,
closes the sketch segment the page may have left open and quantises. What the
layout still owns for EVERY screen is the chrome itself — the wash, the art
site, the scrim, the bezel and the band, with the status arc chosen by the row's
`arc` — and the ONE circle composer `lk_medallion_draw`. What the PAGE owns is
the ORDER, in particular where the scrim sits, which is an interaction decision
(`INTERACTION.md` §4c) and is MEASURED by `tests/test_settings_parity.c` rather
than trusted.

A page therefore draws its own picture and calls the layout's verbs; it chooses
the order, and there is no pass list left that could impose one.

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

1. **The table, over the existing functions.** The five hooks pointed at the
   functions that already exist (`home_ring_face`, `lk_browse_draw`, …).
   `lk_layer_*` keep their bodies and read the table instead of switching. No
   pixel may move; this step only replaces the *decisions*. (It landed with the
   table emitted from a JSON declaration; the rows are C now — see "Why the table
   is C and not generated" — and the rows themselves are unmoved.)
2. **Hoist the layout.** Move wash, cover, scrim, bezel and status band into
   `screens/layout.c` and delete them from `lk_draw` and `lk_layer_ind`. Still
   byte-identical.
3. **Capabilities get names.** `caps`, `arc` and `param` are declared in the
   rows of `src/screens/table.h`, so medallion, wedge band and parameter
   presence are each answered once instead of decided inline (three answers for
   the medallion, two for the wedges, and a parameter that is a DEFAULT rather
   than a capability).

   **IT LANDS IN TWO HALVES, AND THE FIRST HAS ALREADY LANDED WITHOUT MOVING A
   PIXEL.** The declaration half is in the table and nothing reads it yet
   (`lk_screen_page`'s `caps`/`arc`/`param`, and the section above naming the
   value each row carries and the code it was read from); every frame hash is
   unmoved, which is what proves it was a declaration. The wiring half is the
   one that MOVES PIXELS, BY DESIGN: the phantom volume arc that four screens
   paint because `param` starts at `c->volume` and is guarded only by `param > 0`
   (`src/screens/layout.c:551-553`, `lk_layer_ind`) goes out with it, so the frames it
   touched are re-baselined in the same change that names that reason — never to
   make a red run green. Do not re-baseline a frame while landing a declaration.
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
  run any time after step 1, since the table already names the hooks. (The
  table's own header used to call this "step 3": that is the old numbering, and
  under the queue's numbering it is this item.)

  **IT IS FINISHED: six of six ported, and THE DELETION LANDED.** HOME, PLAYING,
  BROWSE, PLAYLIST, HISTORY and SETTINGS each name a whole-frame hook. The
  SETTINGS port emptied the legacy column list; `leafos.screens-last-legacy-pass`
  was the commit after it, a deletion with its own gate and not a seventh port:
  it removed the four `lk_layer_*` routing functions (`lk_layer_gfx`,
  `lk_layer_text`, `lk_layer_menu`, `lk_layer_ctrl`) from `src/layers.c` and from
  `include/leafos/leafos_core.h`, the `gfx`/`menu`/`ctrl`/`text` columns and the
  `face` field from `lk_screen_page`, the `LK_PAGE_FACE_*` enum and the
  `lk_page_face` typedef, `lk_playing_gfx`/`lk_playing_ctrl`/`lk_playing_text`
  from `src/screens/playing/page.c`, and `lk_draw`'s five-pass `else` arm. So a
  row can never name a pass that no longer exists, and the five parity rows
  became FRAME PINS holding the numbers their comparisons proved.
- **The cursor** (one int, three meanings) was the last one and needed its own
  decision: either the page owns its cursor readback, or the encodings are
  unified. **It landed on the readback**, and the section above, 'The cursor:
  the page owns the readback, the encodings do not move', is the record: the
  `cursor` slot in `lk_screen_page`, one function per page in the unit
  that writes that page's encoding, `lk_screen_cursor` as the seam and
  `lk_selection` as its reader. Nothing was re-encoded, no field was added, and
  the gate's frame hashes, the save blob and `sizeof(lk_core)` are unmoved. It is
  the only slot besides `draw` that a row names besides `ind` (which is NULL on
  every row): `cursor` is asked, `draw` is called.

## What must not move

- the `LK_SCREEN_*` numbering (wire-visible)
- the three encodings of `c->selection`: HOME's ring sector, BROWSE's
  `row * LK_BROWSE_COLS + col`, and PLAYLIST's two panes packed into one int
  (a readback that needs to unpack it, or a field to hold a decoded pane, is a
  different change with a save-blob consequence)
- any committed frame hash, and now the FRAME PINS the parity rows became: the
  RGB222 panel hash, the RGB888 work-buffer digest, `gfx_ops`, `touched_pixels`
  and `cycles_est` for every state of every screen
  (`tests/test_*_parity.c`). Byte-identity is the gate for every refactor step
  above; step 3 re-baselines the frames it is meant to change, and names them —
  a pin is re-baselined only by a change that says which pixels it means to move
- the INTERACTION ORDER as a PAGE fact: the scrim sits between the page's face and
  its controls (`INTERACTION.md` §4c) because the page calls the layout's verbs in
  that order, and `tests/test_settings_parity.c` measures the position rather than
  trusting it
- integer-only, allocation-free, no clock in the draw path (`AGENTS.md` §2)

## The design-goldens switch: one environment variable, ctest's and node's own skip counts

While the composition is being redesigned the pins that hold its PIXELS are
what churn, and re-baselining them is a deliberate act in the commit that shows
what moved. `LEAFOS_DESIGN_GOLDENS` is the one switch that excuses them. It is
**opt-in**: unset, empty, or any value outside `1,true,yes,on` is the enforced
behaviour — exactly what every gate did before the switch existed — and the
tokens are the same in all five C test binaries and in `tests/leafos.test.mjs`.
Nothing was deleted to make room for it: each pin moved to where its runner can
count a skip, and every property beside it stays where it was.

**How a skip is made visible (the part the first attempt got wrong).** Both
runners have a skip primitive of their own, and both of them COUNT it:

- ctest — the pins are their own rows, and `SKIP_RETURN_CODE 77` is on each
  (`CMakeLists.txt`). Switched on, the binary returns 77, ctest records the row
  `***Skipped` and prints, WITHOUT `-V`, `The following tests did not run:` with
  the row names.
- node — the pins are their own `test(...)` calls with `{ skip: DESIGN_SKIP }`
  (`tests/leafos.test.mjs`), so node prints one `﹣ <name>` per skipped pin and
  `ℹ skipped N` in its own summary.

A `printf` from inside a PASSING test is discarded by ctest unless `-V`, and
that is why the previous attempt was invisible. Nothing here prints a count.

**The gate says it in one line.** `scripts/gate.sh` runs ctest (with
`--output-junit`) and then `node --test tests/*.test.mjs`, adds the two
runners' OWN skipped counts, and prints:

```
DESIGN MODE: 16 design golden(s) SKIPPED — green does not mean verified
```

With the switch unset the same line prints `0`, and a non-zero count there
FAILS the gate: an excused pin nobody asked to excuse. The count is never a
hand-kept list.

### What the switch may excuse — the DESIGN goldens

| row / test | pin | where |
|---|---|---|
| `golden-frames-core` | 10 core + 4 polar unbound scene hashes | `tests/test_core.c:261`, `:275` |
| ″ | bound PLAYING / PAUSED frames | `tests/test_core.c:1656`, `:1668` |
| `frame-golden-home-clock` | HOME + clock frame | `tests/test_frame_golden.c:342` |
| `frame-golden-playing-refusal` | PLAYING + refusal frame | `tests/test_frame_golden.c:343` |
| `radial-cover-hub` | the medallion rim's exact r 89..90 geometry | `tests/test_radial.c:1287` |
| `radial-armed-flash-golden` | armed-flash frame | `tests/test_radial.c:1822` |
| `radial-shadow-off-golden` | five polar label frames | `tests/test_radial.c:2699` |
| `status-band-label-pin` | HOME composed with the six sector words | `tests/test_layers.c:625` |
| `pack-no-mount-golden` | unmounted BROWSE + PLAYING frames | `tests/test_pack_bind.c:106`, `:107` |
| `pack-medallion`, `pack-medallion-fallback` | the decoded medallion frames | `tests/test_pack_bind.c:1008`, `:1095` |
| `pack-mounted-frames` | a mounted pack's BROWSE + PLAYING frames | `tests/test_pack_bind.c:1218`, `:1219` |
| node `native runner scenes: the 14 committed frames are pinned` | the 14 scene hashes | `tests/leafos.test.mjs:428`, `:195` |
| node `text-playing: unbound PLAYING is the committed frame` | unbound PLAYING | `tests/leafos.test.mjs:2121` |
| node `text-playing: the bound PLAYING and PAUSED frames are pinned` | `TEXT_BOUND_NOWPLAY` / `_PAUSED` | `tests/leafos.test.mjs:2128` |
| node `text-playing: the scrub frames carry the rows too` | `TEXT_BOUND_CD_HOVER` / `_CD_SPIN` | `tests/leafos.test.mjs:2180` |
| node `history fixture: the committed image is the locked sha256` | the committed image's sha256 | `tests/leafos.test.mjs:2530` |

### What it may never excuse — CORRECTNESS, enforced in every mode

These rows carry no `SKIP_RETURN_CODE` and never read the variable, and where a
pin shared a binary with them the binary was split in two (`core-gate` vs
`golden-frames-core`, `status-band-placement` vs `status-band-label-pin`)
rather than excusing the whole file:

- wasm parity and byte drift — `tests/leafos-wasm-parity.test.mjs` (the
  committed `dist/leafos-core.wasm` against a fresh build), and the
  native-vs-wasm comparisons in `tests/leafos.test.mjs`;
- the pin / op-surface record — `tests/leafos-op-surface.test.mjs`, run as its
  own gate step;
- pack integrity — `pack-mount`, `pack-refusals`, `pack-tiles`,
  `pack-tile-fallback`, `pack-reach`, `pack-remount` (`tests/test_pack_bind.c`);
- the work counts — `radial-budget`, `radial-scroll-budget`, and the scroll
  rows' tick counts (`tests/test_radial.c`);
- the glyph pins — `TEXT_GOLDEN_HASH`, `RASTER_FRAME`, `RASTER_SHADOW_FRAME`,
  and the `text-run-*` / `text-raster-*` / `text-shadow-*` rows: they pin a
  component's own output, which a composition change does not move;
- every PROPERTY stated next to a pin: the aperture, the flush edge, the rim's
  bucket count, `textAnalyseDiff`'s band/hub/tab partition, the `notEqual`
  "ink appears" checks, the D5 determinism `memcmp`, the two `--gate status`
  holders above, and ctest's `math-gate`, `pen-gate`, `status-band-clock`,
  `status-band-placement` and the rest of the property rows.

### What a design change still owes

Green under the switch is NOT a verified green, and it is not a design change:
a pixel change also moves `dist/leafos-core.wasm`, so the artefact must be
re-published (`scripts/build-leafos-wasm.mjs`, then `npm run pin` — AGENTS.md
§3: the pin is derived, never hand-edited) or the byte-drift gate stays red,
and the pins excused here must be re-baselined by the commit that shows what
moved.
