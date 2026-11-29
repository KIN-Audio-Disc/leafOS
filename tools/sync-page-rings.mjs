#!/usr/bin/env node
// sync-page-rings.mjs — carry each AS page's ring declaration into Kestrel.
//
// Usage: node tools/sync-page-rings.mjs [--check]
//        LEAFOS_KIN_ENGINES_DIR=/path/to/kin-engines node tools/sync-page-rings.mjs
//
// The page files are the source of truth for their own clock angles and link
// targets. This tool only COPIES that declaration into kin-engines as a
// checked-in generated input; it is not a leafos build step and kin-engines
// never reads leafos. Commit the result in kin-engines first, then move the
// leafos submodule pin to that commit.
import assert from 'node:assert/strict';
import { readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = fileURLToPath(new URL('..', import.meta.url));
const kin = process.env.LEAFOS_KIN_ENGINES_DIR ||
            join(root, 'third_party', 'kin-engines');
const pagesSource = join(kin, 'kestrel', 'views', 'generated', 'pages.generated.ts');
const tableSource = join(kin, 'kestrel', 'views', 'views.json');
const out = join(kin, 'kestrel', 'views', 'page-rings.generated.json');
const check = process.argv.includes('--check');

const generated = readFileSync(pagesSource, 'utf8');
const views = JSON.parse(readFileSync(tableSource, 'utf8'));
const sectorNames = views.sectors.map((s) => s.name);
assert.ok(sectorNames.includes('back'), 'sync: Kestrel has no back sector');
const pages = [...generated.matchAll(
  /\{\s*id:\s*(\d+),\s*screen:\s*"([^"]+)",\s*module:\s*"([^"]+)"\s*\}/g)]
  .map((m) => ({ id: Number(m[1]), screen: m[2], module: m[3] }));
assert.ok(pages.length > 0, 'sync: no pages in the Kestrel table');
pages.forEach((p, i) => assert.equal(p.id, i, `sync: page ${p.module} has non-dense id ${p.id}`));
const screenNames = pages.map((p) => p.screen);
const fileFor = (module) => module === 'play' ? 'playing' : module;

const screens = pages.map((p, id) => {
  const file = join(root, 'as', 'pages', `${fileFor(p.module)}.ts`);
  const source = readFileSync(file, 'utf8');
  const match = /export const RING = '([^']+)';/.exec(source);
  assert.ok(match, `sync: ${file} has no RING declaration`);
  const ring = JSON.parse(match[1]);
  assert.deepEqual(Object.keys(ring).sort(), ['angles', 'targets'],
    `sync: ${file} RING must carry exactly angles and targets`);
  const angles = ring.angles, targets = ring.targets;
  assert.ok(Array.isArray(angles) && Array.isArray(targets) &&
            angles.length === targets.length && angles.length === sectorNames.length,
    `sync: ${file} needs ${sectorNames.length} angle/target pairs`);
  const seen = new Set();
  angles.forEach((angle, i) => {
    assert.ok(Number.isInteger(angle) && angle >= 0 && angle < 65536,
      `sync: ${file} angle ${angle} is not BAM16`);
    assert.ok(!seen.has(angle), `sync: ${file} repeats angle ${angle}`);
    seen.add(angle);
    assert.ok(targets[i] === 'pop' || screenNames.includes(targets[i]),
      `sync: ${file} targets undefined screen ${targets[i]}`);
  });
  assert.equal(targets[sectorNames.indexOf('back')], 'pop',
    `sync: ${file} back sector must link to pop`);
  return {
    name: p.screen,
    sectors: sectorNames.map((name, i) => ({ name, angle: angles[i], target: targets[i] }))
  };
});

const content = JSON.stringify({
  meta: {
    generated_by: 'leafos/tools/sync-page-rings.mjs',
    source: 'leafos/as/pages/<module>.ts RING declarations',
    note: 'GENERATED from page-owned ring declarations — do not edit by hand. The page files own angles and targets; genviews.py owns the C/AS artefacts derived from this input.'
  },
  screens
}, null, 2) + '\n';

if (check) {
  const current = readFileSync(out, 'utf8');
  if (current !== content) {
    process.stderr.write(`sync-page-rings --check: ${out} is stale; regenerate it\n`);
    process.exit(1);
  }
} else {
  writeFileSync(out, content);
}
process.stdout.write(
  `sync-page-rings: ${screens.length} page(s) from as/pages -> ${out}${check ? ' (match)' : ' (written)'}\n`);
