/* entry.ts — the hosted module's export surface, now an IMPORTING guest.
 *
 * asc with --runtime stub and the generated sketch bindings produces a module
 * whose only host calls are the scalar sketch imports in as/sketch.generated.ts.
 * The host writes the packed World at world_ptr(), calls drawWorld/present,
 * and reads the C segment through ops_ptr()/ops_len(): drawWorld/present draw
 * the pages through the C p5 façade, and an imported frame door copies the C
 * core's closed segment into this guest-owned buffer. No OpWriter, style diff
 * stack, mode logic or colour conversion is duplicated here or in graphics.ts.
 */
import * as sk from "./sketch.generated";
import { Graphics } from "./graphics";
import { World, WORLD_BYTES } from "./world";
import { KestrelRouter, PresentationLoop } from "./runtime";
import { I32, i32FromU8, i32FromU32 } from "./types";

const INPUT_CAP: i32 = 65536;
/* The frame door's guest copy. The C segment is at most the 1,536 B sketch
 * arena; 4 KB leaves the whole arena plus framing visible to a host. */
const FRAME_CAP: i32 = 4096;

const inputBytes = new Uint8Array(INPUT_CAP);
const frameBytes = new Uint8Array(FRAME_CAP);
const worldBytes = new Uint8Array(WORLD_BYTES);

const graphics = new Graphics();
const liveWorld = new World();
const router = new KestrelRouter();
const presentation = new PresentationLoop(router);
let worldReady: bool = false;
let frameLen: I32 = 0;

export function input_ptr(): I32 { return <i32>inputBytes.dataStart; }
export function input_cap(): I32 { return INPUT_CAP; }
export function ops_ptr(): I32 { return <i32>frameBytes.dataStart; }
export function ops_len(): I32 { return frameLen; }
export function ops_segments(): I32 { return frameLen > 0 ? 1 : 0; }
export function overflow(): I32 { return frameLen < 0 ? 1 : 0; }

export function world_ptr(): I32 { return <i32>worldBytes.dataStart; }
export function world_cap(): I32 { return WORLD_BYTES; }
export function world_screen(): I32 { return worldReady ? i32FromU8(liveWorld.screen) : -1; }
export function active_sketch(): I32 { return router.active; }
export function presented_ticks(): I32 { return i32FromU32(presentation.presented); }

/* Installing the core's capture door is the only public seq rewind: every
 * frame starts at seq 0, exactly as the captured page frames did. */
function beginFrame(): void {
  frameLen = 0;
  sk.begin();
}

function closeFrame(): I32 {
  const len: I32 = sk.frameCopy(<i32>frameBytes.dataStart, FRAME_CAP);
  frameLen = len > 0 ? len : 0;
  return frameLen;
}

/* The retired capture doors stay in the export surface for ABI stability;
 * they refuse by name. Only drawWorld/present draw. */
export function draw(len: i32): i32 {
  return len < 0 || len > INPUT_CAP ? -2 : -1;
}

export function drawPage(len: i32): i32 {
  return len < 0 || len > INPUT_CAP ? -2 : -1;
}

export function drawWorld(len: i32): i32 {
  if (!liveWorld.parse(worldBytes, len)) return -4;
  worldReady = true;
  beginFrame();
  if (presentation.draw(graphics, liveWorld, i32FromU32(liveWorld.tick)) < 0) return -5;
  return closeFrame();
}

export function present(tick: i32): i32 {
  if (!worldReady || !liveWorld.parse(worldBytes, WORLD_BYTES)) return -3;
  beginFrame();
  if (presentation.draw(graphics, liveWorld, tick) < 0) return -5;
  return closeFrame();
}
