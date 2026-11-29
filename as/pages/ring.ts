/* ring.ts — the typed shape and one derived geometry fact for page-owned rings.
 *
 * A page declares `export const RING: RingSector[] = [...]`; the generator
 * turns each `degrees` into the clock units Kestrel resolves and leaves an
 * empty `target` as "stay on this page". `id` is the sector's NAME in the hit
 * record — it is not where the sector leads. This module holds no table of
 * its own: it only gives the declaration a type and derives a boundary.
 */
export class RingSector {
  id: string = "";
  degrees: u16 = 0;
  target: string = "";
}

/* The boundary between neighbours is their midpoint in degrees. The forward
 * distance is folded at half a turn, so a wrap (settings -> back) needs no
 * special case. The caller converts the result to the sketch's angle type. */
export function ringMidpoint(from: u16, to: u16): u16 {
  let forward: i32 = <i32>to - <i32>from;
  if (forward < 0) forward += 360;
  return <u16>((<i32>from + forward / 2) % 360);
}
