/* leafos-as-wire.test.mjs — byte oracle for the AssemblyScript op writer.
 *
 * as/wire.ts is a port of the pinned KDP v2 framing and generated emitters.
 * This test compiles a probe that calls EVERY public emitter and compares the
 * captured segment stream with a committed golden. A generator may replace the
 * hand-written writer only when this test stays green.
 */
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { existsSync, mkdtempSync, readFileSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { test } from 'node:test';
import { fileURLToPath } from 'node:url';

const root = fileURLToPath(new URL('..', import.meta.url));
const asc = join(root, 'node_modules', '.bin', 'asc');
const goldenPath = join(root, 'tests', 'fixtures', 'as-wire-emit.golden.json');

function crc16(bytes, start, count) {
  let sum = 0xffff;
  for (let i = 0; i < count; i++) {
    sum ^= bytes[start + i] << 8;
    for (let bit = 0; bit < 8; bit++) {
      sum = (sum & 0x8000) !== 0 ? ((sum << 1) ^ 0x1021) & 0xffff : (sum << 1) & 0xffff;
    }
  }
  return sum;
}

function fixedPayloadSize(opcode, frame, at) {
  const p = at + 1;
  switch (opcode) {
    case 0x00: case 0x45: case 0x46: case 0x48: case 0x4a: return 0;
    case 0x01: case 0x47: case 0x83: return 2;
    case 0x02: case 0x05: case 0x07: return 10 + (opcode === 0x05 || opcode === 0x07 ? 1 : 0);
    case 0x03: return 11;
    case 0x04: case 0x51: case 0xc7: return 8;
    case 0x06: return 9 + frame[p + 8];
    case 0x08: return 14;
    case 0x49: return 3;
    case 0x4b: case 0x52: return 6;
    case 0x4c: return 10;
    case 0x4d: return 8;
    case 0x4e: return 1 + frame[p] * 4;
    case 0x4f: return 4 + frame[p + 3] * 4;
    case 0x50: case 0x53: return opcode === 0x50 ? 1 : 4;
    case 0x80: return 13;
    case 0x81: return 8 + frame.readUInt16LE(p + 6);
    case 0x82: case 0x84: case 0xc4: return opcode === 0x82 ? 6 : opcode === 0x84 ? 6 + frame[p + 5] : 9;
    case 0xc2: case 0xc3: return 11 + frame[p + 10];
    case 0xc5: case 0xca: return opcode === 0xc5 ? 12 : 13;
    case 0xc6: return 13;
    case 0xc8: return 16 + frame.readUInt16LE(p + 10);
    case 0xc9: return 15;
    default: return -1;
  }
}

function compileProbe() {
  assert.ok(existsSync(asc), `${asc} is missing: run npm ci`);
  const dir = mkdtempSync(join(tmpdir(), 'leafos-as-wire-'));
  const out = join(dir, 'probe.wasm');
  const result = spawnSync(
    asc,
    [
      'tests/fixtures/as-wire-probe.ts',
      '--outFile', out,
      '--runtime', 'stub',
      '--use', 'abort=',
      '--use', 'trace='
    ],
    { cwd: root, encoding: 'utf8', maxBuffer: 16 * 1024 * 1024 }
  );
  assert.equal(result.status, 0, `asc failed:\n${result.stdout}\n${result.stderr}`);
  return out;
}

test('AS wire writer emits the golden byte stream and valid CRCs', async () => {
  const module = await WebAssembly.compile(readFileSync(compileProbe()));
  assert.deepEqual(WebAssembly.Module.imports(module), [], 'the probe has no host imports');
  const x = (await WebAssembly.instantiate(module, {})).exports;
  const bytes = new Uint8Array(x.memory.buffer);
  const len = x.emit_all();

  assert.ok(len > 0, 'the probe emitted no bytes');
  assert.equal(x.overflow(), 0, 'the probe overflowed the segment arena');
  assert.ok(x.segments() > 0, 'the probe closed at least one segment');

  const stream = Buffer.from(bytes.subarray(x.ops_ptr(), x.ops_ptr() + len));
  const segments = [];
  const opcodes = new Set();
  let off = 0;
  while (off < stream.length) {
    assert.ok(off + 2 <= stream.length, 'truncated segment length');
    const size = stream.readUInt16LE(off);
    assert.ok(size >= 9 && off + 2 + size <= stream.length, 'truncated segment bytes');
    const frame = stream.subarray(off + 2, off + 2 + size);
    assert.equal(frame[0], 2, 'wire version is 2');
    assert.equal(frame[4], 0, 'probe uses the flag-clear dialect');
    assert.equal(frame[frame.length - 3], 0, 'END_FRAME is last');
    const crc = frame.readUInt16LE(frame.length - 2);
    assert.equal(crc, crc16(frame, 6, frame.length - 9), 'segment CRC covers the ops');
    let i = 6;
    for (;;) {
      const opcode = frame[i];
      opcodes.add(opcode);
      const payload = fixedPayloadSize(opcode, frame, i);
      assert.ok(payload >= 0, `unknown probe opcode 0x${opcode.toString(16)}`);
      assert.ok(i + 1 + payload <= frame.length - 2, `opcode 0x${opcode.toString(16)} overruns END_FRAME`);
      if (opcode === 0) break;
      i += 1 + payload;
    }
    assert.equal(i, frame.length - 3, 'the op walk lands exactly on END_FRAME');
    segments.push(frame.toString('hex'));
    off += 2 + size;
  }
  assert.equal(off, stream.length, 'segment records exactly fill the stream');

  const actual = {
    bytes: len,
    segments: x.segments(),
    opcodes: [...opcodes].sort((a, b) => a - b).map((v) => `0x${v.toString(16).padStart(2, '0')}`),
    sha256: createHash('sha256').update(stream).digest('hex'),
    frames: segments
  };
  if (process.env.UPDATE_GOLDEN === '1') {
    writeFileSync(goldenPath, `${JSON.stringify(actual, null, 2)}\n`);
    return;
  }
  assert.ok(existsSync(goldenPath), 'golden is missing: run UPDATE_GOLDEN=1 once');
  assert.deepEqual(actual, JSON.parse(readFileSync(goldenPath, 'utf8')));
});
