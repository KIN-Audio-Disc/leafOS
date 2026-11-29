// parse-page-ring.mjs — read a typed RING declaration without an AS compiler.
// The shape is deliberately small: one object literal per named sector, with
// an integer clock angle and a target page name (or "pop"). Generators and
// gates share this reader so they cannot disagree about what a page declared.
import assert from 'node:assert/strict';

export function parsePageRing(source, label) {
  const match = /export const RING:\s*RingSector\[\]\s*=\s*\[([\s\S]*?)\n\];/.exec(source);
  assert.ok(match, `${label}: no typed RingSector[] declaration`);
  const rows = [...match[1].matchAll(
    /\{\s*name:\s*"([^"]+)",\s*angle:\s*(\d+),\s*target:\s*"([^"]+)"\s*\}/g)]
    .map((m) => ({ name: m[1], angle: Number(m[2]), target: m[3] }));
  assert.ok(rows.length > 0, `${label}: RING has no sector rows`);
  const rowPattern = /\{\s*name:\s*"([^"]+)",\s*angle:\s*(\d+),\s*target:\s*"([^"]+)"\s*\}/g;
  const remainder = match[1].replace(rowPattern, '').replace(/[\s,]/g, '');
  assert.equal(remainder, '', `${label}: RING has a row the parser did not read`);
  return {
    names: rows.map((r) => r.name),
    angles: rows.map((r) => r.angle),
    targets: rows.map((r) => r.target)
  };
}
