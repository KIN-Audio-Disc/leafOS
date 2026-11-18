# GRAPHICS API — wire, operations, renderer, sketch

The front end of leafOS has four layers. Keeping them separate is the whole
design: a page should read like a p5 sketch, the wire should stay a frozen byte
contract, and there should be exactly one rasteriser.

```
 SKETCH (one page.c today, one AssemblyScript page tomorrow)
   calls fill(), stroke(), rect(), circle(), text(), background(), push()
        |
        v
 OPERATIONS (the p5-shaped API: style state + typed drawing commands)
   resolves rectMode/colourMode, holds fill/stroke/text state,
   decides which wire ops express the command
        |
        v  ops bytes into a bounded arena
 WIRE (kin-engines/gyrfalcon/ops/ops.json, generated emit/layout/wire files)
   opcode + payload fields + CRC + END_FRAME; the mirror and golden artefact
        |
        v  gfx_exec_frame()
 RENDERER (gyrfalcon executor + c_* verbs, one work buffer)
   clip, aperture, alpha, dirty lines, dither, quantise to RGB222 panel frame
```

## 1. The distinction, stated once

| Layer | Owns | Does NOT own | Authority |
|---|---|---|---|
| **Wire** | opcodes, payload layout, framing, CRC, which op is supported/refused | style state, units, p5 semantics | `kin-engines/gyrfalcon/ops/ops.json` |
| **Operations** | style record, `push`/`pop`, modes, colour conversion, command names, op selection | pixels, framing, CRC | this document + the AS/C API |
| **Renderer** | rasterisation, clip, alpha, dithering, quantisation, cost | page layout, p5 modes, wire framing | gyrfalcon C API and executor |
| **Sketch** | the picture: constants, state-to-commands, draw order | op bytes, pixels | `screens/<name>/page.c` |

A wire op is a byte-level verb, e.g. `0x51 pen_rect` or `0xC3 text_styled`.
An operation is a front-end call, e.g. `rect(30, 20, 55, 40, 8)` or
`text("PLAYLIST", 59, 30)`. One operation may emit several ops (state + draw),
or none (a style-only call). The renderer never sees a p5 concept; the sketch
never sees an opcode.

## 2. The p5 model we are copying

From the pinned reference (`external/references/p5js`, `v2.4.0`):

- **Style state lives on the renderer/context, not on each shape.**
  `p5.Renderer.js` declares `states` with `fillColor`, `strokeColor`,
  `strokeSet`, `fillSet`, `strokeWeight`, `rectMode`, `ellipseMode`,
  `imageMode`, `textFont`, `textSize`, `textAlign`, `tint`. Setters such as
  `fill(...)`, `stroke(...)` and `strokeWeight(...)` mutate that record; draw
  calls read it. Our operations layer keeps one equivalent record per frame.
- **`push()` / `pop()` are a diff stack.** `p5.Renderer.push()` stores
  `states.takeDiff()`; `pop()` applies the previous diff back
  (`src/core/States.js`). Our wire already has push/pop ops; the operations
  layer mirrors the same pattern in typed state.
- **Modes are resolved before emission.** `rect(x,y,w,h)` and `circle(x,y,d)`
  call `modeAdjust(...)` using `rectMode`/`ellipseMode` before reaching the
  renderer (`src/shape/2d_primitives.js`). The wire gets resolved geometry only.
- **Custom shapes are vertex streams.** `beginShape()` resets a `Shape`,
  `vertex`/`bezierVertex`/`splineVertex` append, `endShape()` draws it
  (`p5.Renderer.js`). This maps to `polygon`/`curve` ops, not to a new rasteriser.
- **`p5.Graphics` is a surface, not a second renderer.** It owns a renderer,
  width/height, `reset()` and `pixelDensity()`; it can be drawn with `image()`.
  Our medallion snapshot and off-screen art buffers are the same idea.
- **Colour has modes.** `colorMode(RGB|HSB|HSL)` is an operation-layer concern;
  the wire carries RGB888. leafOS already has integer HSB in `src/hsb.c`; HSL
  belongs in the operations layer until an op needs it.

## 3. Command map

| p5-shaped operation | Operations-layer work | Wire ops (today) | Renderer verb |
|---|---|---|---|
| `background(c)` | resolve colour | `clear` / `fill_rect` | `c_clear` / `c_rect` |
| `fill(c)` / `noFill()` | set state diff | `fill`, `pen_rgb888`, `no_fill` | pen state |
| `stroke(c)`, `strokeWeight(w)` | set state diff | `stroke`, `pen_rgb888`, `stroke_weight` | pen state |
| `rect(x,y,w,h,r?)` | apply `rectMode`, corner radii | `pen_rect` or `round_rect` (0x03) | `c_rect` / `c_round_rect` |
| `rect(x,y,w,h)` outline | apply mode | `rect_outline_rgba` (0xC6) | `c_rect_outline` |
| `circle(x,y,d)` | `ellipseMode`, d→r | `pen_disc` (0x82) / `ring` (0x4B) | `c_disc` / `c_ring` |
| `arc(x,y,w,h,a0,a1)` | normalise angles | `arc` (0x4C) / `polygon` (0x4E) | `c_arc` / `c_polygon` |
| `line(...)`, `point(...)` | resolve stroke | `line_rgba` (0xC5), `point_rgba` (0xC7) | `c_line`, `c_point` |
| `triangle`, `quad`, `beginShape` | vertex list | `triangle` (0x08), `polygon` (0x4E), `curve` (0x4F) | `c_triangle`, `c_polygon`, `c_curve` |
| `text(str,x,y)` | layout, align, font | `text_styled` (0xC3), `font_face` (0x84) | `c_text` + atlas |
| `image(img,x,y)` | resource id + box | `blit` (0x07), `res_*` (0x80–0x83) | resource store |
| `push()` / `pop()` | state diff stack | `push` / `pop` (0x45/0x46) | state stack |
| `colorMode(HSL)` | convert to RGB888 | none until emission | none |
| `shadow(...)`, `gradient(...)` | style records | new ops required (§6) | new engine verbs |

## 4. Data structures

The operations layer keeps four small records, all integer-only, allocation-free
after init, and byte-identical across hosts:

```
Style { fill: Color, stroke: Color, stroke_weight: u8,
        rect_mode: u8, ellipse_mode: u8, text_align: u8,
        text_size: u8, tint: Color, colour_mode: u8 }

Color { r: u8, g: u8, b: u8, a: u8 }        // wire always RGB888 + alpha
StateDiff { key: u8, previous: Color|u8 }   // push/pop, as in p5 States

Graphics { width: u16, height: u16, pixels_or_resource: handle }
```

A frame is `Style` + an op stream. The wire carries no colour mode, no p5 mode
and no shape name — only resolved numbers.

## 5. AssemblyScript target

The end state is an AssemblyScript module exposing a p5-shaped surface:

```ts
export class Sketch {
  constructor(g: Graphics) {}
  setup(): void {}
  draw(): void {}
}
```

`Graphics` exposes `background`, `fill`, `noFill`, `stroke`, `noStroke`,
`strokeWeight`, `rect`, `circle`, `ellipse`, `arc`, `line`, `point`, `triangle`,
`quad`, `beginShape`/`vertex`/`endShape`, `text`, `textAlign`, `textSize`,
`image`, `push`, `pop`, `colorMode`, plus the new shadow/gradient styles. Each
method validates its arguments, resolves modes, then appends ops to a bounded
buffer. No DOM, no floats in the hot path, no second rasteriser.

Migration rule: a page moves from `page.c` to AssemblyScript only when its op
bytes and resulting frame hash are byte-identical to the C page. The device
still executes the wire through gyrfalcon; the WAMR glue question
(`template.wasm-glue`) remains a separate owner decision. The website can run
the same AS module directly because it consumes the same wire.

## 6. Shadows, HSL gradients and shapes

- **Shapes**: `round_rect`, `ellipse`, `triangle`, `polygon` and `curve` are
  already on the wire. New shapes are new op rows plus engine verbs, not new
  page-local painters. A page-local helper may compose ops from existing verbs
  when the composition is byte-identical.
- **HSL gradients**: `colorMode(HSL)` is operation-layer conversion into RGB888.
  The wire has `gradient_linear` (0x09) and `gradient_radial` (0x0A) rows but
  both are refused with a reason because the engine only has an axis-aligned
  two-endpoint paint. Making them real means: a multi-stop engine paint, an
  executor case, generated artefacts and parity tests — then the operations
  layer can emit them. Until then a gradient is a named refusal, never a
  fake made of bands in a page.
- **Text shadows**: leafOS already has a 12-byte shadow record and a second
  MSDF sample (`docs/GLYPH_RUN.md` §4.1). To put it on the wire, add a shadow
  style op (offset, blur, grow, opacity, colour slot); the executor replays the
  coverage with the shifted pen. This must be gated against the existing
  shadow tests before any page emits it.

All three follow the same rule as native RGB888 ops: new op rows in
`ops.json`, one rasteriser, byte-identity proof, pin cascade. Nothing is
rendered twice — once by the front end and again by the engine.
