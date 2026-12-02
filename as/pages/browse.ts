/* pages/browse.ts — BROWSE: the tile grid as a p5-shaped sketch.
 *
 * The old page read six capture structs for the same geometry. Here the six
 * slots are the page's own ring (RING below is where the count comes from, so
 * a sector added there is a tile added here), and no art bytes cross the ABI:
 * a tile's cover is drawn by the SHELL, which is the side that knows which
 * resource it bound.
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
    const shown: i32 = TILES < RING.length ? TILES : RING.length;
    const active = world.ink(2);
    const fg = world.fg;
    g.fill(g.color(active.r, active.g, active.b, 255));
    for (let i: i32 = 0; i < shown; i++) {
      g.rect(12 + i * 36, 52, 32, 44, 4);
    }
    g.fill(g.color(fg.r, fg.g, fg.b, 255));
    g.rect(12, 104, shown * 36 - 4, 2);
    this.label.draw(g, world, tick);
  }

  // BROWSE reads its grid from its own ring, not from nav events; no ops.
  onHit(kind: i32, sector: i32, action: i32, target: i32): void {}
  onHold(sector: i32): void {}
  onScroll(steps: i32): void {}
}
