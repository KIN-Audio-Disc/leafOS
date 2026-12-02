/* sketch-host.mjs — the Node host import builder for the shipped AS module.
 *
 * The core is instantiated with ZERO imports; only the guest imports. The
 * builder DISCOVERS the module's real import list and binds exactly those
 * names — no phantom bindings from the mapping table, and no silent skip —
 * then asserts that the shipped guest's set is the checked-in twenty-three.
 * Blob verbs name guest bytes; this builder copies them into the documented
 * core scratch BEFORE the call, so the core only ever sees (ptr, len) in its
 * own linear memory. No clock lives in either wasm module.
 *
 * THE STATE CHANNEL IS THE ONE COPIED-IN DOOR (lk_wasm_state_read): the core
 * emits its own record into its arena and a guest cannot read another module's
 * memory, so the host copies what is PRESENT — the same shape as the frame
 * door above, and the reason the AS reader never parses the core's pointers.
 * The two lanes are encoded/decoded with the PIN's generated ops_host.mjs, so
 * a test never types an id: `RECORDS`, `encodeRecord` and `decodeRecord` are
 * re-exported here for that. */
import { RECORDS, encodeRecord, decodeRecord } from
  '../third_party/kin-engines/kdp/ops/generated/ops_host.mjs';

export { RECORDS, encodeRecord, decodeRecord };
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { mkdtempSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';

export const root = fileURLToPath(new URL('..', import.meta.url));
export const API = JSON.parse(readFileSync(join(root, 'tools', 'sketch-api.json'), 'utf8'));
/* The shipped as/entry.ts closes over exactly these twenty-three verbs. The
 * generated façade declares the full mapping, but asc tree-shakes every
 * uncalled wrapper, so the module's import set — not the façade's source —
 * is the contract.
 *
 * The SET MOVED with the state channel, and each move has a reason:
 *   + lk_wasm_state_read  the guest's copy door: the core's record is in the
 *                         core's memory, and a sketch reads its own.
 *   + lk_wasm_toggle_play Device.togglePlay() stopped synthesising an
 *                         addressless tap, which the core routes BY SCREEN
 *                         and refuses off PLAYING.
 *   + lk_wasm_image_scaled BROWSE and PLAYING blit the cover the SHELL bound,
 *                         and the handle is state_host.cover (id 69): the
 *                         sketch names a binding, it never picks a resource.
 *   - lk_wasm_event       nothing taps any more: the toggle is a verb.
 * The transport READS left earlier, for the same reason as this change: they
 * come from the record, which the core rebuilds in every tick, so a sketch has
 * ONE answer to each fact. */
export const EXPECTED_SHIPPED_IMPORTS = Object.freeze([
  'lk_wasm_arc_p5', 'lk_wasm_background', 'lk_wasm_circle_d',
  'lk_wasm_fill', 'lk_wasm_image_scaled', 'lk_wasm_liked_toggle',
  'lk_wasm_line', 'lk_wasm_motion_ease', 'lk_wasm_nav_event',
  'lk_wasm_no_fill', 'lk_wasm_no_stroke', 'lk_wasm_record_current',
  'lk_wasm_rect', 'lk_wasm_seek', 'lk_wasm_seek_set',
  'lk_wasm_sketch_begin', 'lk_wasm_sketch_color', 'lk_wasm_sketch_flush',
  'lk_wasm_sketch_frame', 'lk_wasm_state_read', 'lk_wasm_stroke',
  'lk_wasm_text_p5', 'lk_wasm_toggle_play'
].map((name) => `${API.module}.${name}`).sort());
export const EXPECTED_IMPORTS = EXPECTED_SHIPPED_IMPORTS;
export const CORE_WASM = join(root, 'dist', 'leafos-core.wasm');
const ASC = join(root, 'node_modules', '.bin', 'asc');

/* A core built from THIS SOURCE, for the gates that need the state channel:
 * the committed dist/leafos-core.wasm is the last RELEASE's bytes and cannot
 * export an adjective the release has not published yet (AGENTS.md §7). The
 * build is 1.7 s here and lands in a scratch dir, never in dist/. */
export function buildCore(outDir = mkdtempSync(join(tmpdir(), 'leafos-core-'))) {
  const result = spawnSync(process.execPath, [join(root, 'scripts', 'build-leafos-wasm.mjs'),
                                              '--out', outDir],
                           { cwd: root, encoding: 'utf8', maxBuffer: 32 * 1024 * 1024 });
  assert.equal(result.status, 0,
    `the core wasm build failed:\n${result.stdout}\n${result.stderr}`);
  return join(outDir, 'leafos-core.wasm');
}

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
 * the module either imports the shipped twenty-three or the test fails by name
 * with the actual and expected sets in the diff. */
export function assertShippedImportSet(module) {
  assert.deepEqual(importNames(module), [...EXPECTED_SHIPPED_IMPORTS],
    'the shipped AS module must import exactly the expected 23 sketch verbs');
}

/* Instantiate a compiled AS module against one core. The module's own imports
 * drive the binding: each is mapped by tools/sketch-api.json, checked against
 * the core's exports (or the two host helpers), and nothing else is installed.
 * `expected` defaults to the shipped twenty-three; pass a different list for a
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
    } else if (i.name === 'lk_wasm_state_read') {
      /* The state channel: copy what the core emitted in this tick. `len` is
       * what is PRESENT — the core lane plus the shell's, when the shell
       * appended one — and a buffer too small for it refuses with a negative
       * length rather than a prefix no reader could bound. */
      host[i.name] = (ptr, cap) => {
        count(i.name);
        const src = core.exports.lk_wasm_state_ptr() >>> 0;
        const len = core.exports.lk_wasm_state_len() | 0;
        if (src === 0 || len <= 0) return 0;
        if (len > (cap | 0)) return -(len + 1);
        new Uint8Array(guest.memory.buffer, ptr >>> 0, len)
          .set(new Uint8Array(core.exports.memory.buffer, src, len));
        return len;
      };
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

/* THE SHELL'S HALF of the state channel, the way a real shell does it: encode a
 * state_host record with the PIN's own encoder (ids and widths never typed
 * here) and hand it to the core's append door, which validates the walk before
 * a byte lands. `fg`/`bg`/`accent` are packed RGBA words (r | g<<8 | b<<16 |
 * a<<24), `layers` packs one byte per layer gate, `label` is drawn as UTF-8,
 * and `cover` is the resource handle the shell bound. The core's own lane is
 * untouched by construction, and the next tick clears this one. */
/* The host words pack r in the LOW byte (g << 8, b << 16, a << 24), which is
 * the one packing the wire and the AS reader share. */
export function rgba(r, g, b, a = 255) {
  return ((r & 0xff) | ((g & 0xff) << 8) | ((b & 0xff) << 16) | ((a & 0xff) << 24)) >>> 0;
}

export function appendStateHost(core, values = {}) {
  const rec = encodeRecord('state_host', {
    fg: values.fg ?? rgba(250, 250, 250),
    bg: values.bg ?? rgba(0, 0, 0),
    accent: values.accent ?? rgba(80, 140, 255),
    layers: values.layers ?? 0x01010101,
    label: values.label ?? 'KIN',
    /* Undefined is OMITTED, not zero: a record with no cover field is "the
     * shell bound no resource", which is the path a page must not blit. */
    cover: values.cover
  });
  const at = core.exports.lk_wasm_heap_base() >>> 0;
  const mem = new Uint8Array(core.exports.memory.buffer);
  if (at + rec.length > mem.byteLength) core.exports.memory.grow(1);
  new Uint8Array(core.exports.memory.buffer).set(rec, at);
  const rc = core.exports.lk_wasm_state_host(at, rec.length);
  assert.ok(rc >= 0, `lk_wasm_state_host refused the shell's record: ${rc}`);
  return rc;
}

/* The core's own lane, decoded with the pin's reader: what a consumer asserts
 * against, by field NAME. */
export function decodeStateCore(core) {
  const at = core.exports.lk_wasm_state_ptr() >>> 0;
  const len = core.exports.lk_wasm_state_core_len() | 0;
  if (at === 0 || len < 2) return null;
  const lane = new Uint8Array(core.exports.memory.buffer, at, len);
  return decodeRecord('state_core', lane.subarray(2)).fields;
}
