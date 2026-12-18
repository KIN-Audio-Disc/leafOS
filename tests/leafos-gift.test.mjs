/* leafos-gift.test.mjs — one page-owned @gift tap, proved in the ONE AS store.
 *
 * ADR 0001 §"the AS guest authors the fact store": HOME declares the seventh
 * sector, the C core records the hit, and the AS page handler writes the fact.
 * There is NO C producer, NO new ABI door and NO new wire field for a gift:
 * giftSeq/giftAction/giftTap are AS-only fields with no generated id, so the
 * published worldAuthored record keeps exactly the pinned TLV+CRC shape. The
 * host reads these facts through read-only probes on the shipped module — the
 * same module the tap drove, not a second instance or a hand-mirrored call.
 *
 * Gate: node --test tests/leafos-gift.test.mjs
 */
import test from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import {
  compileSketch, buildCore, createCore, instantiateSketch,
  assertShippedImportSet, assertCoreFreestanding, appendStateHost,
  decodeRecord, RECORDS
} from "../tools/sketch-host.mjs";
import { root } from "./harness.mjs";

/* Angles, action ids and sector indices are READ from the generated nav view.
 * A literal here would let the test drift away from the page declaration. */
function grid(name) {
  const text = fs.readFileSync(path.join(root, "src", "generated", "nav.generated.ts"), "utf8");
  const m = new RegExp(`export const ${name}(?:: [^=]+)? = \\[([\\s\\S]*?)\\n\\];`).exec(text);
  assert.ok(m, `the generated nav view has no ${name}`);
  return m[1].split("\n").map((line) => line.trim()).filter(Boolean)
    .map((line) => JSON.parse(line.replace(/,$/, "")));
}
const ACTIONS = grid("ACTION_NAMES");
const IDS = grid("RING_IDS")[0];
const ANGLES = grid("RING_ANGLES")[0];
const GIFT_ACTION = ACTIONS.indexOf("gift");
const GIFT_SECTOR = IDS.indexOf("gift");
assert.ok(GIFT_ACTION > 0 && GIFT_SECTOR > 0, "HOME declares the @gift action and sector");
/* The event's `a` is an int16 clock: (int16_t)(uint16_t)BAM16, as in the
 * nav parity log. The full angle stays a fact of the generated table. */
const GIFT_EVENT_ANGLE = ANGLES[GIFT_SECTOR] > 32767
  ? ANGLES[GIFT_SECTOR] - 65536 : ANGLES[GIFT_SECTOR];

const CRC_POLY = (() => {
  const text = fs.readFileSync(path.join(root, "include", "leafos", "leafos_wire.h"), "utf8");
  const m = /0xEDB88320/i.exec(text);
  assert.ok(m, "leafos_wire.h must name the reflected CRC-32 polynomial");
  return Number(m[0]);
})();
function crc32(bytes) {
  let c = 0xffffffff;
  for (const b of bytes) {
    c ^= b;
    for (let bit = 0; bit < 8; bit++) c = (c >>> 1) ^ ((c & 1) ? CRC_POLY : 0);
  }
  return (c ^ 0xffffffff) >>> 0;
}
function fieldInt(fields, name) {
  const b = fields[name];
  assert.ok(b, `the authored record has no ${name}`);
  const dv = new DataView(b.buffer, b.byteOffset, b.byteLength);
  if (b.byteLength === 1) return dv.getUint8(0);
  if (b.byteLength === 2) return dv.getUint16(0, true);
  if (b.byteLength === 4) return dv.getUint32(0, true);
  assert.fail(`${name} has an unexpected width ${b.byteLength}`);
}

let guestModule;
const shipped = () => (guestModule ??= new WebAssembly.Module(fs.readFileSync(
  compileSketch(path.join(root, "src", "entry.ts"), "gift"))));
let corePath;
const coreWasm = () => (corePath ??= buildCore());

test("one gift tap is recorded in the authored store, not on the wire", async () => {
  const module = shipped();
  assertShippedImportSet(module);
  const core = await createCore(coreWasm());
  assertCoreFreestanding(core.module);
  const sketch = await instantiateSketch(module, core);
  const x = sketch.exports;
  for (const name of ["authoredGiftSeq", "authoredGiftAction", "authoredGiftTap"]) {
    assert.equal(typeof x[name], "function", `the shipped module exports ${name}`);
  }
  assert.equal(x.authoredGiftSeq(), 0, "a fresh store has no gift fact");

  /* ONE tap on the generated @gift sector. The core records the hit; the
   * guest's router hands the generated action id to HOME's handler, which is
   * the only writer of the AS-only gift fields. */
  core.exports.lk_wasm_event(2, GIFT_EVENT_ANGLE, 130, 0);
  core.exports.lk_wasm_tick();
  appendStateHost(core, { label: "KIN" });
  assert.ok(x.present(0) > 0, "the gift tick presented");

  assert.equal(x.authoredGiftSeq(), 1, "one tap advanced the monotonic sequence once");
  assert.equal(x.authoredGiftAction(), GIFT_ACTION,
    "giftAction is the generated @gift action id, not an invented number");
  assert.equal(x.authoredGiftTap(), GIFT_SECTOR,
    "giftTap names the generated sector index of the tap");
  assert.equal(sketch.crossings.byName.lk_wasm_world_authored, 1,
    "the one existing authored door published once; no new door was added");
  const coreFields = decodeRecord("state_core", new Uint8Array(
    core.exports.memory.buffer,
    (core.exports.lk_wasm_state_ptr() >>> 0) + 2,
    core.exports.lk_wasm_state_core_len() - 2).slice()).fields;
  assert.equal(fieldInt(coreFields, "nav_hit_action"), GIFT_ACTION,
    "the store's action id is the core's already-wired generated id");

  /* The published bytes are still the PINNED record: no TLV triple, id or
   * width was invented for an AS-only fact, and the CRC covers exactly those
   * record bytes. */
  const published = sketch.host.lk_wasm_world_authored.published;
  const derived = RECORDS.state_core.reduce((n, f) => n + 2 + f.width, 0) + 4;
  assert.equal(published.len, derived, "no AS-only field entered the pinned record");
  const decoded = decodeRecord("state_core", published.bytes.subarray(0, published.len - 4));
  assert.equal(decoded.unknown.length, 0, "no invented id in the authored record");
  assert.equal(Object.keys(decoded.fields).length, RECORDS.state_core.length,
    "the authored record still carries exactly the pinned fields");
  const crc = new DataView(published.bytes.buffer, published.bytes.byteOffset,
    published.bytes.byteLength).getUint32(published.len - 4, true);
  assert.equal(crc, crc32(published.bytes.subarray(0, published.len - 4)),
    "the trailing CRC covers the record, not an AS-only extension");
  for (const field of RECORDS.state_core) {
    assert.doesNotMatch(field.name, /gift|imu/i,
      "the pinned wire table declares no gift/imu field in this change");
  }
  const generated = fs.readFileSync(path.join(root, "src", "generated", "state.generated.ts"), "utf8");
  assert.doesNotMatch(generated, /STATE_CORE_ID_(GIFT|IMU)/,
    "no generated state id was invented for an AS-only fact");
  console.log(`GIFT_TAP seq=1 action=${GIFT_ACTION} sector=${GIFT_SECTOR} ` +
              `published=${published.len}B fields=${RECORDS.state_core.length}`);
});

test("the sequence is monotonic and an absent lane resets every gift field", async () => {
  const module = shipped();
  const core = await createCore(coreWasm());
  /* The door binding is fixed at instantiation; a mutable pair of wrappers
   * lets ONE guest instance see a present lane and then a NAMED absent one. */
  let absent = false;
  const exports = {
    ...core.exports,
    lk_wasm_state_ptr: () => absent ? 0 : core.exports.lk_wasm_state_ptr(),
    lk_wasm_state_len: () => absent ? 0 : core.exports.lk_wasm_state_len(),
  };
  const sketch = await instantiateSketch(module, { ...core, exports });
  const x = sketch.exports;

  for (const tick of [0, 2]) {
    core.exports.lk_wasm_event(2, GIFT_EVENT_ANGLE, 130, 0);
    core.exports.lk_wasm_tick();
    appendStateHost(core, { label: "KIN" });
    assert.ok(x.present(tick) > 0, `tap tick ${tick} presented`);
  }
  assert.equal(x.authoredGiftSeq(), 2, "the second tap incremented, never wrapped");
  assert.equal(x.authoredGiftAction(), GIFT_ACTION, "the action id is stable across taps");
  assert.equal(x.authoredGiftTap(), GIFT_SECTOR, "the sector is stable across taps");

  /* The core still emits a record, but the lane is NAMED absent to the guest.
   * A last tick's gift must not survive: reset() is the one default home. */
  core.exports.lk_wasm_tick();
  absent = true;
  assert.ok(x.present(4) > 0, "an absent lane still presents");
  assert.equal(x.state_present(), 0, "absence is a named answer");
  assert.equal(x.authoredGiftSeq(), 0, "the sequence was reset, not left stale");
  assert.equal(x.authoredGiftAction(), 0, "the action was reset");
  assert.equal(x.authoredGiftTap(), 0, "the sector was reset");
  console.log("GIFT_ABSENT seq=0 action=0 tap=0 defaults restored");
});
