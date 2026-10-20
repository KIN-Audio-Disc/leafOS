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
import { fileURLToPath } from 'node:url';
import { join } from 'node:path';

const root = fileURLToPath(new URL('..', import.meta.url));
const srcDir = root;
const buildDir = join(root, 'build');
const runnerBin = join(buildDir, 'leafos-core-tests');

const isCI = Boolean(process.env.CI);
// Panel transfer geometry — mirrors the V1 colour path
// (third_party/kin-engines/gyrfalcon/include/leafos_gfx_color.h): 240x240 RGB222,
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
