/* leafos-as-pages.test.mjs — six named sketches, one per LK_SCREEN_* id.
 *
 * The old page suites pinned byte identity against C captures. Those pages
 * are gone. This suite pins the shape that replaced them: six AS page classes
 * under as/pages/, indexed in core-screen order, each drawing from the World
 * block alone through the C façade. The shipped module is an IMPORTING guest:
 * its import set is asserted exactly, the core stays freestanding, and the
 * host binds only the discovered imports. Distinct frames still prove six
 * distinct page classes, not merely six successful calls.
 */
import test from "node:test";
import assert from "node:assert/strict";
import { createHash } from "node:crypto";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import {
  compileSketch, createCore, instantiateSketch, assertCoreFreestanding,
  assertShippedImportSet, writeWorld, frameBytes
} from "../tools/sketch-host.mjs";

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..");
const PAGES = ["home", "browse", "playing", "playlist", "history", "settings"];

/* Pages name ink and angles semantically. Transport widths belong to
 * graphics.ts/world.ts, at the C boundary, never to sketch source. */
const FORBIDDEN_PAGE_TOKENS = [
  "BAM16", "Colour565", "bam16", "rgb565", "u8Wrap", "i32FromU16", "world.token("
];

test("page code carries no wire-shaped casts", () => {
  const dir = path.join(root, "as/pages");
  const files = fs.readdirSync(dir)
    .filter((name) => name.endsWith(".ts"))
    .map((name) => path.join(dir, name))
    .concat([path.join(root, "as/components.ts")]);
  assert.ok(files.length >= 7, "the page scan must cover six pages and components");
  for (const file of files) {
    const src = fs.readFileSync(file, "utf8");
    for (const token of FORBIDDEN_PAGE_TOKENS) {
      const at = src.indexOf(token);
      const line = at < 0 ? 0 : src.slice(0, at).split("\n").length;
      assert.equal(at, -1, `${path.relative(root, file)}:${line} uses ${token}`);
    }
  }
});

test("six named AS pages route from World facts and draw distinct frames", async () => {
  for (const name of PAGES) {
    assert.ok(fs.existsSync(path.join(root, "as/pages", `${name}.ts`)),
              `as/pages/${name}.ts is missing`);
  }
  assert.ok(fs.existsSync(path.join(root, "as/pages.ts")), "the page registry is missing");

  const wasm = compileSketch(path.join(root, "as", "entry.ts"), "pages");
  const module = new WebAssembly.Module(fs.readFileSync(wasm));
  assertShippedImportSet(module);

  const core = await createCore();
  assertCoreFreestanding(core.module);
  const sketch = await instantiateSketch(module, core);
  const x = sketch.exports;
  const view = new DataView(x.memory.buffer);
  const ptr = x.world_ptr();
  const hashes = new Set();

  for (let screen = 0; screen < PAGES.length; screen++) {
    writeWorld(view, ptr, screen, screen * 2, {
      menuPolar: 1, menuLayer: 1, playing: 1, ringOn: 1,
      selection: 2 + screen, sectors: 6, hint: 1,
      bg: [0, 0, 0, 0]
    });
    const len = x.drawWorld(64);
    assert.ok(len > 0, `${PAGES[screen]} emitted no ops`);
    assert.equal(x.overflow(), 0, `${PAGES[screen]} overflowed the op arena`);
    assert.equal(x.world_screen(), screen, `the router read screen ${screen}`);
    assert.equal(x.active_sketch(), screen, `LK_SCREEN_${screen} selected ${PAGES[screen]}`);
    const bytes = frameBytes(sketch, len);
    hashes.add(createHash("sha256").update(bytes).digest("hex"));
  }
  assert.equal(hashes.size, PAGES.length, "each named page emitted a distinct frame");
  console.log(`AS_PAGES ok=${PAGES.length} distinct=${hashes.size} imports=${sketch.imports.length} ` +
              `crossings=${sketch.crossings.total} exports=${Object.keys(x).length}`);
});
