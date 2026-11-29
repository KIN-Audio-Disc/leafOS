/* ring.ts — the typed shape and one derived geometry fact for page-owned rings.
 *
 * A page declares `export const RING: RingSector[] = [...]`; the generator
 * reads those rows and Kestrel resolves taps from them. This module holds no
 * table of its own: it only gives the declaration a type and derives the
 * boundary between two declared angles.
 */
export class RingSector {
  name: string = "";
  angle: u16 = 0;
  target: string = "";
}

/* The boundary between neighbours is their midpoint on the circular turn.
 * The forward distance is folded at half a turn, so a wrap (settings -> back)
 * needs no special case. */
export function ringMidpoint(from: u16, to: u16): u16 {
  let forward: i32 = <i32>to - <i32>from;
  if (forward < 0) forward += 65536;
  return <u16>((<i32>from + forward / 2) & 0xffff);
}
