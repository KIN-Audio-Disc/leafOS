/* pages/playlist.ts — PLAYLIST: six bounded rows from live selection facts.
 *
 * The retired port unpacked a capture record for every row. This sketch reads
 * the same selection/sector facts straight from the World block.
 */
import { Graphics } from "../graphics";
import { World } from "../world";
import { Chrome, TextLabel } from "../components";
import { SketchPage } from "./interface";

const ROWS: i32 = 6;

export class PlaylistPage implements SketchPage {
  private chrome: Chrome = new Chrome();
  private label: TextLabel = new TextLabel();

  draw(g: Graphics, world: World, tick: i32): void {
    this.chrome.draw(g, world, tick);
    const sectors: i32 = <i32>world.sectorCount;
    const rows: i32 = sectors < ROWS ? sectors : ROWS;
    for (let i: i32 = 0; i < rows; i++) {
      const y: i32 = 44 + i * 24;
      if (i == <i32>world.selection) {
        g.fill(g.color(world.token(2, 0), world.token(2, 1), world.token(2, 2), 255));
      } else {
        g.fill(g.color(world.token(0, 0), world.token(0, 1), world.token(0, 2), 255));
      }
      g.rect(18, y, 204, 18, 3);
    }
    this.label.draw(g, world, tick);
  }
}
