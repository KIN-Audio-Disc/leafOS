/* as-wire-probe.ts — deterministic exercise of the WHOLE AssemblyScript writer.
 *
 * This is a byte oracle, not a UX page. It calls every public OpWriter emitter
 * with fixed inputs and records the captured segment stream. The golden test
 * compiles this file with the same asc invocation as the page tests, so a
 * generator may only replace as/wire.ts when every emitted byte is unchanged.
 *
 * emit_graphics() is the second, p5-surface oracle: it drives Graphics (not the
 * raw writer) with the SAME fixed inputs as the C p5 byte tests, so the two
 * front ends are pinned by the same call sequences. resetGraphics() gives that
 * stream a fresh writer, diff stack, style record and shape arena; emit_all()
 * keeps its original global state and bytes.
 */
import { OpWriter, Color, PEN_FILL, PEN_STROKE } from "../../as/wire";
import {
  Graphics, StyleDiffStack, DIFF_DEPTH, DIFF_KEYS,
  CORNER, CORNERS, CENTER, RADIUS, RIGHT, RGB, HSB, HSL
} from "../../as/graphics";

const FRAME_CAP: i32 = 4096;
const OPS_CAP: i32 = 65536;

const frameBytes = new Uint8Array(FRAME_CAP);
const opsBytes = new Uint8Array(OPS_CAP);
let writer = new OpWriter(frameBytes, opsBytes);

const text = new Uint8Array(3);
const name = new Uint8Array(4);
const pts = new Uint8Array(12);
const cov = new Uint8Array(8);
const chunk = new Uint8Array(6);
const diffKeys = new Uint8Array(DIFF_DEPTH * DIFF_KEYS);
const diffPrev = new Uint32Array(DIFF_DEPTH * DIFF_KEYS);
const diffBase = new Uint32Array(DIFF_DEPTH);
const diffParents = new Uint32Array(DIFF_DEPTH);
const shapeBytes = new Uint8Array(255 * 4);
const msg = new Uint8Array(2);
const face = new Uint8Array(3);

text[0] = 0x4b; text[1] = 0x49; text[2] = 0x4e;
name[0] = 0x4b; name[1] = 0x49; name[2] = 0x4e; name[3] = 0x21;
for (let i: i32 = 0; i < pts.length; i++) pts[i] = <u8>(i + 1);
for (let i: i32 = 0; i < cov.length; i++) cov[i] = <u8>(0x80 + i);
for (let i: i32 = 0; i < chunk.length; i++) chunk[i] = <u8>(0xa0 + i);
msg[0] = 0x48; msg[1] = 0x49;
face[0] = 0x41; face[1] = 0x42; face[2] = 0x43;

let diffs = new StyleDiffStack(diffKeys, diffPrev, diffBase, diffParents);
let graphics = new Graphics(writer, diffs, shapeBytes);

export function ops_ptr(): i32 { return <i32>writer.out.dataStart; }
export function ops_len(): i32 { return writer.outLen; }
export function segments(): i32 { return writer.segments; }
export function overflow(): i32 { return writer.overflow ? 1 : 0; }

export function emit_all(): i32 {
  writer.begin();
  writer.clear(0x1234);
  writer.fillRect(1, 2, 13, 17, 0x5678);
  writer.roundRect(3, 4, 19, 23, 0x9abc, 5);
  writer.circle(24, 25, 26, 0xdef0);
  writer.line(6, 7, 8, 9, 2, 0x1111);
  writer.text(10, 11, 1, 2, 0x2222, text, text.length);
  writer.blit(12, 13, 14, 15, 0xe000, 128);
  writer.triangle(1, 2, 3, 4, 5, 6, 0x3333);
  writer.push();
  writer.fill(0x4444);
  writer.noFill();
  writer.stroke(0x5555, 3);
  writer.noStroke();
  writer.penAlpha(0x60);
  writer.penRgb888(PEN_FILL, 0x70, 0x80, 0x90);
  writer.penRgb888(PEN_STROKE, 0xa0, 0xb0, 0xc0);
  writer.ring(30, 31, 32);
  writer.arc(33, 34, 35, 36, 37);
  writer.ellipse(38, 39, 40, 41);
  writer.penRect(42, 43, 44, 45);
  writer.penDisc(46, 47, 48);
  writer.polygon(pts, 3);
  writer.curve(1, 0, 2, pts, 3);
  writer.fontFace(2, 0, 400, 0, name, name.length);
  writer.textAngle(50, 51, 2, 3, 0x6666, 1234, text, text.length);
  writer.textStyled(52, 53, 2, 3, 1, 2, 0x7777, text, text.length);
  writer.paletteSet(1, 2, 3, 4, 5, 6, 7, 8, 9);
  const ink = new Color(0x11, 0x22, 0x33, 0x44);
  writer.lineRgba(60, 61, 62, 63, ink);
  writer.rectOutlineRgba(64, 65, 66, 67, 2, ink);
  writer.pointRgba(68, 69, ink);
  writer.coverageBlit(70, 71, 72, 73, 74, cov.length, ink, cov);
  writer.resourceDeclare(0xe001, 0, 1, 88, 88, 4, 23232);
  writer.resourceChunk(0xe001, 16, chunk, chunk.length);
  writer.resourceCommit(0xe001, 0x89abcdef);
  writer.resourceEvict(0xe001);
  writer.sprite(0xe002, 80, 81, 88, 88, 90, 1, 1, 192);
  writer.imageDraw(0xe003, 82, 83, 40, 40, 2, 1, 160);
  writer.pop();
  writer.flush();
  return writer.outLen;
}

/* A fresh writer/diff/style set for the second stream. The buffers are the
 * same module-owned arenas, so ops_ptr() still names one stable address and
 * no stream can inherit the other's seq, style or vertex count. */
export function resetGraphics(): void {
  writer = new OpWriter(frameBytes, opsBytes);
  diffs = new StyleDiffStack(diffKeys, diffPrev, diffBase, diffParents);
  graphics = new Graphics(writer, diffs, shapeBytes);
}

export function emit_graphics(): i32 {
  resetGraphics();
  const g: Graphics = graphics;
  writer.begin();
  const inkA = new Color(80, 140, 255, 255);
  const inkB = new Color(255, 96, 32, 255);
  const inkC = new Color(24, 32, 72, 255);
  const inkD = new Color(255, 96, 32, 96);

  g.background(g.color(24, 32, 72, 255));
  g.fill(g.color(80, 140, 255, 255));
  g.stroke(g.color(255, 96, 32, 255));
  g.strokeWeight(3);
  g.rect(10, 20, 30, 40);
  g.rectMode(CENTER);
  g.rect(100, 100, 21, 11);
  g.rectMode(CORNERS);
  g.rect(1, 2, 11, 12);
  g.rectMode(RADIUS);
  g.rect(20, 30, 8, 6);
  g.rectMode(CORNER);
  g.rect(5, 6, 20, 10, 4);
  g.noFill();
  g.rect(7, 8, 9, 10);
  g.line(1, 2, 3, 4);
  g.fill(inkA);
  g.lineRgba(8, 9, 10, 11, inkD);
  g.noStroke();
  g.line(11, 12, 13, 14);
  g.stroke(inkB);

  g.circle(120, 120, 40);
  g.ellipseMode(CORNER);
  g.circle(10, 20, 40);
  g.ellipse(10, 20, 40, 20);
  g.ellipseMode(RADIUS);
  g.arc(100, 100, 8, 6, 100, 200);
  g.ellipseMode(CENTER);

  g.triangle(1, 2, 3, 4, 5, 6);
  g.quad(1, 2, 3, 4, 5, 6, 7, 8);
  g.beginShape();
  g.vertex(7, 8); g.vertex(9, 10); g.vertex(11, 12);
  g.endShape();
  g.beginShape();
  g.vertex(13, 14); g.vertex(15, 16);
  g.endShape(5);

  g.textFont(2);
  g.textSize(9);
  g.text(msg, 7, 8, -1, 2, 4096, 0x1234);
  g.textRun(10, 11, 2, 3, 0x2222, msg, 2);
  g.textRunAngle(12, 13, 2, 3, 0x3333, 1024, msg, 2);
  g.fontFace(1, 0, 400, 255, face, 3);
  g.coverageRow(14, 15, 16, 17, 18, inkC, cov, cov.length);

  g.imageMode(CENTER);
  g.image(7, 10, 20, 16, 16, 192);
  g.imageMode(CORNER);
  g.sprite(0xe002, 80, 81, 88, 88, 90, 1, 1, 192);
  g.imageScaled(0xe003, 82, 83, 40, 40, 2, 1, 160);
  g.resourceDeclare(7, 1, 0, 16, 16, 2, 1024);
  g.resourceChunk(7, 3, chunk, chunk.length);
  g.resourceCommit(7, 0xdeadbeef);
  g.resourceEvict(7);

  g.textAlign(RIGHT);
  g.textSlot(3);
  g.tint(g.color(10, 20, 30, 40));
  g.push();
  g.rectMode(CENTER);
  g.strokeWeight(1);
  g.fill(g.color(24, 32, 72, 96));
  g.rect(100, 100, 20, 20);
  g.line(1, 1, 2, 2);
  g.pop();
  g.rect(10, 20, 30, 40);
  g.line(3, 4, 5, 6);
  g.triangle(1, 2, 3, 4, 5, 6);

  g.colorMode(HSB);
  g.fill(g.color(85, 255, 255, 91));
  /* The six byte-wheel corners C pins in test_hsb.c, through color()'s
   * byte door, so both front ends answer the same table. */
  g.fill(g.color(0, 255, 255, 255));
  g.fill(g.color(43, 255, 255, 255));
  g.fill(g.color(85, 255, 255, 255));
  g.fill(g.color(128, 255, 255, 255));
  g.fill(g.color(171, 255, 255, 255));
  g.fill(g.color(213, 255, 255, 255));
  g.colorMode(HSL);
  g.strokeWeight(2);
  g.stroke(g.color(43, 255, 128, 77));
  g.fill(g.color(0, 255, 128, 255));
  g.fill(g.color(43, 255, 128, 255));
  g.fill(g.color(85, 255, 128, 255));
  g.fill(g.color(128, 255, 128, 255));
  g.fill(g.color(171, 255, 128, 255));
  g.fill(g.color(213, 255, 128, 255));
  g.colorMode(RGB);
  g.fill(g.color(10, 20, 30, 40));
  g.flush();
  return writer.outLen;
}
