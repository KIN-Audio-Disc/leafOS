/* pages/browse.ts — BROWSE: the cover grid as a p5-shaped sketch.
 *
 * The old page read six capture structs for the same geometry. Here the six
 * slots are bounded by sectorCount (clamped) and every tile name comes from
 * the World's cover id. No art bytes cross the ABI.
 */
import { Graphics } from "../graphics";
import { World } from "../world";
import { TextLabel } from "../components";
import { SketchPage, pageWash } from "./interface";
import { I32 } from "../types";
import { RingSector } from "./ring";

const TILES: i32 = 6;

/* Page-owned ring: angles in degrees (0 at 12 o'clock, clockwise) and links.
 * `id` names the hit sector; `target` is where a tap leads (empty = stay);
 * `gestures` names the behaviours this sector can bind. Change here, then run
 * node tools/sync-page-rings.mjs and regenerate Kestrel. */
export const RING: RingSector[] = [
  { id: "back", degrees: 0, target: "pop", gestures: ["tap"] },
  { id: "browse", degrees: 60, target: "browse", gestures: ["tap"] },
  { id: "play", degrees: 120, target: "play", gestures: ["tap"] },
  { id: "playlist", degrees: 180, target: "playlist", gestures: ["tap"] },
  { id: "history", degrees: 240, target: "history", gestures: ["tap"] },
  { id: "settings", degrees: 300, target: "settings", gestures: ["tap"] }
];


export class BrowsePage implements SketchPage {
  private label: TextLabel = new TextLabel();

  draw(g: Graphics, world: World, tick: i32): void {
    pageWash(g, world);
    if (world.menuLayer == 0 || world.menuPolar == 0) return;
    const sectors: I32 = <i32>world.sectorCount;
    const shown: i32 = sectors < TILES ? sectors : TILES;
    const active = world.ink(2);
    const fg = world.fg;
    g.fill(g.color(active.r, active.g, active.b, 255));
    for (let i: i32 = 0; i < shown; i++) {
      const x: i32 = 12 + i * 36;
      g.rect(x, 52, 32, 44, 4);
      if (<i32>world.coverId != 0 && (i & 1) == 0) {
        g.image(<i32>world.coverId, x, 52, 32, 44, 200);
      }
    }
    g.fill(g.color(fg.r, fg.g, fg.b, 255));
    g.rect(12, 104, shown * 36 - 4, 2);
    this.label.draw(g, world, tick);
  }

  // BROWSE reads its grid from the World, not from nav events; no ops.
  onHit(kind: i32, sector: i32, action: i32, target: i32): void {}
  onHold(sector: i32): void {}
  onScroll(steps: i32): void {}
}
