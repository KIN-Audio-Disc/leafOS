/* ring.ts — the typed shape and one derived geometry fact for page-owned rings.
 *
 * A page declares `export const RING: RingSector[] = [...]`; the generator
 * turns each `degrees` into the clock units Kestrel resolves and leaves an
 * empty `target` as "stay on this page". `id` is the sector's NAME in the hit
 * record — it is not where the sector leads. `gestures` names what this sector
 * can do; the binding layer attaches behaviour to those names. This module
 * holds no table of its own: it only types the declaration and derives a
 * boundary.
 */
export const GESTURE_TAP = "tap";
export const GESTURE_HOLD = "hold";
export const GESTURE_MOTION = "motion";

export class RingSector {
  id: string = "";
  degrees: u16 = 0;
  target: string = "";
  gestures: string[] = [GESTURE_TAP];
}

export function hasGesture(sector: RingSector, gesture: string): bool {
  for (let i = 0; i < sector.gestures.length; i++) {
    if (sector.gestures[i] == gesture) return true;
  }
  return false;
}

const HIT_SECTOR: i32 = 1;      /* LK_NAV_HIT_SECTOR */
const HIT_SECTOR_HOLD: i32 = 4; /* LK_NAV_HIT_SECTOR_HOLD */

/* The binding surface a page implements. Names are the page's own: a page
 * can route a tap to a function, a hold to another, and motion to a state
 * object, without touching C. */
export class RingActions {
  tap(id: string, index: i32): void {}
  hold(id: string, index: i32): void {}
  motion(steps: i32): void {}
  /* A target beginning with '@' names an action here instead of a page. */
  run(name: string, id: string, index: i32): void {}
}

/* One reusable component per page: it owns no geometry, only dispatch. The
 * generator reads RING; this component reads the same rows at runtime. */
export class RingComponent {
  sectors: RingSector[];
  actions: RingActions;

  constructor(sectors: RingSector[], actions: RingActions) {
    this.sectors = sectors;
    this.actions = actions;
  }

  hit(kind: i32, index: i32): void {
    if (index < 0 || index >= this.sectors.length) return;
    const sector = this.sectors[index];
    if (kind == HIT_SECTOR && hasGesture(sector, GESTURE_TAP)) {
      const target = sector.target;
      if (target.length > 0 && target.charAt(0) == '@')
        this.actions.run(target.substring(1), sector.id, index);
      else
        this.actions.tap(sector.id, index);
    } else if (kind == HIT_SECTOR_HOLD && hasGesture(sector, GESTURE_HOLD)) {
      const target = sector.target;
      if (target.length > 0 && target.charAt(0) == '@')
        this.actions.run(target.substring(1), sector.id, index);
      else
        this.actions.hold(sector.id, index);
    }
  }

  scroll(steps: i32): void {
    if (steps == 0) return;
    for (let i = 0; i < this.sectors.length; i++) {
      if (hasGesture(this.sectors[i], GESTURE_MOTION)) {
        this.actions.motion(steps);
        return;
      }
    }
  }
}

/* The boundary between neighbours is their midpoint in degrees. The forward
 * distance is folded at half a turn, so a wrap (settings -> back) needs no
 * special case. The caller converts the result to the sketch's angle type. */
export function ringMidpoint(from: u16, to: u16): u16 {
  let forward: i32 = <i32>to - <i32>from;
  if (forward < 0) forward += 360;
  return <u16>((<i32>from + forward / 2) % 360);
}
