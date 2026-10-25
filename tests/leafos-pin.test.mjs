// leafos pin-integrity gate.
//
// The hole this closes: `dist/leafos-core.pin.json` is the whole cross-repo
// contract — the website keeps the artefact and the manifest and checks the
// two against each other, and never builds this repo. Nothing checked that
// they still agreed. The v0.2.0 manifest named sha256 a2d50568… / 30674 bytes
// while `dist/leafos-core.wasm` on disk was a different build; every test that
// loads the module passed (it loads whatever is committed), so the drift was
// invisible here and would have surfaced as a rejected pin on the consumer
// side. A manifest that describes bytes it does not ship is worse than a
// missing manifest: it looks verified.
//
// Needs only node — no C toolchain, no network. Runs in both CI lanes.
import assert from 'node:assert/strict';
import test from 'node:test';
import { readFileSync } from 'node:fs';
import { createHash } from 'node:crypto';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = fileURLToPath(new URL('..', import.meta.url));
const wasmPath = join(root, 'dist', 'leafos-core.wasm');
const pinPath = join(root, 'dist', 'leafos-core.pin.json');

const bytes = readFileSync(wasmPath);
const pin = JSON.parse(readFileSync(pinPath, 'utf8'));
const sha256 = createHash('sha256').update(bytes).digest('hex');

test('the shipped artefact is the artefact the manifest names', () => {
	assert.equal(pin.wasmBytes, bytes.length,
		`pin names ${pin.wasmBytes} bytes, dist/leafos-core.wasm is ${bytes.length}`);
	assert.equal(pin.wasmSha256, sha256,
		`pin names ${pin.wasmSha256}, dist/leafos-core.wasm hashes to ${sha256}`);
});

test('the manifest names a tag, a source commit and a toolchain', () => {
	assert.match(pin.tag, /^v\d+\.\d+\.\d+$/, `tag looks wrong: ${pin.tag}`);
	assert.match(pin.sourceCommit, /^[0-9a-f]{40}$/,
		`sourceCommit is not a full sha: ${pin.sourceCommit}`);
	// The pin's own commit is necessarily one behind the commit it names (a
	// pin cannot name itself), so this asserts a shape, not an equality.
	assert.match(pin.toolchain, /^emscripten \S+ wasm32-clang$/,
		`toolchain is not the pinned form: ${pin.toolchain}`);
});

test('every export the manifest promises exists on the shipped module', () => {
	const actual = WebAssembly.Module.exports(new WebAssembly.Module(bytes))
		.map((e) => e.name)
		.sort();

	assert.deepEqual(pin.exports, actual,
		'pin.exports and the module export list disagree');
	// A parser that found nothing must never read as a pass.
	assert.ok(actual.length >= 20, `only ${actual.length} exports found`);
});

test('the goldens block is a full set of real hashes', () => {
	const names = Object.keys(pin.goldens ?? {});
	assert.ok(names.length >= 5, `only ${names.length} golden scenes named`);
	for (const [name, hash] of Object.entries(pin.goldens)) {
		assert.match(hash, /^0x[0-9a-f]{16}$/, `golden ${name} is not a hash: ${hash}`);
	}
});

test('the host contract still describes the effect the module drives', () => {
	// This block is what the consumer reads instead of hand-copying a bit
	// layout: parameter formats, the preset ids the device answers to, and the
	// LOD table. Changing it deliberately means changing this assertion too.
	const host = pin.host;
	assert.ok(host, 'the pin carries no host contract');
	assert.equal(host.effect, 'cd-effect');
	assert.equal(host.params.length, 8);
	assert.deepEqual(host.presets.map((p) => p.id), [0, 1, 2, 3]);
	for (const p of host.presets) {
		assert.equal(typeof p.step_bam, 'number', `preset ${p.name} has no step_bam`);
	}
	assert.ok(host.lod.length >= 4, 'the LOD table lost a level');
});
