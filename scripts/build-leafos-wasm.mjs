// build-leafos-wasm.mjs — the pinned S3 wasm build (LEAFOS S3).
//
// Pins the compiler + flags and emits apps/store/static/leafos-core.wasm
// plus a size report. The compiler MUST be the emscripten-bundled clang 24
// (Target: wasm32); Apple clang 17 cannot target wasm32 — proven in
// docs/archive/evidence-2026-10-09/leafos-s3-smoke.log. The toolchain file
// keeps raw `clang` as its default, so this script passes the override
// explicitly (see packages/gyrfalcon/cmake/wasm32-toolchain.cmake).
//
// Usage: node scripts/build-leafos-wasm.mjs [--clang <path>] [--out <dir>]
// Emits <out>/leafos-core.wasm and prints its sha256 — the value the
// consumer pins (the website keeps the artefact and checks this hash).
// Env: LEAFOS_WASM_CLANG overrides the pinned compiler path.
import { execFileSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { existsSync, mkdirSync, readFileSync, statSync, writeFileSync } from 'node:fs';
import { mkdtempSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = fileURLToPath(new URL('..', import.meta.url));
// In THIS repo the core is the root and the renderer is a PINNED checkout
// (third_party/kin-engines) — the website builds nothing, it pins what this
// repo publishes.
const leafosDir = root;
const kinEnginesDir = join(root, 'third_party', 'kin-engines');
const toolchain = join(kinEnginesDir, 'gyrfalcon', 'cmake', 'wasm32-toolchain.cmake');

const PINNED_CLANG = '/opt/homebrew/bin/wasm32-clang';

function arg(name) {
	const i = process.argv.indexOf(name);
	return i !== -1 ? process.argv[i + 1] : undefined;
}

const clang = resolve(arg('--clang') ?? process.env.LEAFOS_WASM_CLANG ?? PINNED_CLANG);
const outDir = resolve(arg('--out') ?? join(root, 'dist'));

function sh(cmd, args, opts = {}) {
	execFileSync(cmd, args, { stdio: 'inherit', ...opts });
}

function captured(cmd, args) {
	return execFileSync(cmd, args, { encoding: 'utf8' });
}

// 1. Pin the compiler: it must exist and PROVE it can target wasm32.
//
// A `Target: wasm32` version-string check was a bad proxy: it only matches a
// compiler whose DEFAULT target is wasm32 (the emscripten-bundled clang). A
// multi-target clang — Ubuntu's, for instance — reports its host default
// (`Target: x86_64-pc-linux-gnu`) and still compiles wasm32 correctly via
// `--target=wasm32`. So probe the capability rather than reading it off the
// banner: compile one trivial translation unit for wasm32 and check the exit
// status. Apple clang 17 fails this probe with `unable to create target`,
// which is the rejection this check exists for (see
// docs/archive/evidence-2026-10-09/leafos-s3-smoke.log).
if (!existsSync(clang)) {
	console.error(`build-leafos-wasm: compiler not found: ${clang}`);
	console.error(`  A clang with the wasm32 target is required: emscripten's`);
	console.error(`  wasm32-clang locally, or any multi-target clang + lld (wasm-ld).`);
	console.error(`  Apple clang cannot target wasm32 (see docs/archive/evidence-2026-10-09/leafos-s3-smoke.log).`);
	process.exit(1);
}
let version = '';
try {
	version = captured(clang, ['--version']);
} catch {
	console.error(`build-leafos-wasm: cannot run compiler: ${clang}`);
	process.exit(1);
}
const probeDir = mkdtempSync(join(tmpdir(), 'leafos-wasm-probe-'));
const probeSrc = join(probeDir, 'probe.c');
writeFileSync(probeSrc, 'int lk_probe(void) { return 1; }\n');
try {
	captured(clang, [
		'--target=wasm32',
		'-nostdlib',
		'-ffreestanding',
		'-c',
		probeSrc,
		'-o',
		join(probeDir, 'probe.o')
	]);
} catch {
	console.error(`build-leafos-wasm: refusing compiler that cannot target wasm32: ${clang}`);
	console.error(version.split('\n').slice(0, 3).join('\n') || '(no version banner)');
	process.exit(1);
}
console.log(`build-leafos-wasm: compiler ${clang} (${version.split('\n')[0].trim()})`);

// 2. Configure the leafos root under the committed toolchain (flags stay
// in the toolchain file: -nostdlib -ffreestanding -fno-builtin
// -fvisibility=hidden -mbulk-memory, STATIC_LIBRARY try-compile).
const buildDir = mkdtempSync(join(tmpdir(), 'leafos-wasm-'));
console.log(`build-leafos-wasm: build dir ${buildDir}`);
sh('cmake', [
	'-S',
	leafosDir,
	'-B',
	buildDir,
	`-DCMAKE_TOOLCHAIN_FILE=${toolchain}`,
	'-DLEAFOS_CORE_WASM=ON',
	'-DLEAFOS_GFX_WASM=ON',
	`-DCMAKE_C_COMPILER=${clang}`,
	`-DLEAFOS_WASM_OUT=${outDir}`,
	'-DCMAKE_BUILD_TYPE=Release'
]);

// 3. Build the module target (the driver invokes wasm-ld --no-entry with
// the minimal export list from packages/leafos/CMakeLists.txt).
sh('cmake', ['--build', buildDir, '--target', 'leafos-core-wasm', '-j']);

// 4. Size report.
mkdirSync(outDir, { recursive: true });
const wasmPath = join(outDir, 'leafos-core.wasm');
if (!existsSync(wasmPath)) {
	console.error(`build-leafos-wasm: module missing after build: ${wasmPath}`);
	process.exit(1);
}
const bytes = statSync(wasmPath).size;
const sha256 = createHash('sha256').update(readFileSync(wasmPath)).digest('hex');
const kib = (bytes / 1024).toFixed(1);
const pages = Math.ceil(bytes / 65536);
const FRAME = 57600;
console.log('build-leafos-wasm: size report');
console.log(`  module   ${wasmPath}`);
console.log(`  bytes    ${bytes} (${kib} KiB, ${pages} wasm page(s))`);
console.log(`  frame    ${FRAME} B RGB222 — module is ${(bytes / FRAME).toFixed(2)}x one frame`);
console.log(`  sha256   ${sha256}`);
console.log('build-leafos-wasm: OK');
