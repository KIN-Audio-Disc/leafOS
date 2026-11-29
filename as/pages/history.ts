/* pages/history.ts — HISTORY: a bounded plot of live media facts.
 *
 * Six markers stand for the closed sessions the host names in the World's
 * label/count facts. No captured raster rows cross this boundary.
 */
import { Graphics } from "../graphics";
import { World } from "../world";
import { TextLabel } from "../components";
import { SketchPage, pageWash } from "./interface";
import { I32 } from "../types";
import { RingSector } from "./ring";

const MARKERS: i32 = 6;

/* Page-owned ring: clock angles in 1/65536-turn units (0 at 12 o'clock) and
 * links, aligned with Kestrel's sector order. Change here, then run
 * node tools/sync-page-rings.mjs and regenerate Kestrel. */
export const RING: RingSector[] = [
  { name: "back", angle: 0, target: "pop" },
  { name: "browse", angle: 10923, target: "browse" },
  { name: "play", angle: 21845, target: "play" },
  { name: "playlist", angle: 32768, target: "playlist" },
  { name: "history", angle: 43691, target: "history" },
  { name: "settings", angle: 54613, target: "settings" }
];


export class HistoryPage implements SketchPage {
  private label: TextLabel = new TextLabel();

  draw(g: Graphics, world: World, tick: i32): void {
    pageWash(g, world);
    const packs: I32 = <i32>world.packCount;
    const count: i32 = packs < MARKERS ? packs : MARKERS;
    const fg = world.fg;
    const accent = world.ink(2);
    g.strokeWeight(2);
    g.stroke(g.color(fg.r, fg.g, fg.b, 255));
    g.line(24, 188, 216, 188);
    for (let i: i32 = 0; i < count; i++) {
      g.fill(g.color(accent.r, accent.g, accent.b, 255));
      g.circle(32 + i * 32, 188 - ((i + 1) * 12), 8);
    }
    this.label.draw(g, world, tick);
  }

  // HISTORY plots World facts only; nav hooks emit no ops.
  onHit(kind: i32, sector: i32, action: i32, target: i32): void {}
  onScroll(steps: i32): void {}
}
