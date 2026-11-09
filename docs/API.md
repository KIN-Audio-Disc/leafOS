# API — the sketch language, stolen from p5 where p5 is right

The contract for what a sketch author writes. It is deliberately shaped like p5.js,
and the shapes are named below with the file to read if you disagree. Where p5's
answer does not survive contact with a fixed-memory device, this file says so and
says what replaces it — an honest refusal, not a silent difference.

Read with `SCREEN.md` (one layout, one page per screen). That file owns *where* a
screen lives; this one owns *what you write inside it*.

## The one thing to steal first

p5 has no Screens. What it has, and what this file is about, is an **object model**:
a small handle over a buffer you can modify in place, with methods that take the
object and return the object mutated. That is the whole of `p5.Image`
(`src/image/p5.Image.js`):

```js
class Image {
  constructor(width, height) { this.width…; this.height…; this.pixels = []; }
  loadPixels()            { /* fill this.pixels from the backing store  */ }
  updatePixels(x, y, w, h){ /* commit ONLY that rectangle back           */ }
  get(x, y)      { return [r, g, b, a]; }   /* one pixel  */
  set(x, y, c)               { /* write one pixel into this.pixels */ }
  get(x, y, w, h){ return new Image(…) }    /* a REGION — allocates   */
  resize(w, h) · copy(…) · mask(…) · filter(…) · blend(…)
}
```

Three properties of that design are why it is worth copying:

1. **The handle is not the pixels.** `width`/`height`/format describe a buffer the
   object borrows. Copying the handle is cheap; the bytes never move.
2. **Mutation is in place, and the mutator is the object.** You do not build a new
   image to change one; you call a method on the one you have.
3. **Region discipline is explicit.** `updatePixels(x,y,w,h)` exists because
   committing a rectangle is the difference between fast and unusable. p5 makes
   you say which rectangle, and the docs say why.

## The leafOS translation

C has no classes, so "methods" become functions taking the handle by pointer, and
the pure ones take it by value. That is the whole translation; the *shape* is p5's.

```c
typedef struct {
  uint16_t      w, h;
  uint8_t       format;   /* LK_FMT_RGB444 | LK_FMT_RGB222 | LK_FMT_RGB888 */
  uint16_t      stride;   /* bytes per row — the source may be padded      */
  const uint8_t *px;      /* BORROWED. never owned, never freed, never copied */
} lk_image;
```

| p5 | leafOS | why |
|---|---|---|
| `createImage(w,h)` | `lk_image_new(buf, w, h, fmt)` — **the caller owns the buffer** | no allocation after init (`AGENTS.md` §2) |
| `img.width`, `img.pixels` | `img.w`, `img.px` | fields are the interface; no accessor ceremony |
| `img.loadPixels()` | nothing — the buffer *is* the pixels | there is no canvas read-back to pay for |
| `img.updatePixels(x,y,w,h)` | `lk_image_touch(img, x, y, w, h)` marks dirty lines | the canvas already tracks dirty lines; this is the same idea, named |
| `img.get(x,y)` → `[r,g,b,a]` | `lk_rgba c = lk_image_at(img, x, y)` | by value, one pixel, no array |
| `img.set(x,y,c)` | `lk_image_put(writable, x, y, c)` | same, in place |
| `img.get(x,y,w,h)` → new Image | `lk_image_region(dst, src, …)` — **you supply dst** | the p5 version allocates; ours cannot |
| `image(img, x, y)` | `lk_image_draw(canvas, img, x, y, opacity)` | p5's global draw call |
| `img.resize(w,h)` | `lk_image_draw(..., dst_rect)` — the draw scales | resizing a handle would need a second buffer |
| `img.filter(F)` | **refused** | a filter is a per-pixel pass over a buffer we do not own; if wanted it is a `lk_image_filter(dst, src, F)` with an explicit destination |
| `_modified` | `img.rev` — bumped by `lk_image_put`/`touch` | invalidation without a GL texture to upload |

**Chaining is NOT copied.** `v.add(w).mult(2)` needs a return-by-reference idiom C
does not have, and the workspace already learned that lesson in `lk_vec2`: provide
a by-value pure form (`lk_vec2_add(a, b)`) and, where mutation reads better, a
by-pointer form with an explicit name (`lk_vec2_add_to(&a, b)`). Chaining is
syntax sugar; the mutation model is the substance, and we take the substance.

**`p5.Graphics` is NOT copied yet.** An offscreen render target is a real gap, and
inventing one before a screen needs it would be the "unused primitive is dead code"
mistake this workspace made three times in one session.

## The rest of the p5 object set

| p5 | leafOS | state |
|---|---|---|
| `p5.Vector` | `lk_vec2` | **exists** (`leafos_vec2.h`), composes from `lk_math` |
| `p5.Color` | `lk_rgba`, `lk_cpaint` | **exists**; `lk_hsb` for the HSB modes |
| `p5.Image` | `lk_image` | **missing — this file is its contract** |
| `p5.Font` | the `font_face` op + `lk_text_draw_styled` | exists; a face is bound, not loaded at draw time |
| `p5.Table` | the pack (pica rows) | exists as the pack reader; not exposed as a sketch type |
| `p5.Element`, `p5.MediaElement` | **refused** | no DOM, no network (`SCREEN.md`, `AGENTS.md` §2) |
| `p5.Framebuffer`, `p5.Shader` | **refused** | no GPU |

## The sketch language

One prefix, p5's names, p5's semantics. The pen is state; the draws consume it.

```c
/* state — p5 names, one prefix, no exceptions */
lk_fill(rgba)      lk_no_fill()      lk_stroke(rgba, weight)   lk_no_stroke()
lk_alpha(a)        lk_stroke_weight(w)
lk_push()          lk_pop()
lk_translate(dx,dy) lk_rotate(bam)   lk_scale(n)

/* draws */
lk_rect(x,y,w,h)   lk_circle(cx,cy,r)  lk_ellipse(cx,cy,rx,ry)
lk_line(x0,y0,x1,y1) lk_arc(cx,cy,r,a0,a1) lk_ring(cx,cy,r)
lk_triangle(...)   lk_polygon(pts,n)   lk_curve(pts,n,tol)
lk_text(str,x,y)   lk_image_draw(img,x,y,opacity)
```

Today these exist as `lk_pen_fill`, `lk_pen_ring`, `lk_pen_ellipse`, … The rename
is **not cosmetic and not urgent**: `lk_pen_*` is honest while a pen object is
what you hold. It becomes `lk_*` when the pen becomes implicit — i.e. when a page
receives a context instead of a `lk_sketch_pen *`. That is a one-line-per-call
change with a byte-identical gate, so it should ride with the page migration
(`SCREEN.md` step 3), not before.

## What a page receives

Not the pen, not the canvas:

```c
LK_PAGE(home, LK_SCREEN_HOME, .name = "BACK", .caps = LK_CAP_MEDALLION,
        .gfx = gfx, .ctrl = ctrl)
```

Inside `gfx(lk_core *c)` the page draws with the sketch language, and the pen
object is obtained from the core — one owner, so a page cannot invent a second
pen and disagree with the frame.

## The C guarantees we do not spend

p5's ergonomics come from a language with garbage collection, dynamic typing,
closures and an interpreter. **None of that is the part we are copying.** Every
line below is a guarantee the API must keep, with the mechanism that keeps it —
and every p5 convenience that would cost one is refused by name.

| guarantee | mechanism | what p5 does that we refuse |
|---|---|---|
| **No hidden allocation** | a handle borrows: `const uint8_t *px`; the caller owns every buffer | `createImage` allocates; `get(x,y,w,h)` returns a new Image; `resize` swaps a canvas |
| **Fixed, known size** | `_Static_assert(sizeof(lk_image) == 12)`; no vtable, no RTTI, no hidden `this` | a JS object's shape is a runtime fact |
| **Compile-time checking, not runtime dispatch** | one prototype per operation: `lk_image_put(img,x,y,c)` AND `lk_image_copy(dst,src,…)` are separate functions | `img.set(x, y, number \| array \| Color \| Image)` switches on the argument's *type at runtime* |
| **`const`-corrected borrowing** | a read-only handle cannot be written through: the compiler refuses | nothing in JS is `const` in this sense |
| **No string keys, no string compares** | a collation is an index (`LK_TOKEN_SELECTION`), a column is an offset | `p5.Table.getColumn("title")` compares strings per row |
| **Errors are values** | every mutator returns `int`; 0 is ok, anything else is a named refusal — the `lk_pen_*` contract | JS throws; a try/catch is not available and should not be simulated |
| **Static initialisation only** | the page table is a `const` initialiser; nothing runs at startup | constructors run at load time |
| **Deterministic layout** | integers, fixed stride, no floats in any draw path | p5 passes floats and lets the backend round |
| **No callbacks, no closures** | a hook is a function pointer with a fixed signature; no capture | p5's `preload`, promises, `await loadImage` |
| **Fixed panel, fixed tick** | 240x240 and 60 Hz are compile-time facts | `createCanvas(w,h)`, `frameRate(f)`, `noLoop/redraw` |

### The one place this design DOES cost something, stated

The page table is a **function-pointer table**, so `lk_draw` reaches each page
hook through an indirect call — up to five per frame, which the compiler cannot
inline. That is the price of "a screen is a directory", and it must be paid honestly
rather than pretended away:

- the table is `static const`, so it lives in `.rodata` and costs no RAM
- the hooks are still `static` functions where possible, so within a page the calls
  inline normally; only the five entry points are indirect
- **the frame's cost is measured before and after** — `gfx_ops` and the test
  binary's cycle figure — and if five indirect calls per frame matter on the
  target, the answer is to keep the table for *authoring* and let a build step
  emit a `switch` over the same rows, not to abandon the structure.

That is the only trade in this file. Everything else is strictly cheaper than the
status quo, because the status quo asks 43 scattered questions where this asks one
table row.

## Rules this file is bound by

- integer only, no float, no libm in any draw path (`AGENTS.md` §2)
- no allocation after init; a handle borrows, it never owns
- the frame is a pure function of state — a mutator changes state, a draw reads it
- one authority per fact: a capability lives in `lk_screen_page.caps` (`SCREEN.md`),
  never as an inline test on the screen id

## What to build, in order

1. `lk_image` — the handle, `at`/`put`/`region`/`touch`/`draw`, and its gate: an
   image drawn into a work buffer is byte-identical to the direct `c_*` path, and
   `lk_image_draw` of the pack's MEDALLION equals what the medallion sampler draws
   today. This is the class the cover-art work needs.
2. The rename, riding the page migration.
3. `lk_image_filter` **only if** a screen asks for one.
