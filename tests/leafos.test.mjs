// leafos determinism gate (visual goldens suspended).
//
// Builds the leafos repo root (this repo IS the core) with cmake + clang
// and runs the native runner twice: UI layers are stubbed for the UX
// redesign (every frame is the backdrop wash), so there are no committed
// hashes to compare anymore. What this gate proves instead: the runner
// emits all 14 scenes (10 core + 4 polar), two consecutive runs are
// byte-identical (D5), the transfer identity holds per scene, and the
// runner reports OK with no CHECK FAILED lines. Visual goldens return with
// the hand-programmed UI.
//
// Local vs CI (LEAFOS §8 F16 — the "claimed but never runs" bug class):
//   * toolchain missing + CI=true  => FAIL (Actions always sets CI=true, so the
//     C gate can never silently skip in CI);
//   * toolchain missing + local    => skip with an explanatory message.
import assert from 'node:assert/strict';
import test from 'node:test';
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { join } from 'node:path';

const root = fileURLToPath(new URL('..', import.meta.url));
const srcDir = root;
const buildDir = join(root, 'build');
const runnerBin = join(buildDir, 'leafos-core-tests');
// The published module: dist/leafos-core.wasm, the bytes the consumer pins.
const wasmArtifact = join(root, 'dist', 'leafos-core.wasm');

const isCI = Boolean(process.env.CI);
// Panel transfer geometry — mirrors the V1 colour path
// (third_party/kin-engines/gyrfalcon/include/gyrfalcon_color.h): 240x240 RGB222,
// stride 240 B/line, full frame 57600 B. The native runner self-checks
// `panel_bytes == dirty_lines * stride` per scene (non-zero exit +
// `CHECK FAILED` on violation), so the gate below asserts the implied
// transfer size per scene AND that the runner's own check passed cleanly.
const SCENE_STRIDE = 240;
const SCENE_BYTES = SCENE_STRIDE * 240;
// Scene registry contract (tests/scenes_core.c): 10 core
// scenes in order + 4 polar scenes. Names are asserted; hashes are not.
// cd_hover / cd_spin arm op cd_disc (the CD face primitive); the other 8
// leave it parked so their frames stay byte-identical to the stub era.
const CORE_SCENES = [
	'boot',
	'idle_60',
	'rotate_cw',
	'rotate_seam',
	'tap_toggle',
	'to_library',
	'nowplay',
	'save_roundtrip',
	'cd_hover',
	'cd_spin'
];
const POLAR_SCENES = ['polar_enable', 'polar_rotate', 'polar_settle', 'polar_roundtrip'];

// The 14 frames this tree printed BEFORE cover art (P1.2). Twelve are the one
// backdrop hash because the UX layers are still stubbed (only the two CD
// scenes paint) — that IS the current look, and a cover must be purely
// additive: with nothing bound lk_draw performs no canvas operation, so not
// one of these may move. Kept here as well as in tests/test_core.c so the
// regression guard survives a change to either runner.
const UNBOUND_FRAMES = {
	boot: '0x33f026b5ba220c06',
	idle_60: '0x33f026b5ba220c06',
	rotate_cw: '0x33f026b5ba220c06',
	rotate_seam: '0x33f026b5ba220c06',
	tap_toggle: '0x33f026b5ba220c06',
	to_library: '0x33f026b5ba220c06',
	nowplay: '0x33f026b5ba220c06',
	save_roundtrip: '0x33f026b5ba220c06',
	cd_hover: '0xa1594f45da770baa',
	cd_spin: '0x7e112c379f8a7f00',
	polar_enable: '0x33f026b5ba220c06',
	polar_rotate: '0x33f026b5ba220c06',
	polar_settle: '0x33f026b5ba220c06',
	polar_roundtrip: '0x33f026b5ba220c06'
};

function missingTool(name) {
	try {
		execFileSync(name, ['--version'], { stdio: 'ignore' });
		return false;
	} catch {
		return true;
	}
}

const toolchainMissing = missingTool('cmake') || missingTool('clang');

function build() {
	execFileSync(
		'cmake',
		['-S', srcDir, '-B', buildDir, '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON'],
		{ stdio: 'inherit' }
	);
	execFileSync('cmake', ['--build', buildDir, '-j'], { stdio: 'inherit' });
}

function runRunner() {
	return execFileSync(runnerBin, { encoding: 'utf8' });
}

function parseScenes(out, prefix) {
	const scenes = {};
	for (const line of out.split('\n')) {
		const m = line.match(
			new RegExp(`^${prefix} (\\S+) frame=(0x[0-9a-f]+) dirty_lines=(\\d+) gfx_ops=(\\d+) touched_pixels=(\\d+)$`)
		);
		if (!m) continue;
		scenes[m[1]] = {
			frame: m[2],
			dirty_lines: Number(m[3]),
			gfx_ops: Number(m[4]),
			touched_pixels: Number(m[5])
		};
	}
	return scenes;
}

function checkOutput(out) {
	const scenes = parseScenes(out, 'SCENE');
	const polar = parseScenes(out, 'POLAR');
	assert.deepEqual(Object.keys(scenes), CORE_SCENES, 'runner must emit all 10 core scenes in order');
	assert.deepEqual(Object.keys(polar), POLAR_SCENES, 'runner must emit all 4 polar scenes in order');
	for (const [name, entry] of [...Object.entries(scenes), ...Object.entries(polar)]) {
		const panel_bytes = entry.dirty_lines * SCENE_STRIDE;
		assert.ok(
			panel_bytes >= 0 && panel_bytes <= SCENE_BYTES,
			`${name}: panel_bytes ${panel_bytes} must fit [0, ${SCENE_BYTES}]`
		);
		// UNBOUND = UNCHANGED (P1.2): no cover is bound in any committed
		// scene, so each frame must still be the byte-exact frame it was.
		assert.equal(
			entry.frame,
			UNBOUND_FRAMES[name],
			`${name}: an unbound core must draw exactly the committed frame (cover art is additive)`
		);
	}
	assert.match(out, /^OK 10 cscenes$/m, 'runner must report OK for all 10 scenes');
	assert.doesNotMatch(out, /CHECK FAILED|FAILURES/, 'runner self-checks must pass');
	return { scenes, polar };
}

if (toolchainMissing) {
	const reason = 'cmake + clang are required to build the leafos core (this repo root)';
	if (isCI) {
		test('leafos determinism (CI requires the C toolchain)', () => {
			assert.fail(`${reason} — under CI=true this gate must fail, never skip (LEAFOS §8 F16)`);
		});
	} else {
		test(`leafos determinism (skipped: ${reason})`, { skip: reason }, () => {});
	}
} else {
	test('leafos native runner emits all scenes with a clean self-check', () => {
		build();
		checkOutput(runRunner());
	});

	test('leafos runner is deterministic across two consecutive runs (D5)', () => {
		build();
		const first = runRunner();
		const second = runRunner();
		assert.equal(second, first, 'two runs must be byte-identical (LEAFOS §3 D5)');
		checkOutput(first);
	});
}

// ── Wheel (the /kin ring), on the PUBLISHED module ────────────────────────
// The Touch Ring is a 4-fang capacitive ring configured as a 4-element
// self-capacitive slider: the IQS7222A reports an ABSOLUTE position
// (0..Slider Resolution), and the core now owns the unwrap, detent
// quantisation, hysteresis and velocity that the page used to compute in
// TypeScript (nautilus/nt_wheel, linked into the module).
//
// This gate drives the four wheel exports on `dist/leafos-core.wasm` — the
// exact bytes a consumer pins — and asserts the two things that would be
// invisible from the outside if they broke: an UNCONFIGURED wheel is inert
// (period 0 is never divided by), and one full turn of absolute position at
// the datasheet's maximum resolution (255 * 16 = 4080, which is NOT a divisor
// of nt_wheel's 98304-unit turn) comes out as exactly 96 grid steps and 96
// detent clicks, through BOTH entry points.
test('wasm wheel: one absolute turn is 96 grid steps and 96 detent edges', () => {
	const mod = new WebAssembly.Module(readFileSync(wasmArtifact));
	const wasm = new WebAssembly.Instance(mod, {}).exports;
	// LK_EV_WHEEL_POS: the absolute-slider event (leafos_core_events.h). The
	// literal pins the wire value the page encodes.
	const EV_WHEEL_POS = 6;
	const PERIOD = 4080;
	const sweep = Array.from({ length: 17 }, (_, i) => i * 255); // 0 .. 4080

	assert.equal(wasm.lk_wasm_init(), 1, 'wasm init carves the static arena');

	// 1. Unconfigured (the sensor resolution was never supplied) is INERT.
	assert.equal(wasm.lk_wasm_wheel_pos(2000, 1), 0, 'unconfigured wheel emits nothing');
	assert.equal(wasm.lk_wasm_wheel_detents(), 0, 'unconfigured wheel clicks nothing');
	assert.equal(wasm.lk_wasm_wheel_vel(), 0, 'unconfigured wheel has no velocity');

	// 2. Direct path: one sample per call, summing the returned grid steps.
	wasm.lk_wasm_wheel_cfg(PERIOD, 96, 0);
	let direct = 0;
	for (const pos of sweep) direct += wasm.lk_wasm_wheel_pos(pos, 1);
	assert.equal(direct, 96, 'one absolute turn is +96 grid steps (direct path)');
	assert.ok(wasm.lk_wasm_wheel_vel() > 0, 'a moving sweep has positive velocity');
	assert.equal(wasm.lk_wasm_wheel_detents(), 96, 'one absolute turn is 96 detent edges (direct)');
	assert.equal(wasm.lk_wasm_wheel_detents(), 0, 'detent read is read-and-clear');

	// 3. Event path: the same sweep as LK_EV_WHEEL_POS through the queue.
	wasm.lk_wasm_wheel_cfg(PERIOD, 96, 0);
	for (const pos of sweep) {
		wasm.lk_wasm_event(EV_WHEEL_POS, pos, 1, 0);
		wasm.lk_wasm_tick();
	}
	assert.equal(wasm.lk_wasm_wheel_detents(), 96, 'the int16 event path reaches the same 96 clicks');

	// 4. Release: velocity drops to 0 and nothing more is emitted.
	wasm.lk_wasm_event(EV_WHEEL_POS, sweep[sweep.length - 1], 0, 0);
	wasm.lk_wasm_tick();
	assert.equal(wasm.lk_wasm_wheel_vel(), 0, 'release zeroes velocity');
	assert.equal(wasm.lk_wasm_wheel_detents(), 0, 'release emits no click');
});

// ── Cover art (P1.2), on the PUBLISHED module ────────────────────────────
// A 240x240 RGB222 cover is 57600 B and the core arena's headroom is ~13 KiB,
// so the bytes NEVER enter core state: the host writes them into linear memory
// past `__heap_base` and the core blits them in place, row by row. This drives
// the three new exports on `dist/leafos-core.wasm` — the bytes a consumer pins
// — and proves the frame moves, that the pixel bytes are the source bytes, that
// a rejection binds nothing, and that clearing returns the exact unbound frame.
test('wasm cover: caller-owned RGB222 binds, blits in place, and clears', () => {
	const COVER_W = 240;
	const COVER_H = 240;
	const COVER_BYTES = COVER_W * COVER_H;
	const mod = new WebAssembly.Module(readFileSync(wasmArtifact));
	const wasm = new WebAssembly.Instance(mod, {}).exports;
	const hash = () => {
		const lo = BigInt(wasm.lk_wasm_hash_lo() >>> 0);
		const hi = BigInt(wasm.lk_wasm_hash_hi() >>> 0);
		return '0x' + ((hi << 32n) | lo).toString(16).padStart(16, '0');
	};
	assert.equal(wasm.lk_wasm_init(), 1, 'wasm init carves the static arena');

	// The baseline: the library screen (an ART screen) with nothing bound.
	assert.equal(wasm.lk_wasm_screen_req(1), 0, 'library screen requested');
	wasm.lk_wasm_tick();
	const unbound = hash();
	assert.equal(unbound, UNBOUND_FRAMES.idle_60, 'unbound library frame is the committed frame');

	// `lk_wasm_heap_base` names the first byte past core state. Prove the
	// claim BEFORE writing a byte: it must sit at or past the end of the
	// framebuffer (the last arena-carved buffer), never inside one.
	const base = wasm.lk_wasm_heap_base();
	assert.ok(base > 0, 'heap base is a real offset');
	assert.ok(base >= wasm.lk_wasm_frame() + wasm.lk_wasm_frame_len(), 'heap base is past the framebuffer');
	assert.ok(base >= wasm.lk_wasm_work() + wasm.lk_wasm_work_len(), 'heap base is past the work buffer');

	// The cover does not fit the module's initial (page-rounded) tail on this
	// build, so the host grows memory first. Growth never moves `base`, and
	// the module never allocates there itself (no malloc, no RNG).
	const need = base + COVER_BYTES;
	if (need > wasm.memory.buffer.byteLength) {
		wasm.memory.grow(Math.ceil((need - wasm.memory.buffer.byteLength) / 65536));
	}
	assert.ok(base + COVER_BYTES <= wasm.memory.buffer.byteLength, 'caller memory holds the cover');

	// A recognisable pattern, low 6 bits only (bits 7..6 are reserved).
	const mem = new Uint8Array(wasm.memory.buffer);
	for (let y = 0; y < COVER_H; y++) {
		for (let x = 0; x < COVER_W; x++) {
			const r = (x >> 5) & 3;
			const g = (y >> 5) & 3;
			const b = ((x >> 3) ^ (y >> 3)) & 3;
			mem[base + y * COVER_W + x] = (r << 4) | (g << 2) | b;
		}
	}

	// A bound cover appears, and pixel (120,120) carries its source colour:
	// c_image expands each 2-bit channel to an EXACT RGB888 level (channel *
	// 85), which the quantiser snaps, so the packed frame byte is the source
	// byte's low six bits.
	assert.equal(wasm.lk_wasm_cover_bind(base, COVER_W, COVER_H), 0, 'bind accepted');
	wasm.lk_wasm_tick();
	const bound = hash();
	assert.notEqual(bound, unbound, 'a bound cover moves the library frame');
	const fb = new Uint8Array(
		wasm.memory.buffer.slice(wasm.lk_wasm_frame(), wasm.lk_wasm_frame() + wasm.lk_wasm_frame_len())
	);
	assert.equal(
		fb[120 * COVER_W + 120],
		mem[base + 120 * COVER_W + 120] & 0x3f,
		'pixel (120,120) carries its source colour'
	);

	// Rejections bind NOTHING — including ptr == 0, which the core alone would
	// read as "unbind": the bridge must reject it before the core sees it.
	assert.equal(wasm.lk_wasm_cover_bind(0, 240, 240), -1, 'ptr 0 rejected');
	assert.equal(wasm.lk_wasm_cover_bind(base, 239, 240), -1, 'stride < 240 rejected');
	assert.equal(wasm.lk_wasm_cover_bind(base, 240, 1025), -1, 'absurd h rejected');
	assert.equal(wasm.lk_wasm_cover_bind(base, 240, -1), -1, 'negative h rejected');
	wasm.lk_wasm_tick();
	assert.equal(hash(wasm), bound, 'a rejected bind leaves the previous binding intact');

	// Clearing returns the exact unbound frame (the early-out performs no
	// canvas operation at all).
	wasm.lk_wasm_cover_clear();
	wasm.lk_wasm_tick();
	assert.equal(hash(wasm), unbound, 'clear restores the unbound frame');
});
