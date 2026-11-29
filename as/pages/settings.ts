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
  onScroll(steps: i32): void {}
}
