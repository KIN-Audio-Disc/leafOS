/* pages/playing.ts — PLAYING: transport, progress and cover as one sketch.
 *
 * Selection is the live cursor, mediaPos/Dur are host facts. The page emits
 * p5 verbs; gyrfalcon still owns every pixel.
 */
import { Graphics } from "../graphics";
import { World } from "../world";
import { Medallion, Coverflow, TextLabel } from "../components";
import { SketchPage, pageWash } from "./interface";
import { I32 } from "../types";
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


export class PlayingPage implements SketchPage {
  private medallion: Medallion = new Medallion();
  private cover: Coverflow = new Coverflow();
  private label: TextLabel = new TextLabel();

  draw(g: Graphics, world: World, tick: i32): void {
    pageWash(g, world);
    this.medallion.draw(g, world, tick);
    this.cover.draw(g, world, tick);

    if (world.playing != 0) {
      const accent = world.ink(2);
      const fg = world.fg;
      g.strokeWeight(2);
      g.stroke(g.color(accent.r, accent.g, accent.b, 255));
      g.line(40, 196, 200, 196);
      const dur: I32 = <i32>world.mediaDur;
      const at: I32 = dur > 0 ? 40 + (160 * <i32>world.mediaPos) / dur : 40;
      g.fill(g.color(fg.r, fg.g, fg.b, 255));
      g.circle(at, 196, 10);
    }
    this.label.draw(g, world, tick);
  }

  // PLAYING reads transport facts from the World; nav hooks emit no ops.
  onHit(kind: i32, sector: i32, action: i32, target: i32): void {}
  onScroll(steps: i32): void {}
}
