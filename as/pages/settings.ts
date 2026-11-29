/* pages/settings.ts — SETTINGS: one row per live layer gate.
 *
 * The four layer bytes in the World block are the switches. The page only
 * draws their state; the host owns the state machine.
 */
import { Graphics } from "../graphics";
import { World } from "../world";
import { TextLabel } from "../components";
import { SketchPage, pageWash } from "./interface";
import { Slot } from "../types";
import { RingSector } from "./ring";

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


export class SettingsPage implements SketchPage {
  private label: TextLabel = new TextLabel();

  draw(g: Graphics, world: World, tick: i32): void {
    pageWash(g, world);
    const accent = world.ink(2);
    const bg = world.bg;
    const fg = world.fg;
    for (let i: i32 = 0; i < 4; i++) {
      const on: bool = world.layer(<Slot>i) != 0;
      const y: i32 = 48 + i * 36;
      const row = on ? accent : bg;
      g.fill(g.color(row.r, row.g, row.b, 255));
      g.rect(24, y, 192, 24, 6);
      if (on) {
        g.fill(g.color(fg.r, fg.g, fg.b, 255));
        g.circle(196, y + 12, 14);
      }
    }
    this.label.draw(g, world, tick);
  }

  // SETTINGS mirrors World layer gates; nav hooks emit no ops.
  onHit(kind: i32, sector: i32, action: i32, target: i32): void {}
  onHold(sector: i32): void {}
  onScroll(steps: i32): void {}
}
