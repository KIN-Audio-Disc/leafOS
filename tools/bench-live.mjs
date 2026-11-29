#!/usr/bin/env node
/* bench-live.mjs — measure the LIVE leafOS draw path, not the retired scenes.
 *
 * The C scene corpus in tests/scenes_expect.c is historical: those pages were
 * retired and their scenes no longer paint a frame. A benchmark of them would
 * report timings for a blank panel. This tool drives what actually ships:
 *
 *   AS World fact -> drawWorld() -> ops bytes -> lk_wasm_replay_ops -> panel
 *
 * Both halves are built from source with the same commands the replay suite
 * uses. The clock lives in this host tool only; the core and the AS module
 * remain freestanding and clock-free. For each screen it prints the median
 * producer time, the median replay time, and the core's deterministic work
 * counters. Frame hashes are checked on every iteration, so a timing row can
 * never hide a non-deterministic draw.
 *
 * usage: node tools/bench-live.mjs [--iters N] [--screen NAME]
 */
import { spawnSync } from "node:child_process";
import { createHash } from "node:crypto";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { performance } from "node:perf_hooks";
import { fileURLToPath } from "node:url";

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..");
const asc = path.join(root, "node_modules", ".bin", "asc");
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), "leafos-bench-live-"));
const PAGES = ["home", "browse", "playing", "playlist", "history", "settings"];

function run(command, args) {
  const r = spawnSync(command, args, { cwd: root, encoding: "utf8", maxBuffer: 32 * 1024 * 1024 });
  if (r.error) throw r.error;
  if (r.status !== 0) {
    console.error(r.stdout, r.stderr);
    process.exit(1);
  }
  return r;
}

/* The 64-byte World block is an ABI fact, spelled once in
 * tests/leafos-as-pages.test.mjs. Copied here rather than imported so the
 * benchmark stays a single host file. */
function writeWorld(view, ptr, screen, tick) {
  for (let i = 0; i < 64; i++) view.setUint8(ptr + i, 0);
  view.setUint16(ptr + 0, 0x574c, true);
  view.setUint8(ptr + 2, 1);
  view.setUint8(ptr + 3, screen);
  view.setUint8(ptr + 4, 1);
  view.setUint8(ptr + 5, 1);
  view.setUint8(ptr + 6, 1);
  view.setUint8(ptr + 7, 1);
  view.setUint16(ptr + 10, 2 + screen, true);
  view.setUint16(ptr + 12, 6, true);
  view.setUint32(ptr + 14, tick, true);
  view.setUint8(ptr + 18, 72);
  view.setUint8(ptr + 19, 1);
  view.setUint16(ptr + 20, 20, true);
  view.setUint16(ptr + 22, 7, true);
  view.setUint32(ptr + 24, 12, true);
  view.setUint32(ptr + 28, 180, true);
  view.setUint8(ptr + 33, 1);
  for (let i = 0; i < 4; i++) view.setUint8(ptr + 48 + i, 1);
  view.setUint16(ptr + 52, 3, true);
  new Uint8Array(view.buffer, ptr + 56, 3).set([0x4b, 0x49, 0x4e]);
}

function stats(samples) {
  const sorted = samples.slice().sort((a, b) => a - b);
  return {
    min: sorted[0],
    median: sorted[Math.floor(sorted.length / 2)],
    p95: sorted[Math.floor((sorted.length - 1) * 95 / 100)],
  };
}

function hashCore(x) {
  const lo = x.lk_wasm_hash_lo() >>> 0;
  const hi = x.lk_wasm_hash_hi() >>> 0;
  return `${hi.toString(16).padStart(8, "0")}${lo.toString(16).padStart(8, "0")}`;
}

function parseArgs(argv) {
  let iters = 50;
  let only = null;
  for (let i = 0; i < argv.length; i++) {
    if (argv[i] === "--iters" && i + 1 < argv.length) {
      iters = Number(argv[++i]);
      if (!Number.isInteger(iters) || iters < 1) {
        console.error("bench-live: --iters needs a positive integer");
        process.exit(2);
      }
    } else if (argv[i] === "--screen" && i + 1 < argv.length) {
      only = argv[++i];
      if (!PAGES.includes(only)) {
        console.error(`bench-live: unknown screen '${only}'`);
        process.exit(2);
      }
    } else {
      console.error(`bench-live: unknown argument '${argv[i]}'`);
      process.exit(2);
    }
  }
  return { iters, only };
}

async function main() {
  const { iters, only } = parseArgs(process.argv.slice(2));
  if (!fs.existsSync(asc)) {
    console.error("bench-live: asc is missing: run npm ci");
    process.exit(1);
  }

  const creative = path.join(tmp, "creative.wasm");
  const compiled = spawnSync(asc, ["as/entry.ts", "--outFile", creative,
                                   "--runtime", "stub", "--use", "abort=", "--use", "trace="],
                             { cwd: root, encoding: "utf8", maxBuffer: 16 * 1024 * 1024 });
  if (compiled.status !== 0) {
    console.error(compiled.stdout, compiled.stderr);
    process.exit(1);
  }
  run(process.execPath, ["scripts/build-leafos-wasm.mjs", "--out", tmp]);

  const asMod = await WebAssembly.compile(fs.readFileSync(creative));
  const coreMod = await WebAssembly.compile(fs.readFileSync(path.join(tmp, "leafos-core.wasm")));
  if (WebAssembly.Module.imports(asMod).length || WebAssembly.Module.imports(coreMod).length) {
    console.error("bench-live: a module has host imports; the boundary changed");
    process.exit(1);
  }
  const core = (await WebAssembly.instantiate(coreMod, {})).exports;
  if (core.lk_wasm_init() !== 1) {
    console.error("bench-live: core init failed");
    process.exit(1);
  }
  core.lk_wasm_color_scene(0);
  const dst = core.lk_wasm_heap_base() >>> 0;

  for (let screen = 0; screen < PAGES.length; screen++) {
    const name = PAGES[screen];
    if (only !== null && only !== name) continue;

    /* The presentation loop refuses a repeated tick, so each producer sample
     * gets a fresh module instance. Instantiation is setup, outside the clock. */
    const first = (await WebAssembly.instantiate(asMod, {})).exports;
    writeWorld(new DataView(first.memory.buffer), first.world_ptr(), screen, screen * 2);
    const len = first.drawWorld(64);
    if (len <= 0 || first.overflow() !== 0) {
      console.error(`bench-live: ${name} produced no ops or overflowed`);
      process.exit(1);
    }
    const ops = Buffer.from(new Uint8Array(first.memory.buffer, first.ops_ptr(), len));
    const opHash = createHash("sha256").update(ops).digest("hex");
    const segments = first.ops_segments();
    const produce = [];

    for (let i = 0; i < iters; i++) {
      const as = (await WebAssembly.instantiate(asMod, {})).exports;
      writeWorld(new DataView(as.memory.buffer), as.world_ptr(), screen, screen * 2);
      const t0 = performance.now();
      const got = as.drawWorld(64);
      produce.push((performance.now() - t0) * 1e6);
      if (got !== len || as.overflow() !== 0 ||
          createHash("sha256").update(new Uint8Array(as.memory.buffer, as.ops_ptr(), got)).digest("hex") !== opHash) {
        console.error(`bench-live: ${name} is not deterministic in the producer`);
        process.exit(1);
      }
    }

    if (dst + ops.length > core.memory.buffer.byteLength) core.memory.grow(1);
    new Uint8Array(core.memory.buffer).set(ops, dst);
    if (core.lk_wasm_replay_ops(dst, len) !== 0) {
      console.error(`bench-live: ${name} ops were refused by the core`);
      process.exit(1);
    }
    const frame = hashCore(core);
    const replay = [];
    for (let i = 0; i < iters; i++) {
      new Uint8Array(core.memory.buffer).set(ops, dst);
      const t0 = performance.now();
      if (core.lk_wasm_replay_ops(dst, len) !== 0) {
        console.error(`bench-live: ${name} replay failed on iteration ${i}`);
        process.exit(1);
      }
      replay.push((performance.now() - t0) * 1e6);
      if (hashCore(core) !== frame) {
        console.error(`bench-live: ${name} is not deterministic in the executor`);
        process.exit(1);
      }
    }

    const p = stats(produce);
    const r = stats(replay);
    console.log(`BENCH ${name} iters=${iters} ops=${len} segments=${segments} ` +
                `produce_ns_min=${Math.round(p.min)} produce_ns_median=${Math.round(p.median)} ` +
                `replay_ns_min=${Math.round(r.min)} replay_ns_median=${Math.round(r.median)} ` +
                `replay_ns_p95=${Math.round(r.p95)} gfx_ops=${core.lk_wasm_gfx_ops()} ` +
                `dirty_lines=${core.lk_wasm_dirty_lines()} touched_pixels=${core.lk_wasm_touched_pixels()} ` +
                `ops_sha256=${opHash.slice(0, 16)} frame=${frame}`);
  }
}

main();
