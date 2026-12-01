/* leafos-as-world.test.mjs — the creative-template seam gate.
 *
 * The six page suites pin byte identity against C captures. This suite pins a
 * DIFFERENT property: a World-bound sketch draws from live host facts with no
 * capture-derived page input at all. It now compiles the SHIPPED importing
 * entry through tools/sketch-host.mjs (exact import set, core still free of
 * imports, blob bytes copied into core scratch) and reads the framed C segment
 * the host copies back into the guest. It also proves the 30 Hz contract and a
 * one-field mutation: changing World.tick from 2 to 4 moves the text_angle's
 * two angle bytes (and the END_FRAME CRC that covers them) by four bytes.
 */
import test from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import {
  compileSketch, createCore, instantiateSketch, assertCoreFreestanding,
  assertShippedImportSet, writeWorld, frameBytes
} from "../tools/sketch-host.mjs";

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..");

/* Op sizes are DERIVED from the pinned table, not restated here. A hand-kept
 * copy is how a retired opcode (0x06 text, 0x07 blit, 0x51 pen_rect, 0x52
 * pen_disc, 0xC2 text_angle) outlived the wire change that removed it and made
 * a correct segment look malformed. `blob` rows carry a u8 length field, so
 * their length is fixed + that byte's value. */
const OPS_JSON = JSON.parse(
  fs.readFileSync(path.join(root, 'third_party', 'kin-engines', 'kdp', 'ops', 'ops.json'), 'utf8')
);
const WIDTH = { u8: 1, i8: 1, u16: 2, i16: 2, u32: 4, i32: 4 };
const OP_LEN = new Map();
for (const op of OPS_JSON.ops) {
  if (op.opcode === undefined || op.opcode === null) continue;
  let fixed = 0;
  let lenAt = 0;
  for (const field of op.wire ?? []) {
    const [type, name] = field.split(' ');
    if (op.blob && op.blob.len_field === name) lenAt = fixed;
    fixed += WIDTH[type] ?? 0;
  }
  OP_LEN.set(op.opcode, op.blob ? { fixed, blob: true, lenAt } : { fixed, blob: false });
}

function opLength(op, bytes, at) {
  const row = OP_LEN.get(op);
  assert.ok(row !== undefined, `opcode 0x${op.toString(16)} is not in the pinned table`);
  if (op === 0x00) return 3; /* END_FRAME: opcode + u16 CRC, not a payload */
  if (!row.blob) return 1 + row.fixed;
  /* `at` is the payload start; the length field sits at its own offset. */
  return 1 + row.fixed + bytes[at + row.lenAt];
}

function opSpans(bytes) {
  const spans = [];
  let p = 0;
  while (p + 2 <= bytes.length) {
    const size = bytes[p] | (bytes[p + 1] << 8);
    p += 2;
    const end = p + size;
    assert.ok(size >= 9 && end <= bytes.length, `bad segment at ${p - 2}: size=${size}`);
    let q = p + 6; /* the six header bytes are framing, not ops */
    while (q < end) {
      const op = bytes[q];
      const len = opLength(op, bytes, q + 1);
      assert.ok(q + len <= end, `op 0x${op.toString(16)} overruns its segment`);
      spans.push({ op, start: q, len });
      q += len;
      if (op === 0x00) break;
    }
    assert.equal(q, end, `segment does not end at an op boundary (${q} vs ${end})`);
    p = end;
  }
  assert.equal(p, bytes.length, "op stream consumed exactly");
  return spans;
}

test("World-bound sketch draws from live facts, 30 Hz, with a one-field mutation", async () => {
  const wasm = compileSketch(path.join(root, "as", "entry.ts"), "creative");
  const module = new WebAssembly.Module(fs.readFileSync(wasm));
  assertShippedImportSet(module);
  const core = await createCore();
  assertCoreFreestanding(core.module);
  const sketch = await instantiateSketch(module, core);
  const x = sketch.exports;
  for (const name of ["drawPage", "input_ptr", "ops_ptr", "ops_len", "world_ptr",
                      "world_cap", "drawWorld", "present", "world_screen",
                      "active_sketch", "presented_ticks", "memory"]) {
    assert.ok(x[name], `the module exports ${name}`);
  }
  assert.equal(x.world_cap(), 64, "the World ABI is the fixed 64-byte block");
  assert.equal(x.world_screen(), -1, "no World has been parsed yet");

  const memory = new Uint8Array(x.memory.buffer);
  const view = new DataView(x.memory.buffer);
  const wptr = x.world_ptr();

  /* HOME: a clear, its typed-ring arcs, one upright text run, END_FRAME. */
  writeWorld(view, wptr, 0, 0, { tick: 0, selection: 0 });
  const fullLen = x.drawWorld(64);
  assert.ok(fullLen > 0, `drawWorld returned ${fullLen}`);
  assert.equal(x.overflow(), 0, "the World sketch did not overflow");
  assert.equal(x.world_screen(), 0, "the router read the live screen fact");
  assert.equal(x.active_sketch(), 0, "HOME is the active sketch");
  assert.equal(x.presented_ticks(), 1, "tick 0 was presented once");
  const full = frameBytes(sketch, fullLen);
  const fullOps = opSpans(full);
  const seen = new Set(fullOps.map((s) => s.op));
  for (const op of [0x01, 0x48, 0x49, 0x4c, 0xcc, 0x00]) {
    assert.ok(seen.has(op), `the World sketch emitted opcode 0x${op.toString(16)}; saw ${[...seen].map((v) => v.toString(16)).join(',')}`);
  }
  assert.ok(seen.size >= 6,
    'HOME draws its typed ring as well as its text and frame end');
  assert.ok(!seen.has(0x57) && !seen.has(0xc8),
            "no page-capture magic or coverage blob entered the op stream");

  /* 30 Hz, not 60: odd and repeated ticks are refused by name. */
  assert.equal(x.present(1), -5, "an odd logical tick is not a presentation tick");
  assert.equal(x.presented_ticks(), 1, "a refused tick is not counted");

  writeWorld(view, wptr, 0, 2, { tick: 2, selection: 0 });
  const baseLen = x.present(2);
  assert.ok(baseLen > 0, `present(2) returned ${baseLen}`);
  assert.equal(x.presented_ticks(), 2, "tick 2 was presented");
  assert.equal(x.present(2), -5, "a repeated tick is refused");
  const base = frameBytes(sketch, baseLen);

  // One 30 Hz presentation later the glyph angle moves; the frame shape does not.
  writeWorld(view, wptr, 0, 4, { tick: 4, selection: 0 });
  const changedLen = x.present(4);
  assert.equal(changedLen, baseLen, "the rotation does not resize the frame");
  const changed = frameBytes(sketch, changedLen);
  const diffs = [];
  for (let i = 0; i < base.length; i++) if (base[i] !== changed[i]) diffs.push(i);
  const spans = opSpans(base);
  const angleOp = spans.find((s) => s.op === 0xcc);
  const end = spans.find((s) => s.op === 0x00);
  assert.ok(angleOp, "the text_run op exists");
  assert.ok(end, "the frame closed with END_FRAME");
  assert.equal(diffs.length, 4,
               `the angle's two bytes plus two CRC bytes should change, got ${diffs}`);
  for (const at of [9, 10]) {
    assert.ok(diffs.includes(angleOp.start + at), `the changed byte is the angle at +${at}`);
  }
  assert.ok(diffs.includes(end.start + 1) && diffs.includes(end.start + 2),
            "the other two changed bytes are END_FRAME's CRC");

  /* The stub runtime must not grow across 40 more presentations: the host's
   * Uint8Array view stays attached and facts never allocate a picture. */
  const bufferBefore = x.memory.buffer;
  for (let tick = 6; tick < 86; tick += 2) {
    writeWorld(view, wptr, 0, tick, { tick, selection: 0 });
    assert.equal(x.present(tick), changedLen, `presentation at tick ${tick} is stable`);
  }
  assert.equal(x.memory.buffer, bufferBefore, "present never grows linear memory");
  assert.equal(memory.buffer, bufferBefore, "the host view stays attached");
  assert.equal(x.overflow(), 0, "no overflow across reused presentations");
  assert.equal(x.presented_ticks(), 43, "40 more even ticks were presented");
  console.log(`WORLD_PARITY live=1 op_bytes=${fullLen} imports=${sketch.imports.length} ` +
              `crossings=${sketch.crossings.total} mutation_payload_bytes=1 present=30Hz`);
});
