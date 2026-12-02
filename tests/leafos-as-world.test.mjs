/* leafos-as-world.test.mjs — the creative-template seam gate.
 *
 * The six page suites pin that the pages draw from live facts. This suite pins
 * a DIFFERENT property: the facts are the CORE'S OWN state record, which the
 * tick emits and the sketch reads through the pin's generated walk — no
 * capture-derived page input and no hand-mirrored side block. It compiles the
 * SHIPPED importing entry through tools/sketch-host.mjs (exact import set, core
 * still free of imports), builds a core FROM THIS SOURCE (the committed
 * artefact is the last release's and cannot export a door it has not
 * published), and reads the framed C segment the host copies back.
 *
 * It also proves the two contracts a page cannot see for itself: the 30 Hz
 * presentation rule, and that "no state" is a NAMED answer whose picture is the
 * documented defaults — two different shell records with no core record draw
 * the SAME frame, so no stale fact can reach a pixel.
 */
import test from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import {
  compileSketch, buildCore, createCore, instantiateSketch,
  assertCoreFreestanding, assertShippedImportSet, appendStateHost,
  decodeStateCore, decodeRecord, frameBytes, rgba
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

const corePath = buildCore();

test("the core emits its own state record and the sketch draws from it", async () => {
  const wasm = compileSketch(path.join(root, "as", "entry.ts"), "creative");
  const module = new WebAssembly.Module(fs.readFileSync(wasm));
  assertShippedImportSet(module);
  const core = await createCore(corePath);
  assertCoreFreestanding(core.module);
  const sketch = await instantiateSketch(module, core);
  const x = sketch.exports;
  for (const name of ["present", "draw", "drawPage", "input_ptr", "ops_ptr",
                      "ops_len", "state_ptr", "state_cap", "state_len",
                      "state_present", "screen", "active_sketch",
                      "presented_ticks", "memory"]) {
    assert.ok(x[name], `the module exports ${name}`);
  }
  /* The channel is one region: both lanes always fit, so the guest buffer is
   * the core's own capacity and never a guess. */
  assert.equal(x.state_cap(), 256, "the state channel's capacity is LK_STATE_ARENA_BYTES");
  assert.equal(x.state_present(), 0, "nothing has been read yet");
  assert.equal(x.screen(), -1, "no screen before the first read");

  /* One logical tick of the core, then the shell's half, then present. */
  core.exports.lk_wasm_tick();
  const total = appendStateHost(core, { accent: rgba(80, 140, 255), label: "KIN" });
  assert.ok(total > 0, "the shell's append lands");

  const fullLen = x.present(0);
  assert.ok(fullLen > 0, `present(0) returned ${fullLen}`);
  assert.equal(x.overflow(), 0, "the sketch did not overflow");
  assert.equal(x.state_present(), 1, "the core's record is present");
  assert.equal(x.state_len(), total, "the guest copied both lanes");
  assert.equal(x.screen(), 0, "the router read the live screen fact");
  assert.equal(x.active_sketch(), 0, "HOME is the active sketch");
  assert.equal(x.presented_ticks(), 1, "tick 0 was presented once");

  const full = frameBytes(sketch, fullLen);
  const fullOps = opSpans(full);
  const seen = new Set(fullOps.map((s) => s.op));
  for (const op of [0x01, 0x48, 0x49, 0x4c, 0xcc, 0x00]) {
    assert.ok(seen.has(op), `the sketch emitted opcode 0x${op.toString(16)}; saw ${[...seen].map((v) => v.toString(16)).join(',')}`);
  }
  assert.ok(seen.size >= 6,
    'HOME draws its typed ring as well as its text and frame end');
  assert.ok(!seen.has(0x57) && !seen.has(0xc8),
            "no page-capture magic or coverage blob entered the op stream");

  /* THE RECORD IS THE CORE'S, decoded with the pin's own reader: the values the
   * page drew are the values the core's readers answer. */
  const fields = decodeStateCore(core);
  assert.ok(fields, "the core lane decodes");
  const u32 = (bytes) => bytes.reduce((v, b, i) => v | (b << (8 * i)), 0);
  assert.equal(u32(fields.screen), core.exports.lk_wasm_screen() >>> 0,
    "screen field = lk_wasm_screen");
  assert.equal(u32(fields.playing), core.exports.lk_wasm_playing() >>> 0,
    "playing field = lk_wasm_playing");
  assert.equal(u32(fields.volume), core.exports.lk_wasm_volume() >>> 0,
    "volume field = lk_wasm_volume");
  assert.equal(u32(fields.media_pos), core.exports.lk_wasm_media_position() >>> 0,
    "media_pos field = lk_wasm_media_position");
  assert.equal(u32(fields.seek), core.exports.lk_wasm_seek() >>> 0,
    "seek field = lk_wasm_seek");
  assert.equal(u32(fields.reason), core.exports.lk_wasm_last_reason() >>> 0,
    "reason field = lk_wasm_last_reason");

  /* A core verb moves the record, and the page sees it: the transport toggle
   * is a verb with no screen in the way (the addressless tap was REFUSED off
   * PLAYING). */
  const playingBefore = u32(fields.playing);
  assert.equal(core.exports.lk_wasm_toggle_play(), playingBefore === 0 ? 1 : 0,
    "toggle_play answers the state it left");
  core.exports.lk_wasm_tick();
  assert.equal(u32(decodeStateCore(core).playing), playingBefore === 0 ? 1 : 0,
    "the record carries the toggle");

  /* 30 Hz, not 60: odd and repeated ticks are refused by name. */
  assert.equal(x.present(1), -5, "an odd logical tick is not a presentation tick");
  assert.equal(x.presented_ticks(), 1, "a refused tick is not counted");

  const baseLen = x.present(2);
  assert.ok(baseLen > 0, `present(2) returned ${baseLen}`);
  assert.equal(x.presented_ticks(), 2, "tick 2 was presented");
  assert.equal(x.present(2), -5, "a repeated tick is refused");
  const base = frameBytes(sketch, baseLen);

  /* One 30 Hz presentation later the glyph angle moves; the frame shape does
   * not. The tick IS the clock — the record carries no frame counter. */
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
   * Uint8Array view stays attached and facts never allocate a picture. The
   * shell re-appends its half after every tick, which is the documented
   * contract — a tick takes it away. */
  const bufferBefore = x.memory.buffer;
  for (let tick = 6; tick < 86; tick += 2) {
    core.exports.lk_wasm_tick();
    appendStateHost(core, { accent: rgba(80, 140, 255), label: "KIN" });
    assert.equal(x.present(tick), changedLen, `presentation at tick ${tick} is stable`);
  }
  assert.equal(x.memory.buffer, bufferBefore, "present never grows linear memory");
  assert.equal(x.overflow(), 0, "no overflow across reused presentations");
  assert.equal(x.presented_ticks(), 43, "40 more even ticks were presented");
  console.log(`STATE_PARITY live=1 op_bytes=${fullLen} imports=${sketch.imports.length} ` +
              `crossings=${sketch.crossings.total} mutation_payload_bytes=1 present=30Hz`);
});

test("no state_core lane is a NAMED answer, and the pages draw the documented defaults", async () => {
  const wasm = compileSketch(path.join(root, "as", "entry.ts"), "norecord");
  const module = new WebAssembly.Module(fs.readFileSync(wasm));
  const core = await createCore(corePath);

  /* A core that holds NO record: the copy door answers 0 for the length, which
   * is exactly the condition a page kitchen-sink must survive. Only the door's
   * source is stubbed; every other export is the real core's. */
  const mute = { ...core.exports };
  mute.lk_wasm_state_ptr = () => 0;
  mute.lk_wasm_state_len = () => 0;
  const sketch = await instantiateSketch(module, { ...core, exports: mute });
  const x = sketch.exports;

  core.exports.lk_wasm_tick();
  const len = x.present(0);
  assert.ok(len > 0, "the pages still draw with no record");
  assert.equal(x.state_present(), 0, "the reader reports NO state by name");
  assert.equal(x.state_len(), 0, "nothing was present to read");
  assert.equal(x.screen(), -1, "no screen fact exists");

  /* THE INKS ARE THE DEFAULTS, not the shell's. pageWash paints the panel from
   * bg and its border from fg, so the two colour words say which source the
   * page read: white on black is the documented default, and the shell below
   * sends dark ink to prove it was ignored. */
  const washInks = (bytes) => {
    const ink = {};
    for (const span of opSpans(bytes)) {
      if (span.op === 0x01 || span.op === 0x48 || span.op === 0x49) {
        ink[span.op] = bytes[span.start + 1] | (bytes[span.start + 2] << 8);
      }
    }
    return ink;
  };
  const firstInk = washInks(frameBytes(sketch, len));
  assert.equal(firstInk[0x01], 0x0000, "the default background is black");
  assert.equal(firstInk[0x49], 0xffff, "the default foreground is white");

  /* The stale-fact proof: the core's own facts moved and the shell's record
   * differs, but with no core lane the SAME defaults are drawn — every wash op
   * is byte-identical, so nothing stale reaches a pixel. */
  core.exports.lk_wasm_volume_set(9);
  core.exports.lk_wasm_media_set(200, 40);
  appendStateHost(core, { fg: rgba(16, 32, 48), accent: rgba(255, 0, 0), layers: 0, label: "ZZZ" });
  const len2 = x.present(2);
  assert.ok(len2 > 0, "the second frame draws");
  assert.equal(x.state_present(), 0, "still no core record");
  assert.equal(x.state_len(), 0, "the shell's lane rides behind the core's");
  assert.deepEqual(washInks(frameBytes(sketch, len2)), firstInk,
    "two different shells, no core record: the DOCUMENTED DEFAULTS, twice");
});
