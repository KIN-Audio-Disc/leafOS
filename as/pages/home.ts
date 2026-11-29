/* pages/home.ts — a p5-shaped HOME while the owner designs the pie.
 *
 * The sketch owns the picture: a clear, then ONE centred `text_angle` run whose
 * angle comes from the logical tick. The engine has no rotated-text verb, so
 * leafOS's replay seam renders this op through the core's MSDF sampler — the
 * same path the host's textDraw used, now driven entirely by AS.
 */
import { Graphics } from "../graphics";
import { World } from "../world";
import { SketchPage } from "./interface";
import { Angle, deg } from "../types";
import { RingSector, ringMidpoint } from "./ring";

const LABEL = new Uint8Array(3); // "KIN", UTF-8; allocated once at module init
LABEL[0] = 0x4b;
LABEL[1] = 0x49;
LABEL[2] = 0x4e;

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


export class HomePage implements SketchPage {
    draw(g: Graphics, world: World, tick: i32): void {
        const bg = world.bg;
        g.background(g.color(bg.r, bg.g, bg.b, 255));

        // The ring is DRAWN from this page's own declaration: each arc runs
        // between the midpoints of neighbouring declared angles, so a change
        // to RING moves both the picture and the tap sectors together.
        g.noFill();
        g.stroke(world.fg);
        g.strokeWeight(3);
        for (let i = 0; i < RING.length; i++) {
            const current = RING[i];
            const previous = RING[(i + RING.length - 1) % RING.length];
            const next = RING[(i + 1) % RING.length];
            const start = ringMidpoint(previous.angle, current.angle);
            const stop = ringMidpoint(current.angle, next.angle);
            g.arc(120, 120, 232, 232, start, stop);
        }

        // Twelve degrees per 30 Hz presentation: the runtime refuses odd ticks.
        // deg(12) is the loop's historical 2184-unit step; multiplying the step
        // keeps those exact angle bytes (deg of the running total would round up).
        const angle: Angle = (deg(1) * (world.frame + 1)) & 0xffff;
        g.text(LABEL, 120, 120, 96, LABEL.length, angle, world.fg);
    }

    // HOME does not react to the core's nav record; no ops, no page state.
    onHit(kind: i32, sector: i32, action: i32, target: i32): void {}
    onScroll(steps: i32): void {}
}
