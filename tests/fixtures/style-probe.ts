/* style-probe.ts — a narrow AS guest for the phase-A state-door gate.
 *
 * It uses the SAME generated façade and Graphics record as the shipped guest;
 * only the entry points differ. Nothing here writes wire bytes: each export is
 * one call into as/graphics.ts, and `copy()` exposes the whole recorded frame
 * the way as/entry.ts does, so the test can replay what the door emitted. */
import * as sk from "../../as/sketch.generated";
import { Graphics } from "../../as/graphics";

const graphics = new Graphics();
const out = new Uint8Array(8192);

export function outPtr(): i32 { return <i32>out.dataStart; }
export function outCap(): i32 { return out.length; }
export function begin(): void { sk.begin(); }
export function flush(): void { sk.flush(); }
export function copy(): i32 { return sk.streamCopy(<i32>out.dataStart, out.length); }

export function background(r: i32, g: i32, b: i32): void {
  sk.background(r, g, b, 255);
}
/* Enable the stroke with the legacy 565 door, then let pen_rgb888 replace the
 * exact channels: the proof that phase A did not need a new draw op. */
export function stroke(r: i32, g: i32, b: i32, weight: i32): void {
  sk.stroke(r, g, b, 255, weight);
}
export function ring(cx: i32, cy: i32, r: i32): void { graphics.ring(cx, cy, r); }
export function blendMode(mode: i32): void { graphics.blendMode(mode); }
export function penAlpha(alpha: i32): void { graphics.penAlpha(alpha); }
export function penRgb888(which: i32, r: i32, g: i32, b: i32): void {
  graphics.penRgb888(which, r, g, b);
}
export function strokeStyle(cap: i32, join: i32, blend: i32): void {
  graphics.strokeStyle(cap, join, blend);
}
export function push(): void { graphics.push(); }
export function pop(): void { graphics.pop(); }
