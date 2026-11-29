/* sketch-host.mjs — the Node host import builder for the shipped AS module.
 *
 * The core is instantiated with ZERO imports; only the guest imports. The
 * builder DISCOVERS the module's real import list and binds exactly those
 * names — no phantom bindings from the mapping table, and no silent skip —
 * then asserts that the shipped guest's set is the checked-in sixteen.
 * Blob verbs name guest bytes; this builder copies them into the documented
 * core scratch BEFORE the call, so the core only ever sees (ptr, len) in its
 * own linear memory. No clock lives in either wasm module.
 */
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { mkdtempSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';

export const root = fileURLToPath(new URL('..', import.meta.url));
export const API = JSON.parse(readFileSync(join(root, 'tools', 'sketch-api.json'), 'utf8'));
/* The shipped as/entry.ts closes over exactly these sixteen verbs. The
 * generated façade declares the full mapping, but asc tree-shakes every
 * uncalled wrapper, so the module's import set — not the façade's source —
 * is the contract. arc_p5 joined when HOME began drawing its own ring. */
export const EXPECTED_SHIPPED_IMPORTS = Object.freeze([
  'lk_wasm_arc_p5', 'lk_wasm_background', 'lk_wasm_blit', 'lk_wasm_circle_d',
  'lk_wasm_fill',
  'lk_wasm_line', 'lk_wasm_nav_event', 'lk_wasm_no_fill', 'lk_wasm_no_stroke',
  'lk_wasm_rect', 'lk_wasm_sketch_begin', 'lk_wasm_sketch_color',
  'lk_wasm_sketch_flush', 'lk_wasm_sketch_frame', 'lk_wasm_stroke',
  'lk_wasm_text_p5'
].map((name) => `${API.module}.${name}`).sort());
export const EXPECTED_IMPORTS = EXPECTED_SHIPPED_IMPORTS;
export const CORE_WASM = join(root, 'dist', 'leafos-core.wasm');
const ASC = join(root, 'node_modules', '.bin', 'asc');

export function compileSketch(source, label = 'sketch') {
  assert.ok(readFileSync, 'node fs is available');
  const dir = mkdtempSync(join(tmpdir(), `leafos-${label}-`));
  const out = join(dir, `${label}.wasm`);
  const result = spawnSync(ASC, [source, '--outFile', out,
                                 '--runtime', 'stub', '--use', 'abort=', '--use', 'trace='],
                           { cwd: root, encoding: 'utf8', maxBuffer: 32 * 1024 * 1024 });
  assert.equal(result.status, 0, `asc failed for ${source}:\n${result.stdout}\n${result.stderr}`);
  return out;
}

export function assertCoreFreestanding(module) {
  assert.deepEqual(WebAssembly.Module.imports(module), [],
    'the core must stay freestanding: the WAMR host supplies nothing');
}

export async function createCore(wasmPath = CORE_WASM) {
  const module = new WebAssembly.Module(readFileSync(wasmPath));
  assertCoreFreestanding(module);
  const exports = (await WebAssembly.instantiate(module, {})).exports;
  assert.equal(exports.lk_wasm_init(), 1, 'lk_wasm_init must carve the core arena');
  const scratchPtr = exports.lk_wasm_sketch_scratch_ptr() >>> 0;
  const scratchCap = exports.lk_wasm_sketch_scratch_cap() | 0;
  assert.ok(scratchPtr > 0 && scratchCap >= 4096, 'the core scratch is unusable');
  return { module, exports, scratchPtr, scratchCap };
}

export function importNames(module) {
  return WebAssembly.Module.imports(module)
    .map((i) => `${i.module}.${i.name}`).sort();
}

/* Named assertion, shared by the page, World, replay and byte-proof gates:
 * the module either imports the shipped sixteen or the test fails by name
 * with the actual and expected sets in the diff. */
export function assertShippedImportSet(module) {
  assert.deepEqual(importNames(module), [...EXPECTED_SHIPPED_IMPORTS],
    'the shipped AS module must import exactly the expected 16 sketch verbs');
}

/* Instantiate a compiled AS module against one core. The module's own imports
 * drive the binding: each is mapped by tools/sketch-api.json, checked against
 * the core's exports (or the two host helpers), and nothing else is installed.
 * `expected` defaults to the shipped sixteen; pass a different list for a
 * deliberately narrower probe. `crossings` counts every host call, so the
 * bench reports the real crossing count instead of guessing from source text. */
export async function instantiateSketch(moduleOrPath, core, expected = EXPECTED_SHIPPED_IMPORTS) {
  const module = typeof moduleOrPath === 'string'
    ? new WebAssembly.Module(readFileSync(moduleOrPath))
    : moduleOrPath;
  const discovered = WebAssembly.Module.imports(module);
  const imports = discovered.map((i) => `${i.module}.${i.name}`).sort();
  if (expected !== null) {
    assert.deepEqual(imports, [...expected],
      'the guest import set differs from the expected one');
  }
  assert.ok(discovered.every((i) => i.kind === 'function'),
    'a non-function import crossed the guest boundary');

  let guest = null;
  const crossings = { total: 0, byName: {} };
  const host = {};
  const count = (name) => {
    crossings.total++;
    crossings.byName[name] = (crossings.byName[name] ?? 0) + 1;
  };
  const mapped = new Map([...API.imports, ...API.hostImports]
    .map((entry) => [entry.export, entry]));

  for (const i of discovered) {
    assert.equal(i.module, API.module, `unexpected import module ${i.module}`);
    assert.equal(Object.hasOwn(host, i.name), false, `duplicate import ${i.name}`);
    const entry = mapped.get(i.name);
    assert.ok(entry, `no sketch-api.json mapping for ${i.module}.${i.name}`);
    if (entry.kind === 'blob') {
      assert.deepEqual(entry.externParams.slice(0, 2).map(([name]) => name),
                       ['ptr', 'len'], `${i.name}: a blob must lead with (ptr, len)`);
      const fn = core.exports[i.name];
      assert.equal(typeof fn, 'function', `${i.name} is not exported by the core`);
      host[i.name] = (ptr, len, ...rest) => {
        const n = len | 0;
        assert.ok(n >= 0 && n <= core.scratchCap,
          `${i.name}: guest blob of ${n} B exceeds the core scratch`);
        new Uint8Array(core.exports.memory.buffer, core.scratchPtr, n)
          .set(new Uint8Array(guest.memory.buffer, ptr >>> 0, n));
        count(i.name);
        return fn(core.scratchPtr, n, ...rest);
      };
    } else if (i.name === 'lk_wasm_sketch_begin') {
      host[i.name] = () => {
        count(i.name);
        return core.exports.lk_wasm_sketch_capture_set(core.scratchPtr, core.scratchCap);
      };
    } else if (i.name === 'lk_wasm_sketch_capture_open') {
      host[i.name] = () => {
        count(i.name);
        /* Probe-only door: close the empty segment init leaves open so the
         * recorder can install at a boundary, then point it at its OWN buffer.
         * The shipped begin() keeps its seq semantics and blob scratch. */
        assert.equal(core.exports.lk_wasm_sketch_flush(), 0,
          'lk_wasm_sketch_capture_open: could not close the empty segment');
        const rc = core.exports.lk_wasm_sketch_capture_set(
          core.exports.lk_wasm_sketch_capture_ptr() >>> 0,
          core.exports.lk_wasm_sketch_capture_cap() | 0);
        assert.equal(rc, 0, 'lk_wasm_sketch_capture_open: the door refused to install');
        return 0;
      };
    } else if (i.name === 'lk_wasm_sketch_stream') {
      /* Every CLOSED segment is a [u16 length][wire frame] record in the
       * dedicated recorder. Sprite and image verbs close mid-frame, so a
       * one-segment copy would drop them. A sticky overflow refuses the copy
       * instead of handing back a prefix. */
      host[i.name] = (ptr, cap) => {
        count(i.name);
        const len = core.exports.lk_wasm_sketch_capture_len() | 0;
        assert.equal(core.exports.lk_wasm_sketch_capture_overflow(), 0,
          'the core capture stream overflowed its recorder');
        if (len <= 0) return 0;
        const coreCap = core.exports.lk_wasm_sketch_capture_cap() | 0;
        assert.ok(coreCap > 0 && len <= coreCap,
          `lk_wasm_sketch_stream: ${len} B of capture exceeds the ${coreCap} B recorder`);
        if (len > (cap | 0)) return -(len + 1);
        const src = core.exports.lk_wasm_sketch_capture_ptr() >>> 0;
        assert.ok(src + len <= core.exports.memory.buffer.byteLength,
          'lk_wasm_sketch_stream: capture overruns core memory');
        assert.ok((ptr >>> 0) + len <= guest.memory.buffer.byteLength,
          'lk_wasm_sketch_stream: capture overruns guest memory');
        new Uint8Array(guest.memory.buffer, ptr >>> 0, len)
          .set(new Uint8Array(core.exports.memory.buffer, src, len));
        return len;
      };
    } else if (i.name === 'lk_wasm_nav_event') {
      /* Phase 3b's readback is not in the pinned dist artefact yet: Phase 5
       * rebuilds/re-pins the core with this export. Until then bind an
       * explicit stub that answers 0 for every field, so every frame sees
       * seq 0, kind 0 and zero scroll steps. Delete this branch in Phase 5
       * and let the generic core-export binding below prove the real door. */
      const navEvent = core.exports.lk_wasm_nav_event;
      host[i.name] = typeof navEvent === 'function'
        ? (field) => { count(i.name); return navEvent(field); }
        : (_field) => { count(i.name); return 0; };
    } else if (i.name === 'lk_wasm_sketch_frame') {
      /* The C mirror is a bare segment (six-byte wire header + ops). The
       * retired AS writer exposed it WITH the little-endian u16 segment size
       * that lk_sketch_replay expects. This door restores that framing so the
       * guest's ops buffer is byte-identical to the pre-migration one and the
       * one replay executor accepts it unchanged. */
      host[i.name] = (ptr, cap) => {
        count(i.name);
        const src = core.exports.lk_wasm_sketch();
        const len = core.exports.lk_wasm_sketch_len() | 0;
        if (len <= 0) return 0;
        assert.ok(len <= 0xffff, 'the C segment cannot fit the u16 wire size');
        const wireLen = len + 2;
        if (wireLen > (cap | 0)) return -(wireLen + 1);
        const dst = new Uint8Array(guest.memory.buffer, ptr >>> 0, wireLen);
        dst[0] = len & 0xff;
        dst[1] = (len >>> 8) & 0xff;
        dst.set(new Uint8Array(core.exports.memory.buffer, src >>> 0, len), 2);
        return wireLen;
      };
    } else {
      const fn = core.exports[i.name];
      assert.equal(typeof fn, 'function', `${i.name} is not exported by the core`);
      host[i.name] = (...args) => {
        count(i.name);
        return fn(...args);
      };
    }
  }

  const instance = await WebAssembly.instantiate(module, { [API.module]: host });
  guest = instance.exports;
  assert.equal(typeof guest.memory, 'object', 'the guest has no linear memory');
  return { module, exports: guest, imports, crossings, host };
}

export function frameBytes(sketch, len) {
  return Uint8Array.from(new Uint8Array(sketch.exports.memory.buffer,
                                        sketch.exports.ops_ptr() >>> 0, len | 0));
}

/* The World block the six page gates share: facts only, no op bytes. */
export function writeWorld(view, ptr, screen, tick, opts = {}) {
  for (let i = 0; i < 64; i++) view.setUint8(ptr + i, 0);
  view.setUint16(ptr + 0, 0x574c, true);
  view.setUint8(ptr + 2, 1);
  view.setUint8(ptr + 3, screen);
  view.setUint8(ptr + 4, opts.menuPolar ?? 1);
  view.setUint8(ptr + 5, opts.menuLayer ?? 1);
  view.setUint8(ptr + 6, opts.playing ?? 1);
  view.setUint8(ptr + 7, opts.ringOn ?? 0);
  view.setUint8(ptr + 8, opts.inputType ?? 0);
  view.setUint8(ptr + 9, opts.inputCode ?? 0);
  view.setUint16(ptr + 10, opts.selection ?? 2, true);
  view.setUint16(ptr + 12, opts.sectors ?? 6, true);
  view.setUint32(ptr + 14, tick >>> 0, true);
  view.setUint8(ptr + 18, opts.battery ?? 72);
  view.setUint8(ptr + 19, opts.packStatus ?? 1);
  view.setUint16(ptr + 20, opts.packCount ?? 20, true);
  view.setUint16(ptr + 22, opts.coverId ?? 7, true);
  view.setUint32(ptr + 24, opts.mediaPos ?? 12, true);
  view.setUint32(ptr + 28, opts.mediaDur ?? 180, true);
  view.setUint8(ptr + 32, opts.reason ?? 0);
  view.setUint8(ptr + 33, opts.hint ?? 1);
  view.setUint16(ptr + 34, opts.frameCount ?? (tick >> 1), true);
  const bg = opts.bg ?? [0, 0, 0, 255];
  for (let i = 0; i < 4; i++) view.setUint8(ptr + 40 + i, bg[i]);
  for (let i = 0; i < 4; i++) view.setUint8(ptr + 48 + i, 1);
  view.setUint16(ptr + 52, 3, true);
  new Uint8Array(view.buffer, ptr + 56, 3).set([0x4b, 0x49, 0x4e]);
}
