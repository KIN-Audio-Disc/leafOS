# vfx — effects that expand to primitive ops

Optional tier. The core builds and runs without this target (`README.md` rule 4).

## What belongs here

Effects that would otherwise be a pile of primitives repeated in every app: the
diffraction disc, smear/haze, transition flourishes, gradient washes.

An effect here **expands to primitive ops**. It does not invent a new wire op and
it does not rasterise pixels itself, because the wire is the primitive set
(`gyrfalcon/docs/GYRFALCON.md`): every consumer — device GPU, device software,
desktop, iOS, browser — must be able to reproduce any frame from the op stream.

## Rules

1. **Integer only.** No float, ever (I4). Where an effect needs powers,
   exponentials or a Gaussian, use a LUT — which is also the currency the GPU's
   blend path speaks.
2. **Software is the reference.** The span-generator result defines correctness.
   The NemaP backend may take over a pass only where a golden fixture proves
   byte-identical pixels. There is no "close enough on device".
3. **No core state.** An effect takes plain arguments (geometry, tick, colours,
   resource ids) and draws. If it needs to know what screen we are on, the caller
   made a mistake.
4. **Tick-driven, not time-driven.** Position comes from the tick index, so an
   effect replays exactly.
5. **Bounded work.** An effect declares its cost; a full-rate effect on a MiP
   panel is a power bug. The 1 Hz disc view is scheduled, not drawn every frame.

## Why the split exists

The disc deserves the GPU: radial/conical fill, Gouraud triangles, perspective
texture mapping, LUT blends and blur are exactly what the silicon is good at.
Keeping effects in their own target means a 1-bit tier can drop the whole folder
and still have a working OS — and it keeps the temptation to add "just one
hardware-specific path" out of the core.
