/* leafos-transition-display.test.mjs — Phase B2: the shared AS presentation
 * path makes the core's transition readback visible without a new door.
 *
 * The shipped entry is compiled as-is, the core is built from this source and
 * the frame is read as the recorder's op stream. Opcode numbers, field widths
 * and the transition kind numbers come from the pinned table and core header;
 * the Q16/Q8 units come from the generated pin view.
 */
import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import {
  appendStateHost, assertCoreFreestanding, assertShippedImportSet,
  buildCore, compileSketch, createCore, decodeRecord, frameBytes, instantiateSketch
} from '../tools/sketch-host.mjs';
import {
  OPS, WIRE_VERSION, fixedPayloadSize
} from '../third_party/kin-engines/kdp/ops/generated/ops_host.mjs';
import { Q16_ONE, Q8_ONE } from '../tools/pins.generated.mjs';
import { root } from './harness.mjs';

const opsDoc = JSON.parse(fs.readFileSync(path.join(root, 'third_party',
  'kin-engines', 'kdp', 'ops', 'ops.json'), 'utf8'));
const opByName = (name) => OPS.find((op) => op.name === name);
const CODE = (name) => {
  const op = opByName(name);
  assert.ok(op && op.opcode !== undefined, `the pinned table has no ${name}`);
  return op.opcode;
};
const blobOf = (op) => opsDoc.ops.find((row) => row.name === op.name)?.blob;
const width = (type) => Math.max(0, fixedPayloadSize({ wire: [`${type} _`] }));
const fixedLen = (op) => fixedPayloadSize({
  ...op, wire: (op.wire ?? []).filter((f) => fixedPayloadSize({ wire: [f] }) >= 0),
});
const fieldOff = (name, key) => {
  let at = 0;
  for (const field of opByName(name).wire ?? []) {
    const [type, word] = field.split(' ');
    if (word === key) return at;
    at += width(type);
  }
  assert.fail(`${name}.${key}: no pinned field`);
};
const read32 = (bytes, at) =>
  (bytes[at] | (bytes[at + 1] << 8) | (bytes[at + 2] << 16) | (bytes[at + 3] << 24)) | 0;
const read8 = (bytes, at) => bytes[at];

/* The core header owns the transition-kind domain, not this test. */
const coreHeader = fs.readFileSync(path.join(root, 'include', 'leafos', 'leafos_core.h'), 'utf8');
const arena = /#define\s+LK_STATE_ARENA_BYTES\s+(\d+)u/.exec(coreHeader);
assert.ok(arena, 'the core header declares LK_STATE_ARENA_BYTES');
const STATE_ARENA = Number(arena[1]);
const TR = Object.fromEntries(['VISIBLE', 'FADE', 'RISE', 'ZOOM'].map((name) => {
  const m = new RegExp(`LK_TR_${name}\\s*=\\s*(\\d+)`).exec(coreHeader);
  assert.ok(m, `the core header has no LK_TR_${name}`);
  return [name, Number(m[1])];
}));

/* Walk every closed segment as the replay does: [u16 length][wire frame],
 * each op consumed at its pinned length (blobs from their declared field). */
function decodeStream(stream) {
  const ops = [];
  let at = 0;
  while (at + 2 <= stream.length) {
    const n = stream[at] | (stream[at + 1] << 8);
    at += 2;
    assert.ok(n > 0 && at + n <= stream.length, 'a recorded segment overruns the stream');
    assert.equal(stream[at], WIRE_VERSION, 'the frame carries the pinned wire version');
    let p = at + opsDoc.wire.header_bytes;
    while (p < at + n) {
      const op = OPS.find((row) => row.opcode === stream[p]);
      assert.ok(op, `unknown opcode 0x${stream[p].toString(16)}`);
      p += 1;
      const start = p;
      p += fixedLen(op);
      assert.ok(p <= at + n, `${op.name}: payload overruns the frame`);
      const blob = blobOf(op);
      let blobBytes = 0;
      if (blob?.fixed !== undefined) blobBytes = blob.fixed;
      else if (blob) {
        const field = op.wire.find((f) => f.endsWith(` ${blob.len_field}`));
        blobBytes = read8(stream, start + fieldOff(op.name, blob.len_field)) * (blob.unit ?? 1);
        assert.ok(field, `${op.name}: no length field for its blob`);
      }
      assert.ok(p + blobBytes <= at + n, `${op.name}: blob overruns the frame`);
      ops.push({ name: op.name, payload: stream.subarray(start, p + blobBytes) });
      p += blobBytes;
      if (op.name === 'end_frame') break;
    }
    assert.equal(p, at + n, 'trailing bytes after END_FRAME');
    at += n;
  }
  assert.equal(at, stream.length, 'a partial [u16 length] record was published');
  return ops;
}

let corePath;
const builtCore = () => (corePath ??= buildCore());

/* Compile the SHIPPED entry with the same asc argv every other seam gate uses. */
let entryWasm;
const entryModule = () => (entryWasm ??= new WebAssembly.Module(fs.readFileSync(
  compileSketch(path.join(root, 'as', 'entry.ts'), 'transition-display'))));

const motion = (core) => {
  const at = core.exports.lk_wasm_state_ptr() >>> 0;
  const coreLen = core.exports.lk_wasm_state_core_len() | 0;
  const bytes = new Uint8Array(core.exports.memory.buffer, at,
                               core.exports.lk_wasm_state_len() | 0);
  assert.equal(bytes[0], CODE('state_core'), 'the core lane opens the channel');
  const hostLen = bytes[coreLen + 1] + 2;
  const len = bytes.length - coreLen - hostLen;
  assert.ok(len > 2, 'the core emitted a motion lane after the shell lane');
  const lane = bytes.subarray(coreLen + hostLen);
  assert.equal(lane[0], CODE('motion_state'), 'the third lane follows the shell lane');
  const { fields } = decodeRecord('motion_state', lane.subarray(2));
  for (const key of ['transition_active', 'transition_kind', 'transition_prog_q16']) {
    assert.ok(fields[key], `the motion lane carries ${key}`);
  }
  return {
    active: fields.transition_active[0],
    kind: fields.transition_kind[0],
    prog: read32(fields.transition_prog_q16, 0),
  };
};

async function session(route, ticks, tick) {
  const core = await createCore(builtCore());
  const module = entryModule();
  assertShippedImportSet(module);
  assertCoreFreestanding(core.module);
  const sketch = await instantiateSketch(module, core);
  for (const id of route) {
    assert.equal(core.exports.lk_wasm_screen_req(id), 0, `screen ${id} was refused`);
  }
  for (let i = 0; i < ticks; i++) core.exports.lk_wasm_tick();
  const total = appendStateHost(core);
  const lane = motion(core);
  const len = sketch.exports.present(tick);
  assert.ok(len > 0, `present(${tick}) returned ${len}`);
  assert.equal(sketch.exports.overflow(), 0, 'the frame door overflowed');
  const stream = frameBytes(sketch, len);
  return { core, sketch, x: sketch.exports, total, lane, len,
           stream, ops: decodeStream(stream) };
}

const named = (ops, name) => ops.filter((op) => op.name === name);
const transformWords = (op) => {
  const words = [];
  for (let at = 0; at + 4 <= op.payload.length; at += 4) words.push(read32(op.payload, at));
  return words;
};
const styleAlpha = (op, field) => read8(op.payload, fieldOff('style', field));
const matrixIs = (words, a, b, c, d, e, f) =>
  words.length === 9 && words[0] === a && words[1] === b && words[2] === e &&
  words[3] === c && words[4] === d && words[5] === f;
/* Graphics.pop() re-emits the whole saved style, so a restored scope has a
 * style op immediately after its pop — not merely a balanced op count. */
const assertScopeRestored = (ops) => {
  const at = ops.map((op) => op.name).lastIndexOf('pop');
  assert.ok(at >= 0, 'the wrapper emitted a pop');
  assert.equal(ops[at + 1]?.name, 'style', 'the saved style is re-emitted after the pop');
};

test('the guest reads all three lanes: state_cap is the core arena and a live motion lane presents', async () => {
  const { core, x, total, lane, len } = await session([1], 1, 0);
  assert.equal(x.state_cap(), STATE_ARENA, 'the state copy is the core arena, not the old two-lane cap');
  assert.equal(STATE_ARENA, 384, 'the core arena is the three-lane capacity');
  assert.equal(total, core.exports.lk_wasm_state_len(), 'the shell lane was appended');
  assert.equal(x.state_len(), total, 'the guest copied core + shell + motion, without truncation');
  assert.ok(total > 0 && total <= x.state_cap(), 'the copied lanes fit the guest buffer');
  assert.equal(x.state_present(), 1, 'the core lane is present');
  assert.equal(x.screen(), 1, 'the displayed screen fact was read');
  assert.equal(x.active_sketch(), 1, 'BROWSE is the active sketch');
  assert.equal(lane.active, 1, 'the motion lane carries a live transition');
  assert.equal(lane.kind, TR.RISE, 'screen 1 arms RISE in the registry');
  assert.ok(len > 0, 'a live motion lane still presents a positive frame');
});

test('RISE shows a scoped downward translation, then settles to the plain page', async () => {
  const active = await session([1], 1, 0);
  assert.equal(active.lane.kind, TR.RISE, 'the lane is the RISE sweep');
  const offset = (((Q16_ONE - active.lane.prog) * 24) >> 16) * Q16_ONE;
  const wanted = [Q16_ONE, 0, 0, Q16_ONE, 0, offset];
  assert.ok(named(active.ops, 'transform').some((op) => matrixIs(transformWords(op), ...wanted)),
    `no RISE translation ${wanted.join(',')}: ` +
    named(active.ops, 'transform').map((op) => transformWords(op).slice(0, 6).join(',')).join(' | '));
  assert.equal(named(active.ops, 'push').length, 1, 'the wrapper opens one scope');
  assert.equal(named(active.ops, 'pop').length, 1, 'the wrapper closes one scope');
  assertScopeRestored(active.ops);

  const settled = await session([1], 31, 2);
  assert.equal(settled.lane.active, 0, 'the sweep settled');
  assert.equal(settled.lane.prog, Q16_ONE, 'progress reached ONE');
  assert.ok(!named(settled.ops, 'transform').some((op) => matrixIs(transformWords(op), ...wanted)),
    'a settled page still carries the RISE offset');
  assert.equal(named(settled.ops, 'push').length, 0, 'BROWSE draws plain when no sweep is active');
  assert.equal(named(settled.ops, 'pop').length, 0, 'no scope was left behind');
  assert.notDeepEqual(active.stream, settled.stream, 'the presented frame changed with the sweep');
});

test('FADE shows the Q16 pen alpha, then restores the page ink', async () => {
  const active = await session([2, 0], 1, 0);
  assert.equal(active.lane.kind, TR.FADE, 'the lane is the FADE sweep');
  const alpha = Math.max(1, (active.lane.prog * 255) >> 16);
  const faded = (op) => ['fill_a', 'stroke_a', 'text_a']
    .every((field) => styleAlpha(op, field) === alpha);
  assert.ok(named(active.ops, 'style').some(faded),
    `no style op carries the faded alpha ${alpha}`);
  assertScopeRestored(active.ops);
  const settled = await session([2, 0], 31, 2);
  assert.equal(settled.lane.active, 0, 'the sweep settled');
  assert.ok(!named(settled.ops, 'style').some(faded),
    'the faded alpha survived into the settled page');
  assert.equal(named(active.ops, 'push').length - named(settled.ops, 'push').length, 1,
    'FADE opened one scope');
  assert.equal(named(active.ops, 'pop').length - named(settled.ops, 'pop').length, 1,
    'FADE closed one scope');
  assert.notDeepEqual(active.stream, settled.stream, 'the presented frame changed with the sweep');
});

test('ZOOM shows a scoped uniform Q8 scale, then settles to the plain page', async () => {
  const active = await session([2], 1, 0);
  assert.equal(active.lane.kind, TR.ZOOM, 'the lane is the ZOOM sweep');
  const q8 = Q8_ONE + ((active.lane.prog * 32) >> 16);
  const q16 = q8 << 8;
  const wanted = [q16, 0, 0, q16, 0, 0];
  assert.ok(named(active.ops, 'transform').some((op) => matrixIs(transformWords(op), ...wanted)),
    `no ZOOM scale ${q16}: ` +
    named(active.ops, 'transform').map((op) => transformWords(op).slice(0, 6).join(',')).join(' | '));
  assertScopeRestored(active.ops);

  const settled = await session([2], 31, 2);
  assert.equal(settled.lane.active, 0, 'the sweep settled');
  assert.ok(!named(settled.ops, 'transform').some((op) => matrixIs(transformWords(op), ...wanted)),
    'a settled page still carries the ZOOM scale');
  assert.equal(named(active.ops, 'push').length - named(settled.ops, 'push').length, 1,
    'ZOOM opened one scope');
  assert.equal(named(active.ops, 'pop').length - named(settled.ops, 'pop').length, 1,
    'ZOOM closed one scope');
  assert.notDeepEqual(active.stream, settled.stream, 'the presented frame changed with the sweep');
});
