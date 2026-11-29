/* pages/playlist.ts — PLAYLIST: six bounded rows from live selection facts.
 *
 * The retired port unpacked a capture record for every row. This sketch reads
 * the same selection/sector facts straight from the World block.
 */
import { Graphics } from "../graphics";
import { World } from "../world";
import { TextLabel } from "../components";
import { SketchPage, pageWash } from "./interface";
import { I32 } from "../types";
import { RingSector } from "./ring";

const ROWS: i32 = 6;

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


export class PlaylistPage implements SketchPage {
  private label: TextLabel = new TextLabel();

  draw(g: Graphics, world: World, tick: i32): void {
    pageWash(g, world);
    const sectors: I32 = <i32>world.sectorCount;
    const rows: i32 = sectors < ROWS ? sectors : ROWS;
    const accent = world.ink(2);
    const fg = world.fg;
    for (let i: i32 = 0; i < rows; i++) {
      const y: i32 = 44 + i * 24;
      if (i == <i32>world.selection) {
        g.fill(g.color(accent.r, accent.g, accent.b, 255));
      } else {
        g.fill(g.color(fg.r, fg.g, fg.b, 255));
      }
      g.rect(18, y, 204, 18, 3);
    }
    this.label.draw(g, world, tick);
  }

  // PLAYLIST's rows come from World facts; nav hooks emit no ops.
  onHit(kind: i32, sector: i32, action: i32, target: i32): void {}
  onScroll(steps: i32): void {}
}
