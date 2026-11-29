// parse-page-ring.mjs — read a typed RING declaration without an AS compiler.
// Pages speak degrees; Kestrel speaks BAM16 clock units. This reader is shared
// by the sync tool, the registry generator and the gates so they cannot
// disagree about what a page declared.
import assert from 'node:assert/strict';

const GESTURES = ['tap', 'hold', 'motion'];
const ROW = /\{\s*id:\s*"([^"]+)",\s*degrees:\s*(\d+)(?:,\s*target:\s*"([^"]*)")?(?:,\s*gestures:\s*\[([^\]]*)\])?\s*\}/g;

export function degreesToBam(degrees) {
  assert.ok(Number.isInteger(degrees) && degrees >= 0 && degrees < 360,
    `ring angle ${degrees} is not a degree in 0..359`);
  return Math.round(degrees * 65536 / 360) & 0xffff;
}

export function parsePageRing(source, label) {
  const match = /export const RING:\s*RingSector\[\]\s*=\s*\[([\s\S]*?)\n\];/.exec(source);
  assert.ok(match, `${label}: no typed RingSector[] declaration`);
  const rows = [...match[1].matchAll(ROW)]
    .map((m) => ({
      id: m[1],
      degrees: Number(m[2]),
      target: m[3] ?? '',
      gestures: m[4] === undefined ? ['tap']
        : m[4].split(',').map((g) => g.trim().replace(/^"|"$/g, '')).filter(Boolean)
    }));
  assert.ok(rows.length > 0, `${label}: RING has no sector rows`);
  const remainder = match[1].replace(ROW, '').replace(/[\s,]/g, '');
  assert.equal(remainder, '', `${label}: RING has a row the parser did not read`);
  const ids = rows.map((r) => r.id);
  assert.equal(new Set(ids).size, ids.length, `${label}: repeated sector id`);
  const angles = new Set();
  for (const r of rows) {
    assert.ok(Number.isInteger(r.degrees) && r.degrees >= 0 && r.degrees < 360,
      `${label}: sector ${r.id} angle ${r.degrees} is not a degree in 0..359`);
    assert.ok(!angles.has(r.degrees), `${label}: repeated sector angle ${r.degrees}`);
    angles.add(r.degrees);
    assert.ok(r.gestures.length > 0, `${label}: sector ${r.id} declares no gestures`);
    for (const gesture of r.gestures) {
      assert.ok(GESTURES.includes(gesture),
        `${label}: sector ${r.id} names unknown gesture ${gesture}`);
    }
    assert.equal(new Set(r.gestures).size, r.gestures.length,
      `${label}: sector ${r.id} repeats a gesture`);
  }
  return {
    ids: ids,
    degrees: rows.map((r) => r.degrees),
    angles: rows.map((r) => degreesToBam(r.degrees)),
    targets: rows.map((r) => r.target),
    gestures: rows.map((r) => r.gestures)
  };
}
