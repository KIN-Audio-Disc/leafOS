/* leafos_pen.h — lk_pen: the drawing pen as WIRE STATE, not a draw argument.
 *
 * WHY THIS EXISTS. There are 26 call sites in this tree that build a paint
 * inline as `lk_cpaint_solid(ink)` and hand it to a verb as an argument:
 *
 *   c_line(&c->cc, x0, top, x1, top, lk_cpaint_solid(rule_ink));
 *   c_ring(&c->cc, cx, cy, r, t, lk_cpaint_solid(sel_ink(c, ALPHA)));
 *
 * That shape is why the sketch layer has no stroke, no weight and no state
 * scoping: a colour that is per-call cannot be a state, and a state that is
 * not on the wire cannot be replayed. The KDP v2 op table (gyrfalcon 0.7.0)
 * carries the pen as STATE ops — push/pop/fill/no_fill/stroke/no_stroke at
 * opcodes 0x45-0x4A (69-74) and the four draws that CONSUME it at 0x4B-0x4E
 * (75-78, ring/arc/ellipse/polygon) — and the executor is wired to all ten.
 * So this kit is a WRAPPER: every entry point appends the op that means the
 * thing, and the frame is produced by the one rasteriser from those bytes.
 *
 * WHAT THIS IS NOT, and this is the whole point of the file: a pen that
 * expands to a per-op colour is the SECOND VOCABULARY the drawing backlog was
 * blocked on three times. Nothing here ever writes a colour into a draw op.
 * A draw op on this wire has no colour field to write into.
 *
 *   lk_pen verb        wire op (opcode)        wasm import
 *   ------------------ ------------------------ ------------------------
 *   lk_pen_fill        fill        (0x47/71)   player.fill
 *   lk_pen_no_fill     no_fill     (0x48/72)   player.no_fill
 *   lk_pen_stroke      stroke      (0x49/73)   player.stroke
 *   lk_pen_no_stroke   no_stroke   (0x4A/74)   player.no_stroke
 *   lk_pen_weight      stroke      (0x49/73)   player.stroke  [see WEIGHT]
 *   lk_pen_push        push        (0x45/69)   player.push
 *   lk_pen_pop         pop         (0x46/70)   player.pop
 *   lk_pen_ring        ring        (0x4B/75)   player.ring
 *   lk_pen_arc         arc         (0x4C/76)   player.arc
 *   lk_pen_ellipse     ellipse     (0x4D/77)   player.ellipse
 *   lk_pen_polygon     polygon     (0x4E/78)   player.polygon
 *   lk_pen_alpha       pen_alpha   (0x50/80)   player.pen_alpha
 *
 * ALPHA (op 80, gyrfalcon 0.9.0) is the pen's coverage — ONE u8 that
 * multiplies BOTH halves of the pen, applied by the executor at the single
 * place a pen becomes a paint (src/ops_exec.c pen_paint). It is a SEPARATE
 * state op and not a field on `fill`/`stroke` because those payloads are
 * frozen: appending a byte to them is a wire VERSION break, while a new
 * opcode is additive. So the wrapper keeps them separate too — alpha has its
 * own verb and is never folded into lk_pen_stroke's arguments, and no other
 * verb sends an alpha.
 *
 * WHAT ALPHA DOES NOT FIX, stated here because it is the next blocker and not
 * this one: the pen's colour is still RGB565. A site holding an 8-bit ink
 * (leafos' SELECTION token is 80,140,255) still cannot move to the pen byte
 * for byte, because 80 is not an RGB565 expansion (gfx_rgb565_from_rgba then
 * gfx_rgb565_to_rgba answers 82,142,255). That is a colour-field question,
 * measured at src/layers.c lk_playing_face, and it is why the five stroking
 * sites are still inline — see "THE STROKING FIVE" at the end of this file.
 *
 * The frame is the caller's, exactly as for the bare writer: gfx_op_begin(),
 * a clear (gfx_emit_clear — a legacy colour-bearing op, not a pen op), the
 * pen's ops, gfx_op_end(), then gfx_exec_frame(). One pen = one frame, for
 * the same reason one writer = one frame.
 *
 * COLOURS ARE THE WIRE'S TYPE: a 16-bit RGB565 word, converted to the
 * engine's lk_rgba at the point of use by gfx_rgb565_to_rgba — the same one
 * conversion the executor does. The EXACT identity this kit promises, and
 * the one the pen gate measures, is
 *
 *   lk_pen_fill(pen, C); lk_pen_ellipse(pen, ...)
 *     == c_ellipse(c, ..., lk_cpaint_solid(gfx_rgb565_to_rgba(C)))
 *
 * byte for byte. It is NOT a promise that an arbitrary 8-bit-per-channel
 * lk_rgba survives: the wire's colour field is 565, so it cannot. REPORTED,
 * not papered over: a caller holding lk_rgba must say
 * gfx_rgb565_from_rgba(ink) and accept the quantisation, or the wire's colour
 * field has to widen. See "THE 26-SITE MIGRATION" below.
 *
 * DEFAULTS, and they are the canvas' own: FILL ON with colour 0 (black),
 * STROKE OFF with colour 0 and weight 0. c_init establishes exactly that
 * (gyrfalcon_color.h lk_pen), which is why lk_pen_init emits NO op — a sketch
 * that draws before it sets a pen must still paint, and the pen gate asserts
 * that default rather than assuming it.
 *
 * THE PEN HOLDS NO RENDER STATE. The pen, the blend mode and the clip rect
 * live in lk_ccanvas, and push/pop save and restore them there; nothing in
 * this kit simulates that. There is exactly ONE piece of producer-side state
 * and WEIGHT is why:
 *
 *   WEIGHT. The wire's `stroke` op carries colour AND weight together (u16 +
 *   u8), which is deliberate — "a second source for either is how the wire
 *   grows a vocabulary inside itself" (ops.json). But strokeWeight(w) changes
 *   the thickness alone, so the producer must compose one `stroke` op from a
 *   remembered colour. So lk_pen remembers the stroke triple (colour, weight,
 *   enable) — the WIRE's three fields, no more, never the fill's — and
 *   lk_pen_push/lk_pen_pop save/restore it in lockstep with the ops they emit,
 *   or a weight() after a pop would name the colour the popped scope had.
 *   The mirror is 4 bytes a level and it decides no pixel; it only answers
 *   "which colour goes in the next stroke op".
 *   REQUEST (gyrfalcon, not this repo): a weight-only wire op — or splitting
 *   `stroke` into colour and weight ops — deletes this mirror and the depth
 *   bookkeeping with it. Until then, this is the smallest honest way to put a
 *   compound op behind a scalar setter.
 *
 * REFUSALS ARE THE EXECUTOR'S, COUNTED AND NAMED. Nothing here pre-validates
 * an argument the wire would accept: a ring with the stroke off is EMITTED,
 * the executor refuses it by name and counts it in gfx_exec_result
 * (first_skipped_opcode / first_skipped_reason), because a bridge that
 * answers -1 without calling the core is how a refusal that did not exist
 * once got documented. The return values below report the EMIT (GFX_OP_OK /
 * GFX_OP_FULL / GFX_OP_BAD_ARG, gyrfalcon_ops.h), never a judgement about
 * geometry: a radius the verb draws nothing for is still a successful emit.
 *
 * The one place a type does the refusing is the polygon count, and it refuses
 * nothing the wire can express: `count` is a u8 because the wire's count
 * field is a u8, so no representable count is truncated. A count of 0, 1 or 2
 * is emitted and the executor skips it by name ("fewer has no interior").
 *
 * DEPTH. LK_PEN_SCOPE_MAX is LK_COLOR_STATE_MAX (== GFX_STATE_MAX, 8). A
 * ninth push is EMITTED and refused by the executor (state_refused), and the
 * mirror does not save — so the pop that follows closes the eighth real scope,
 * exactly as the canvas does. State is FRAME-scoped: an unbalanced push
 * unwinds at END_FRAME and is counted (state_unwound), never carried into the
 * next frame.
 *
 * DETERMINISM (§2 / I2, I4). A value struct the caller owns: no allocation,
 * no static mutable state, no float, no libm, no clock. The same call
 * sequence emits the same bytes on every host and every run, and the frame is
 * a pure function of them (the pen gate runs the sequence twice and compares
 * both the op bytes and the pixels).
 *
 * THE 26-SITE MIGRATION is a SEPARATE item and not this file's job: it must
 * be a no-op frame for frame, which the 565 colour field makes a real design
 * question (an lk_rgba token like 0xAA cannot round-trip through RGB565 —
 * gfx_rgb565_from_rgba then gfx_rgb565_to_rgba moves it to 0xAD). That
 * question belongs to the migration, with the goldens in front of it. This kit
 * is the vocabulary; nothing in src/draw.c, src/radial.c or src/layers.c is
 * touched by it.
 *
 * THE STROKING FIVE, and why op 80 did not move them. Five sites in this tree
 * feed a stroking verb — c_ring at src/layers.c lk_playing_face and at
 * src/radial.c band_bezel, c_arc three times in lk_layer_ind — and they are the
 * only paint sites pen state can ever carry. 0.9.0's pen_alpha removes the
 * ALPHA half of the old blocker (their 96, 128 and 255 all round-trip exactly
 * through op 80, proved by c_pen_alpha reading each back) but not the COLOUR
 * half: their ink is the 8-bit SELECTION token (80,140,255) and the pen's
 * colour field is RGB565, which decodes that back as 82,142,255. A pen-driven
 * version of any of them therefore moves the RGB888 work buffer, and three of
 * the five move RGB222 panel bytes under the shipped dither. Re-measured at
 * the 0.9.0 pin: migrating all five turns eight committed ctest rows red (both
 * coarse hashes plus the pack goldens), so the gate DOES cover four of the
 * five; the known-battery arc (no test arms battery_known) and band_bezel's
 * flash ring (no golden arms a tap flash) stay green while their pixels move.
 * The full write-up, with the byte counts, is at src/layers.c lk_playing_face
 * and src/radial.c band_bezel. They stay inline until the pen carries a colour
 * that round-trips — an 888 pen colour op, or a palette pinned to RGB565
 * expansions at the source (a deliberate, owner-level re-baseline). */
#ifndef LEAFOS_PEN_H
#define LEAFOS_PEN_H

#include <stdint.h>

/* gfx_op_writer, gfx_emit_*, gfxi_put_*, GFX_OP_OK/FULL/BAD_ARG, the wire
 * opcode constants, and (through gyrfalcon_color.h) lk_ccanvas and
 * LK_COLOR_STATE_MAX. The generated header is part of gyrfalcon's public
 * surface (gyrfalcon/CMakeLists.txt), so this is the pin's own type, not a
 * copy of it. */
#include "gyrfalcon_ops.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Open state scopes the mirror can remember. Same number as the canvas' own
 * stack (LK_COLOR_STATE_MAX == GFX_STATE_MAX), asserted in src/pen.c — a
 * mirror shallower than the wire's stack would restore a colour the canvas
 * had already moved past. */
#define LK_PEN_SCOPE_MAX LK_COLOR_STATE_MAX

/* The pen. Caller-owned, passes by pointer, holds a pointer to the caller's
 * writer and the stroke mirror described above. Nothing in it is allocated
 * and nothing in it is shared: two pens in one process cannot interfere.
 *
 * THE TYPE IS lk_sketch_pen, NOT lk_pen, and that is not a whim: the pin
 * already owns the name `lk_pen` for the CANVAS' pen (gyrfalcon_color.h), the
 * five state fields a draw reads. These are the same concept from the two
 * sides of the wire — the engine's copy is the reader's, this one is the
 * producer's — so a second type called lk_pen is a redeclaration, not a
 * namespace. The verbs keep the lk_pen_ prefix: they are the pen's vocabulary,
 * and nothing else in the tree defines them. */
typedef struct {
  gfx_op_writer *writer; /* the frame being built; NULL (or a writer that is
                          * not open) = every verb reports the emitters' own
                          * GFX_OP_FULL and appends nothing */
  /* THE MIRROR — the wire's three stroke fields, and only because `stroke` is
   * compound (see WEIGHT in the header comment). */
  uint16_t stroke_colour; /* RGB565, as last emitted */
  uint8_t stroke_weight;  /* u8, as last emitted */
  uint8_t stroke_on;      /* 0 = the last stroke verb on the wire was a
                           * no_stroke (or nothing has run) */
  uint8_t depth;          /* scopes the mirror has open, 0..LK_PEN_SCOPE_MAX */
  struct {
    uint16_t stroke_colour;
    uint8_t stroke_weight;
    uint8_t stroke_on;
  } saved[LK_PEN_SCOPE_MAX];
} lk_sketch_pen;

/* Bind a pen to the frame `writer` is building. EMITS NOTHING: the canvas'
 * default pen (fill ON, stroke OFF) is already the wire's, so a sketch may
 * draw before it touches a pen verb. The mirror starts at that same default.
 * A NULL `writer` is accepted — gfx_op_reserve answers NULL for a writer that
 * is NULL, bufferless or closed, so every verb reports GFX_OP_FULL and the pen
 * never dereferences it blind. */
void lk_pen_init(lk_sketch_pen *pen, gfx_op_writer *writer);

/* fill(colour): emit `fill` (0x47) — enable the fill and set its ink for
 * every following fill-driven draw until the next fill/no_fill. */
int lk_pen_fill(lk_sketch_pen *pen, uint16_t colour565);

/* noFill(): emit `no_fill` (0x48) — the fill-driven draws (ellipse, polygon)
 * then draw NOTHING. The fill colour is kept on the wire, so the next fill may
 * set only what changed. */
int lk_pen_no_fill(lk_sketch_pen *pen);

/* stroke(colour, weight): emit `stroke` (0x49) — enable the stroke and set
 * its ink and thickness for every following stroking draw (ring, arc).
 * `weight` is whole pixels in the wire's u8 domain, so nothing representable
 * is lost and nothing is clamped here: weight 0 draws nothing, which is the
 * verb's own rule (prims_ring.c), not a second one here. */
int lk_pen_stroke(lk_sketch_pen *pen, uint16_t colour565, uint8_t weight);

/* noStroke(): emit `no_stroke` (0x4A) — ring/arc then draw NOTHING: they do
 * not borrow the fill colour and do not invent a default. Colour and weight
 * are kept, ready for the next stroke. */
int lk_pen_no_stroke(lk_sketch_pen *pen);

/* penAlpha(a): emit `pen_alpha` (0x50/80) — the coverage every pen-consuming
 * draw (ring, arc, ellipse, polygon, and the pin's pen_rect/pen_disc) applies
 * to its ink. ONE number for the fill and the stroke, DEFAULT 255, and an
 * explicit 255 is byte-identical to never emitting the op.
 *
 * THIS OP ENABLES NOTHING: it does not turn the fill or the stroke on, and
 * no_fill/no_stroke keep it stored for the next enable exactly as they keep
 * the colours. Alpha 0 is legal state (zero coverage), not a refusal — the
 * op is emitted, the canvas stores it, and nothing is demanded of the
 * producer beyond the wire's own u8 domain.
 *
 * It is NOT mirrored: no verb here composes an alpha into another op (unlike
 * WEIGHT, where `stroke` carries colour and weight together), so there is
 * nothing to keep in step — push/pop restore the alpha on the CANVAS' side,
 * because it is a plain lk_pen field there. */
int lk_pen_alpha(lk_sketch_pen *pen, uint8_t alpha);

/* strokeWeight(w): set the thickness alone, keeping the stroke colour and the
 * stroke's enable bit. There is no weight-only wire op, so this composes the
 * one op that means it: `stroke(colour, w)`, plus a `no_stroke` when the
 * stroke is currently OFF, so a weight change can never switch a stroking
 * draw on. Returns the first non-OK emit of the two, or GFX_OP_OK. */
int lk_pen_weight(lk_sketch_pen *pen, uint8_t weight);

/* push(): emit `push` (0x45) — open a state scope. Everything the canvas
 * saves (the pen, the blend mode, the clip rect) is restored exactly by the
 * matching pop. A ninth push is emitted and refused by the executor
 * (state_refused); the mirror does not save, so the following pop closes the
 * eighth real scope. */
int lk_pen_push(lk_sketch_pen *pen);

/* pop(): emit `pop` (0x46) — restore exactly what push saved. A pop with no
 * open scope is emitted and refused by the executor (state_underflow): a
 * frame cannot unbalance state it did not open. */
int lk_pen_pop(lk_sketch_pen *pen);

/* ---- the four draws that CONSUME the pen -------------------------------
 *
 * None of them carries a colour, because the wire does not: ring/arc read the
 * stroke (colour and weight), ellipse/polygon read the fill. That asymmetry
 * is the point — a colour here would be a second place for the pen to
 * disagree with itself.
 *
 * The geometry is passed THROUGH, never clamped, predicated or refused: the
 * verbs own their ceilings (c_ring's r, c_ellipse's 512, c_polygon's interior
 * rule), so there is one definition of "a drawable radius" in this build. */

/* ring(cx, cy, r): full ring of radius r, in the pen's stroke. With the
 * stroke off, or weight 0, nothing is drawn and the executor counts and names
 * the skip. */
int lk_pen_ring(lk_sketch_pen *pen, int16_t cx, int16_t cy, uint16_t r);

/* arc(cx, cy, r, ang0_bam, ang1_bam): the sweep (ang1 - ang0) mod one turn, in
 * BAM16 (0 = +x, increasing towards +y on the y-down screen), in the pen's
 * stroke. Same refusal as ring. */
int lk_pen_arc(lk_sketch_pen *pen, int16_t cx, int16_t cy, uint16_t r, uint16_t ang0_bam,
               uint16_t ang1_bam);

/* ellipse(cx, cy, rx, ry): filled ellipse in the pen's FILL. With the fill
 * off it draws nothing (counted and named). */
int lk_pen_ellipse(lk_sketch_pen *pen, int16_t cx, int16_t cy, uint16_t rx, uint16_t ry);

/* polygon(xy, count): ONE op carrying a vertex blob of `count` interleaved
 * (x, y) i16 pairs — the same argument shape as c_polygon, and the same
 * record order as the wire, serialised here with gfxi_put_i16 so no caller
 * ever casts a struct at the wire. `count` is the wire's u8 domain
 * (C_POLY_MAX_VERTICES); fewer than 3 vertices is emitted and skipped by name
 * by the executor. In the pen's FILL: with the fill off, nothing is drawn.
 * A NULL `xy` with a nonzero count is the emitter's own GFX_OP_BAD_ARG. */
int lk_pen_polygon(lk_sketch_pen *pen, const int16_t *xy, uint8_t count);

#ifdef __cplusplus
}
#endif

#endif /* LEAFOS_PEN_H */
