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
            const start = deg(ringMidpoint(previous.degrees, current.degrees));
            const stop = deg(ringMidpoint(current.degrees, next.degrees));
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
