// leafos sketch-export gate: the ops a frame drew, read through the HOST's door.
//
// WHAT THIS FILE EXISTS FOR. tests/test_sketch.c proves the sketch verbs emit
// the pen's bytes by building the same frame twice — once through the verbs,
// once by hand from the pin's emitters. That proof is inside the C module, and
// it says nothing about the last inch: whether a HOST, which can only call
// `lk_wasm_*` exports, can actually reach those bytes and get the same ops out.
// `lk_sketch_frame` has answered the segment since the sketch landed; until
// `lk_wasm_sketch` / `_len` / `_seq` existed there was no door to it, and a
// mirror (a browser, a KDP transport) would have had to re-implement the
// producer to draw what the device drew. So the claim here is the C file's
// claim taken THROUGH THE DOOR:
//
//   1. THE BYTES DECODE TO THE OPS THE VERBS EMITTED, for a real frame. One
//      `lk_wasm_tick()` on HOME closes the status band's segment through
//      `lk_fill` + `lk_box` (71/83/80 then 81) and `lk_stroke` + `lk_arc`
//      (73/83/80 then 76) — src/screens/layout.c, "the status band". The list
//      below is those two verb groups and nothing else; an op appended,
//      dropped, reordered or mis-sized by the door fails here by name.
//
//   2. THE SEGMENT IS A COHERENT KDP v2 FRAME, not a byte window: the header
//      is version 2 / chunk 0 of 1 / flags 0, the body ends at END_FRAME, the
//      decoded ops consume the length EXACTLY (no trailing byte), and the CRC
//      is recomputed here with this file's own CRC-16/CCITT-FALSE — an
//      independent implementation of the pin's checksum, so "it decodes" is
//      not this test agreeing with itself.
//
//   3. THE SEQUENCE IS THE TEAR DETECTOR. The buffer is the core's and the next
//      verb reopens it at byte 0; a host that copies at the wrong moment must
//      be able to tell. HOME redraws the same picture every tick, so the
//      segment's ops are IDENTICAL across two frames while the sequence byte
//      moves — the two facts together are the proof: it is the sequence, and
//      only the sequence, that tells a stale copy from a fresh one.
//
//   4. NOTHING, BEFORE THERE IS A SEGMENT: 0 / 0 / -1 on a module that has not
//      been inited, and the sequence answers -1 rather than 0 because 0 is a
//      real first segment.
//
//   5. DETERMINISM (AGENTS.md §2): two fresh instances driven with the same
//      calls hand over the same bytes and the same sequence.
//
// The module under test is `dist/leafos-core.wasm` — the bytes the consumer
// pins and the host actually instantiates — not a fresh build: a door that
// exists only in a build nobody ships is not a door. The fresh-vs-committed
// byte-drift row in tests/leafos-wasm-parity.test.mjs is what keeps those bytes
// honest against the source, and this file must not duplicate it.
import assert from 'node:assert/strict';
import test from 'node:test';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = fileURLToPath(new URL('..', import.meta.url));
const wasmBytes = readFileSync(join(root, 'dist', 'leafos-core.wasm'));
const wasmModule = new WebAssembly.Module(wasmBytes);

// Instantiate a fresh module. Nothing is imported: the core is freestanding and
// every input reaches it through an export.
function instance() {
	return new WebAssembly.Instance(wasmModule, {}).exports;
}

// ── The wire, spelled from the pin ────────────────────────────────────────
// gyrfalcon/ops/generated/ops_wire.h: the 6-byte KDP v2 header, the frame_seq
// byte inside it, and the fixed payload length of every opcode the sketch verbs
// can emit (the twelve the wrapper in src/sketch.c can append, plus END_FRAME).
// A decoder reads this table; it never guesses a length at a call site.
const HEADER_BYTES = 6;
const HEADER_FRAME_SEQ = 1;
const WIRE_VERSION = 2;
const END_FRAME = 0x00;
const PAYLOAD = {
	0x00: 2, // end_frame        + u16 CRC
	0x02: 10, // fill_rect
	0x04: 8, // circle
	0x05: 11, // line             (the one colour-bearing legacy op)
	0x47: 2, // fill             u16 565
	0x48: 0, // no_fill
	0x49: 3, // stroke           u16 565 + u8 weight
	0x4a: 0, // no_stroke
	0x4b: 6, // ring
	0x4c: 10, // arc
	0x4d: 8, // ellipse
	0x4e: 1, // polygon          + LEN8 count * 4 (x, y i16 per vertex)
	0x4f: 4, // curve
	0x50: 1, // pen_alpha
	0x51: 8, // pen_rect
	0x52: 6, // pen_disc
	0x53: 4 // pen_rgb888
};

// A payload longer than its fixed part is a blob; polygon is the wire's only
// LEN8 op in this vocabulary and its unit is one (x, y) i16 pair.
const blobBytes = (op, payload) => (op === 0x4e ? payload[0] * 4 : 0);

function decode(segment, len) {
	const ops = [];
	let i = HEADER_BYTES;
	while (i < len) {
		const op = segment[i];
		const fixed = PAYLOAD[op];
		if (fixed === undefined) {
			throw new Error(
				`opcode 0x${op.toString(16).padStart(2, '0')} at byte ${i}: the sketch verbs cannot emit this, so the door is not handing over a sketch segment`
			);
		}
		const body = segment.subarray(i + 1, i + 1 + fixed);
		ops.push({ op, body, text: `0x${op.toString(16).padStart(2, '0')} ${toHex(body)}` });
		i += 1 + fixed + blobBytes(op, body);
		if (op === END_FRAME) break;
	}
	return { ops, consumed: i };
}

const toHex = (bytes) => [...bytes].map((b) => b.toString(16).padStart(2, '0')).join(' ');

// CRC-16/CCITT-FALSE — the pin's frame checksum (gyrfalcon_ops.h gfx_crc16):
// init 0xFFFF, polynomial 0x1021, no reflection, MSB first. Written out here so
// the CRC check is this file's own arithmetic rather than a re-export check.
function crc16(bytes) {
	let crc = 0xffff;
	for (const byte of bytes) {
		crc ^= byte << 8;
		for (let bit = 0; bit < 8; bit++) {
			crc = crc & 0x8000 ? ((crc << 1) ^ 0x1021) & 0xffff : (crc << 1) & 0xffff;
		}
	}
	return crc;
}

// Read the door: the offset, the length and the sequence in one go, then copy
// the bytes out. A host must read the sequence on BOTH sides of the copy; claim
// 3 is what says so.
function readSegment(exports) {
	const ptr = exports.lk_wasm_sketch();
	const len = exports.lk_wasm_sketch_len();
	const seq = exports.lk_wasm_sketch_seq();
	const bytes = ptr === 0 || len === 0 ? null : Uint8Array.from(new Uint8Array(exports.memory.buffer, ptr, len));
	return { ptr, len, seq, bytes };
}

test('the module exports the three sketch entries, and they answer nothing before init', () => {
	const exports = instance();
	for (const name of ['lk_wasm_sketch', 'lk_wasm_sketch_len', 'lk_wasm_sketch_seq']) {
		assert.equal(typeof exports[name], 'function', `${name} is not exported by dist/leafos-core.wasm`);
	}
	// No core has been carved yet: the same "nothing" the pixel readers answer.
	const before = readSegment(exports);
	assert.equal(before.ptr, 0, 'an uninited module has no segment to point at');
	assert.equal(before.len, 0, 'an uninited module has no segment length');
	assert.equal(before.seq, -1, 'an uninited module answers -1, because 0 is a real first segment');
});

test('a HOME frame decodes, through the export, to the ops the verbs emitted', () => {
	const exports = instance();
	assert.equal(exports.lk_wasm_init(), 1, 'lk_wasm_init must carve the arena');
	exports.lk_wasm_tick();

	const { ptr, len, seq, bytes } = readSegment(exports);
	assert.ok(ptr > 0, 'a ticked HOME frame must have a closed segment to point at');
	assert.ok(len > 0, 'a ticked HOME frame must have a segment length');
	assert.ok(bytes, 'the pointer and the length must describe the same buffer');
	assert.ok(seq >= 0, 'a closed segment must carry a sequence number');

	// The header is the wire's, and the sequence the export reports is the one
	// IN the segment — not a number the bridge kept beside it.
	assert.equal(bytes[0], WIRE_VERSION, 'KDP v2 header: version');
	assert.equal(bytes[HEADER_FRAME_SEQ], seq, 'lk_wasm_sketch_seq must be the segment own frame_seq byte');
	assert.equal(bytes[2], 0, 'KDP v2 header: chunk 0');
	assert.equal(bytes[3], 1, 'KDP v2 header: of 1');
	assert.equal(bytes[4], 0, 'KDP v2 header: flags');
	assert.equal(bytes[5], 0, 'KDP v2 header: reserved');

	const { ops, consumed } = decode(bytes, len);
	assert.equal(consumed, len, 'the decoded ops must consume the length EXACTLY — a trailing byte is a framing bug');

	// The band's two verb groups, in the order src/screens/layout.c draws them:
	//   lk_fill(selection, 255)      -> fill (0x47) + pen_rgb888 (0x53, FILL) + pen_alpha (0x50)
	//   lk_box(98, 139, 5, 5)        -> pen_rect (0x51)   [the play-state pip: CX-22, CY+19, 5x5]
	//   lk_stroke(selection, 2)      -> stroke (0x49) + pen_rgb888 (0x53, STROKE) + pen_alpha (0x50)
	//   lk_arc(120, 120, 117, ...)   -> arc (0x4c)
	// then END_FRAME (0x00) with its u16 CRC. The values are the ones the verbs
	// were handed; the ink 0x547f is the wire's 565 word for the 80/140/255
	// triple op 0x53 then restores.
	assert.deepEqual(
		ops.map((o) => o.text),
		[
			'0x47 7f 54',
			'0x53 00 50 8c ff',
			'0x50 ff',
			'0x51 62 00 8b 00 05 00 05 00',
			'0x49 7f 54 02',
			'0x53 01 50 8c ff',
			'0x50 ff',
			'0x4c 78 00 78 00 75 00 00 c0 80 40',
			'0x00 71 5d'
		],
		'the exported segment must decode to the ops lk_fill + lk_box + lk_stroke + lk_arc emitted'
	);

	// The frame is coherent, not a byte window: END_FRAME is last and its CRC is
	// the checksum of everything between the header and that opcode byte.
	const endFrameAt = len - 3; // opcode + u16 CRC are the last three bytes
	assert.equal(ops.at(-1).op, END_FRAME, 'the last op of a closed segment is END_FRAME');
	assert.equal(bytes[endFrameAt], END_FRAME, 'END_FRAME must be the last three bytes of the segment');
	assert.equal(
		bytes[endFrameAt + 1] | (bytes[endFrameAt + 2] << 8),
		crc16(bytes.subarray(HEADER_BYTES, endFrameAt)),
		'the CRC in the exported segment must be the CRC of the exported body'
	);
});

test('the sequence moves when the buffer does — across two frames, and around a copy', () => {
	const exports = instance();
	assert.equal(exports.lk_wasm_init(), 1);
	const seqAfterInit = exports.lk_wasm_sketch_seq();
	exports.lk_wasm_tick();

	const first = readSegment(exports);
	// The pair a host takes around its copy: equal means the copy is whole.
	const seqAroundCopy = exports.lk_wasm_sketch_seq();
	assert.equal(seqAroundCopy, first.seq, 'no verb ran during the copy, so the sequence must not have moved');

	exports.lk_wasm_tick();
	const second = readSegment(exports);

	// THE BUFFER IS THE CORE'S: one per core, so its address does not move.
	assert.equal(second.ptr, first.ptr, 'the segment buffer is arena-carved once, so the pointer is stable');
	assert.ok(second.seq !== first.seq, 'the next frame reopens the segment, so the sequence must advance');

	// HOW FAR IT MOVES is the core's business and it is a pure function of the
	// calls: one HOME frame closes the same number of segments every time (the
	// band, the ring, the medallion and the scrim — four, counted here rather
	// than typed in, so a picture that closes a different number is measured
	// rather than asserted from memory). Both frames must agree on the step.
	const step = (from, to) => (to - from + 256) % 256;
	const firstStep = step(seqAfterInit, first.seq);
	const secondStep = step(first.seq, second.seq);
	assert.ok(firstStep > 0, 'a frame that draws closes at least one segment');
	assert.equal(secondStep, firstStep, 'two HOME frames close the same number of segments');

	// HOME redraws the same picture: the ops are identical, and the ONLY byte
	// that differs is the sequence. That is the tear detector doing its job —
	// without it a stale copy of an identical frame is indistinguishable.
	assert.deepEqual(
		decode(second.bytes, second.len).ops.map((o) => o.text),
		decode(first.bytes, first.len).ops.map((o) => o.text),
		'two HOME frames are the same ops (the picture is redrawn, not changed)'
	);
	assert.deepEqual(
		[...first.bytes].map((b, i) => (b === second.bytes[i] ? -1 : i)).filter((i) => i >= 0),
		[HEADER_FRAME_SEQ],
		'the sequence byte is the only byte that moved — the sequence is what tells a host its copy went stale'
	);
});

test('the same calls give the same segment twice: the door is not state of its own', () => {
	const drive = () => {
		const exports = instance();
		assert.equal(exports.lk_wasm_init(), 1);
		exports.lk_wasm_tick();
		exports.lk_wasm_tick();
		return readSegment(exports);
	};
	const a = drive();
	const b = drive();
	assert.equal(b.ptr, a.ptr, 'two fresh instances carve the same arena, so the same offset');
	assert.equal(b.seq, a.seq, 'the sequence is the core own counter, so the same calls reach the same number');
	assert.deepEqual([...b.bytes], [...a.bytes], 'the same call sequence must hand over the same bytes');
});
