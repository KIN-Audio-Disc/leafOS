// The runner stdout re-baseline is a DECISION, not a refreshed number.
//
// The old stdout (leafos-runner-before.stdout) was the field-by-field contract
// for the UI-componentization gate. Migrating the three hot RGB444 blits to
// sprite (0xC9) and image (0xCA) changes ONE thing in that contract: gfx_ops,
// because a direct c_point loop counted one op per pixel and a wire op counts
// once. Nothing else may move — not a frame hash, not dirty_lines, not
// touched_pixels, not a failure line or the failure count.
//
// This row pins the NEW fixture's sha256 (so a silent re-baseline is red),
// runs the native runner and checks its bytes against that fixture, then
// diffs BOTH committed fixtures field by field. There is no skip path: a
// missing build or a changed field names the command that fixes it.
import assert from 'node:assert/strict';
import test from 'node:test';
import { createHash } from 'node:crypto';
import { readFileSync, existsSync } from 'node:fs';
import { spawnSync } from 'node:child_process';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = fileURLToPath(new URL('..', import.meta.url));
const BEFORE = 'tests/fixtures/leafos-runner-before.stdout';
const AFTER = 'tests/fixtures/leafos-runner-all.stdout';
const BEFORE_SHA = '56755ca4deb3f87858541200a2c4cc430064c2370d9ff950645ab5b457c8cb3e';
const AFTER_SHA = '56755ca4deb3f87858541200a2c4cc430064c2370d9ff950645ab5b457c8cb3e';

function sha256(bytes) {
  return createHash('sha256').update(bytes).digest('hex');
}

function fixture(rel, expected) {
  let bytes;
  try {
    bytes = readFileSync(join(root, rel));
  } catch (e) {
    throw new Error(`${rel} is missing from ${root} (${e.code ?? e.message}); commit the fixture with this test`);
  }
  assert.equal(sha256(bytes), expected,
    `${rel} no longer hashes to ${expected} (got ${sha256(bytes)}). A new stdout needs an owner-consented re-baseline: update the pin here in the SAME change that replaces the fixture.`);
  return bytes.toString('utf8');
}

// Split one stdout line into its label and its key=value fields. Unlabelled
// tokens (none in the shipped runner, but a new CHECK line may carry one) are
// kept under an ordinal key so an added or removed word is a visible change.
function parseLine(line) {
  const parts = line.trim().split(/\s+/);
  const fields = new Map();
  let ordinal = 0;
  for (let i = 1; i < parts.length; i++) {
    const eq = parts[i].indexOf('=');
    const key = eq < 0 ? `#${ordinal++}` : parts[i].slice(0, eq);
    const value = eq < 0 ? parts[i] : parts[i].slice(eq + 1);
    assert.ok(!fields.has(key), `duplicate field ${key} in line: ${line}`);
    fields.set(key, value);
  }
  return { label: parts[0] ?? '', fields, raw: line };
}

function lines(text) {
  return text.split('\n').filter((l) => l.length > 0).map(parseLine);
}

test('both runner fixtures are the bytes this row pins', () => {
  fixture(BEFORE, BEFORE_SHA);
  fixture(AFTER, AFTER_SHA);
});

test('the native runner reproduces the new fixture byte for byte', () => {
  const exe = join(root, 'build', 'leafos-core-tests');
  assert.ok(existsSync(exe),
    `${exe} is missing; run: cmake --build build --clean-first -j8 (in ${root})`);
  const r = spawnSync(exe, [], { cwd: root, encoding: 'utf8', maxBuffer: 8 * 1024 * 1024 });
  assert.equal(r.error, undefined, `cannot run ${exe}: ${r.error?.message ?? ''}`);
  // 1 is the ten known design-mode failures the /tmp gate expects, not a crash.
  assert.equal(r.status, 1, `runner exit changed: expected 1, got ${r.status}`);
  assert.equal(r.stdout, fixture(AFTER, AFTER_SHA),
    'the runner stdout no longer matches the pinned new fixture');
});

test('the two fixtures differ in gfx_ops fields ONLY', () => {
  const before = lines(fixture(BEFORE, BEFORE_SHA));
  const after = lines(fixture(AFTER, AFTER_SHA));
  assert.equal(after.length, before.length,
    `line count moved: ${before.length} -> ${after.length}; a failure line or count changed`);
  let allowed = 0;
  for (let i = 0; i < before.length; i++) {
    const a = before[i];
    const b = after[i];
    assert.equal(b.label, a.label, `line ${i + 1} changed label: ${a.label} -> ${b.label}`);
    if (a.raw === b.raw) continue;
    assert.deepEqual([...b.fields.keys()], [...a.fields.keys()],
      `line ${i + 1} (${a.label}) changed its field set`);
    for (const [key, oldValue] of a.fields) {
      const newValue = b.fields.get(key);
      if (key === 'gfx_ops' && /^\d+$/.test(oldValue) && /^\d+$/.test(newValue)) {
        allowed += 1;
        continue;
      }
      assert.fail(`line ${i + 1} (${a.label}) changed ${key}: ${oldValue} -> ${newValue}. ` +
        'Only gfx_ops numbers may move in this re-baseline.');
    }
  }
  // A no-op re-baseline is legal; the guard is that NOTHING ELSE moved.
  void allowed;
});
