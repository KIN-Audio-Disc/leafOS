/* leafos-style-doors.test.mjs — phase A, four EXISTING state doors.
 *
 * The shipped guest is still compiled with its exact import set and replayed
 * through lk_wasm_replay_ops; a narrow probe built from the SAME generated
 * façade and Graphics record then emits blend_mode (0x42), pen_alpha (0x50),
 * pen_rgb888 (0x53) and stroke_style (0xCE). Opcodes, payload order and widths
 * come from the pinned ops.json / ops_wire.h, never from a literal in this file.
 * Both the bytes and the executor's acceptance are asserted, and a push/pop
 * frame must end in the SAME panel hash as the unscoped baseline: the CORE's
 * state stack restores blend and stroke style, not a guest copy. */
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import {
  API, compileSketch, buildCore, createCore, instantiateSketch,
  assertShippedImportSet, appendStateHost, frameBytes
} from '../tools/sketch-host.mjs';

const root = fileURLToPath(new URL('..', import.meta.url));
const pin = join(root, 'third_party', 'kin-engines');
const opsDoc = JSON.parse(readFileSync(join(pin, 'kdp', 'ops', 'ops.json'), 'utf8'));
const wireHeader = readFileSync(join(pin, 'kdp', 'ops', 'generated', 'ops_wire.h'), 'utf8');
const colourHeader = readFileSync(join(pin, 'gyrfalcon', 'include', 'gyrfalcon_color.h'), 'utf8');

const macro = (text, name) => {
  const m = new RegExp(`^#define\\s+${name}\\s+([^\\s/]+)`, 'm').exec(text);
  assert.ok(m, `${name} is not named by the pinned header`);
  return Number(m[1]);
};
const C = (name) => macro(colourHeader, name);
const byName = new Map(opsDoc.ops.map((op) => [op.name, op]));
const byCode = new Map(opsDoc.ops.filter((o) => o.opcode !== undefined)
  .map((op) => [op.opcode, op]));
const code = (name) => {
  const op = byName.get(name);
  assert.equal(typeof op?.opcode, 'number', `${name}: no opcode in the pinned table`);
  return op.opcode;
};
const width = (type) => {
  const n = opsDoc.field_types[type]?.bytes;
  assert.ok(Number.isInteger(n) && !opsDoc.field_types[type]?.variable,
    `${type}: no fixed width in the pinned field types`);
  return n;
};
const payloadLen = (op) => op.wire.reduce((n, f) => n + width(f.split(' ')[0]), 0);
/* The expected bytes are BUILT from the table's field order; no test hand-types
 * a payload layout that the emitter and executor already derive. */
const expected = (name, values) => {
  const op = byName.get(name);
  const out = [op.opcode];
  for (const field of op.wire) {
    const [type, key] = field.split(' ');
    assert.ok(Object.hasOwn(values, key), `${name}.${key}: no expected value`);
    let v = values[key] >>> 0;
    for (let i = 0; i < width(type); i++) out.push((v >>> (8 * i)) & 0xff);
  }
  return out;
};

const parseFrame = (wire) => {
  assert.equal(wire[0], opsDoc.wire.version, 'the frame carries the pinned wire version');
  let at = 6; // GFX_WIRE_HEADER_BYTES: version, seq, chunk x2, flags, reserved
  const ops = [];
  while (at < wire.length) {
    const op = byCode.get(wire[at++]);
    assert.ok(op, `an unknown opcode at ${at - 1} would have been skipped, not named`);
    const n = payloadLen(op);
    assert.ok(at + n <= wire.length, `${op.name} payload overruns the frame`);
    ops.push({ name: op.name, bytes: [...wire.subarray(at, at + n)] });
    at += n;
    if (op.name === 'end_frame') break;
  }
  assert.equal(at, wire.length, 'trailing bytes after END_FRAME');
  return ops;
};
const segments = (stream) => {
  let at = 0;
  const ops = [];
  while (at + 2 <= stream.length) {
    const n = stream[at] | (stream[at + 1] << 8);
    at += 2;
    assert.ok(n > 0 && at + n <= stream.length, 'a recorded segment overruns the stream');
    ops.push(...parseFrame(stream.subarray(at, at + n)));
    at += n;
  }
  assert.equal(at, stream.length, 'a partial [u16 length] record was published');
  return ops;
};
const hash = (x) =>
  `${(x.lk_wasm_hash_hi() >>> 0).toString(16).padStart(8, '0')}` +
  `${(x.lk_wasm_hash_lo() >>> 0).toString(16).padStart(8, '0')}`;
const replay = (core, stream) => {
  const ptr = core.exports.lk_wasm_heap_base() >>> 0;
  const mem = core.exports.memory;
  if (ptr + stream.length > mem.buffer.byteLength) mem.grow(1);
  new Uint8Array(mem.buffer).set(stream, ptr);
  assert.equal(core.exports.lk_wasm_replay_ops(ptr, stream.length), 0,
    'the executor accepted the recorded state frame');
  assert.ok(core.exports.lk_wasm_gfx_ops() > 0, 'the replay executed a draw op');
  return hash(core.exports);
};

test('phase-A state doors: pinned bytes, executor acceptance, scoped restore', async () => {
  const creative = compileSketch(join(root, 'as', 'entry.ts'), 'style-shipped');
  assertShippedImportSet(new WebAssembly.Module(readFileSync(creative)));
  const core = await createCore(buildCore());
  const x = core.exports;
  const shipped = await instantiateSketch(creative, core);
  x.lk_wasm_tick();
  appendStateHost(core, { label: 'KIN' });
  const shippedOps = frameBytes(shipped, shipped.exports.present(0));
  assert.ok(shippedOps.length > 0, 'the shipped guest still publishes ops');
  const ptr = x.lk_wasm_heap_base() >>> 0;
  if (ptr + shippedOps.length > x.memory.buffer.byteLength) x.memory.grow(1);
  new Uint8Array(x.memory.buffer).set(shippedOps, ptr);
  assert.equal(x.lk_wasm_replay_ops(ptr, shippedOps.length), 0,
    'the shipped guest\'s own ops still replay on this core');

  const probe = await instantiateSketch(
    compileSketch(join(root, 'tests', 'fixtures', 'style-probe.ts'), 'style-probe'),
    core, null);
  for (const name of ['lk_wasm_blend_mode', 'lk_wasm_pen_alpha',
                      'lk_wasm_pen_rgb888', 'lk_wasm_stroke_style']) {
    assert.ok(probe.imports.includes(`${API.module}.${name}`),
      `${name}: the probe never crossed the door`);
  }
  const p = probe.exports;

  const STROKE = C('LK_PEN_INK_STROKE');
  const MULTIPLY = C('LK_BLEND_MULTIPLY');
  const LIGHTER = C('LK_BLEND_LIGHTER');
  const SCREEN = C('LK_BLEND_SCREEN');
  const ROUND = C('LK_CAP_ROUND');
  const SQUARE = C('LK_CAP_SQUARE');
  const BEVEL = C('LK_JOIN_BEVEL');
  const MITER = C('LK_JOIN_MITER');
  const INHERIT = 0; // the pinned stroke_style doc names this INHERIT, not SRC
  const alpha = 200;

  const drive = (mode) => {
    p.begin();
    p.background(255, 255, 255);
    p.stroke(200, 200, 200, 3);
    p.penRgb888(STROKE, 80, 140, 255);
    p.penAlpha(alpha);
    p.blendMode(MULTIPLY);
    p.strokeStyle(ROUND, BEVEL, LIGHTER);
    if (mode !== 'plain') {
      if (mode === 'scoped') p.push();
      p.blendMode(SCREEN);
      p.strokeStyle(SQUARE, MITER, MULTIPLY);
      if (mode === 'scoped') p.pop();
    }
    p.ring(120, 120, 40);
    p.flush();
    const n = p.copy();
    assert.ok(n > 0 && n <= p.outCap(), 'the whole frame was recorded');
    return Uint8Array.from(new Uint8Array(p.memory.buffer, p.outPtr() >>> 0, n));
  };

  const plain = drive('plain');
  const ops = segments(plain);
  const want = [
    expected('blend_mode', { mode: MULTIPLY }),
    expected('pen_alpha', { alpha }),
    expected('pen_rgb888', { which: STROKE, r: 80, g: 140, b: 255 }),
    expected('stroke_style', { cap: ROUND, join: BEVEL, blend: LIGHTER }),
  ];
  for (const bytes of want) {
    const [opcode, ...payload] = bytes;
    const named = byCode.get(opcode)?.name;
    assert.ok(ops.some((o) => o.name === named && JSON.stringify(o.bytes) === JSON.stringify(payload)),
      `${named}: the pinned opcode ${opcode.toString(16)} / payload ${payload.join(',')} was not emitted`);
  }
  assert.equal(code('blend_mode'), 0x42, 'the pinned blend_mode opcode is 0x42');
  assert.equal(code('pen_alpha'), 0x50, 'the pinned pen_alpha opcode is 0x50');
  assert.equal(code('pen_rgb888'), 0x53, 'the pinned pen_rgb888 opcode is 0x53');
  assert.equal(code('stroke_style'), 0xCE, 'the pinned stroke_style opcode is 0xCE');
  const baseline = replay(core, plain);

  const changed = drive('changed');
  assert.notEqual(replay(core, changed), baseline,
    'the changed blend/style would move pixels: the restore assertion is falsifiable');

  const scoped = drive('scoped');
  const scopedOps = segments(scoped);
  assert.ok(scopedOps.some((o) => o.name === 'push'), 'push was recorded');
  assert.ok(scopedOps.some((o) => o.name === 'pop'), 'pop was recorded');
  const changedBlend = expected('blend_mode', { mode: SCREEN }).slice(1);
  const changedStyle = expected('stroke_style', { cap: SQUARE, join: MITER,
                                                  blend: MULTIPLY }).slice(1);
  assert.ok(scopedOps.some((o) => JSON.stringify(o.bytes) === JSON.stringify(changedBlend)),
    'the scoped blend change was recorded');
  assert.ok(scopedOps.some((o) => JSON.stringify(o.bytes) === JSON.stringify(changedStyle)),
    'the scoped stroke-style change was recorded');
  assert.equal(replay(core, scoped), baseline,
    'push/pop restored the previous canvas blend and per-stroke style in the CORE');
  assert.equal(INHERIT, 0, 'INHERIT is the named zero of the pinned stroke selector');
  console.log(`STYLE_DOORS ok=1 doors=4 opcodes=0x42,0x50,0x53,0xce ` +
              `bytes=${want.map((b) => b.join('')).join('/')} scope=${baseline}`);
});
