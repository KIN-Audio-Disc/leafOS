/* pages/home.ts — HOME: one p5-shaped sketch over live World facts.
 *
 * The verb order is the retired C page's: wash, kestrel ring, medallion,
 * bound cover, then the label. It is now ONE named sketch, not six capture
 * structs, and every colour and gate comes from the World block.
 */
import { Graphics } from "../graphics";
import { World } from "../world";
import { Medallion, KestrelRing, Coverflow, TextLabel } from "../components";
import { SketchPage, pageWash } from "./interface";

export class HomePage implements SketchPage {
  private ring: KestrelRing = new KestrelRing();
  private medallion: Medallion = new Medallion();
  private cover: Coverflow = new Coverflow();
  private label: TextLabel = new TextLabel();

  draw(g: Graphics, world: World, tick: i32): void {
    pageWash(g, world);
    this.ring.draw(g, world, tick);
    this.medallion.draw(g, world, tick);
    this.cover.draw(g, world, tick);
    this.label.draw(g, world, tick);
  }
}
