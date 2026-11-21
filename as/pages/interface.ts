/* pages/interface.ts — the one contract every named page implements.
 *
 * A page is a p5-shaped sketch: it receives the single Graphics surface, the
 * live 64-byte World fact record and the logical tick. It emits ops only. No
 * capture blob, no second rasteriser, no page-local state that survives a
 * frame. Six implementations live beside this file, one per LK_SCREEN_* id.
 */
import { Graphics } from "../graphics";
import { World } from "../world";

export interface SketchPage {
  draw(g: Graphics, world: World, tick: i32): void;
}
