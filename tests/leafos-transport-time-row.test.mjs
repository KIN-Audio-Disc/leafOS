// The time row's UNKNOWN mark: `m:ss / --:--`, never an invented `0:00`.
//
// This check used to live in the consumer repository (plentynights-store,
// tests/kin-transport.test.mjs) as a regex over a sibling checkout of this
// file — `../FIRMWARE/leafos/src/layers.c` — which passed only on a machine
// that happened to have the source next door and failed the consumer's CI with
// ENOENT. The source belongs here, so the assertion does too.
//
// What this adds over the C gate: tests/test_transport_wire.c `tab-draw` proves
// the BEHAVIOUR (an UNKNOWN total and a known one render differently, and every
// differing pixel stays inside the tab rect, with a synthetic face that carries
// '-' and '/' purely because this row prints them). What no gate asserted is
// that the UNKNOWN branch is the dash mark rather than `0:00` — so replacing the
// dashes with a zeroed clock would have kept every C check green. That is the
// shape this file guards. It reads its own repository, so it can never be
// missing, and it needs no toolchain build.
import assert from 'node:assert/strict';
import test from 'node:test';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { join } from 'node:path';

const root = fileURLToPath(new URL('..', import.meta.url));
const layers = readFileSync(join(root, 'src', 'layers.c'), 'utf8');

/** The body of `lk_playing_text_time` — everything up to the next top-level brace. */
function timeRowBody(source) {
	const start = source.indexOf('static void lk_playing_text_time');
	assert.notEqual(start, -1, 'lk_playing_text_time is gone or was renamed — update this guard, not the constant');
	const open = source.indexOf('{', start);
	const close = source.indexOf('\n}', open);
	assert.notEqual(open, -1, 'lk_playing_text_time has no body');
	assert.notEqual(close, -1, 'lk_playing_text_time has no closing brace at column 0');
	return source.slice(open, close);
}

test('an UNKNOWN total prints "--:--", not an invented 0:00', () => {
	const body = timeRowBody(layers);

	// The dash branch is the one taken when the element has reported no duration.
	const unknownBranch = body.slice(body.indexOf('if (total < 0)'), body.indexOf('} else {'));
	assert.ok(unknownBranch.length > 0, 'the UNKNOWN branch of the time row is gone');

	const dashes = unknownBranch.match(/buf\[len\+\+\] = '-';/g) ?? [];
	assert.equal(dashes.length, 4, 'the UNKNOWN mark is four dashes (--:--)');
	const colons = unknownBranch.match(/buf\[len\+\+\] = ':';/g) ?? [];
	assert.equal(colons.length, 1, 'the UNKNOWN mark carries one separator colon');

	// And the branch must not reach for the clock formatter: that is what would
	// print 0:00 and claim a fact the element has not reported.
	assert.doesNotMatch(unknownBranch, /fmt_mmss\(/, 'the UNKNOWN branch must not format a time, least of all 0:00');
	// The known branch is the one that does format.
	assert.match(body.slice(body.indexOf('} else {')), /fmt_mmss\(buf \+ len, total\);/, 'a known total is still formatted');
});
