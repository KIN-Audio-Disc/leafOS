/* entry.ts — the hosted module's whole export surface.
 *
 * `asc as/entry.ts --runtime stub --use abort= --use trace=` produces a module
 * that instantiates in Node with {} imports: no DOM, no WASI, no allocator
 * exports, no host functions. The host writes the packed input at input_ptr(),
 * calls draw(byteLength), then reads ops_ptr()/ops_len(). Ops are a sequence of
 * [u16 segment length][wire frame bytes], identical to the C capture door.
 */
import { OpWriter } from "./wire";
import { Graphics, StyleDiffStack, DIFF_DEPTH, DIFF_KEYS } from "./graphics";
import { PlaylistInput, drawPlaylist } from "./pages/playlist";

const INPUT_CAP: i32 = 4096;
const FRAME_CAP: i32 = 4096;
const OPS_CAP: i32 = 32768;
const SHAPE_CAP: i32 = 255 * 4;

const inputBytes = new Uint8Array(INPUT_CAP);
const frameBytes = new Uint8Array(FRAME_CAP);
const opsBytes = new Uint8Array(OPS_CAP);
const diffKeys = new Uint8Array(DIFF_DEPTH * DIFF_KEYS);
const diffPrev = new Uint32Array(DIFF_DEPTH * DIFF_KEYS);
const diffBase = new Uint32Array(DIFF_DEPTH);
const diffParents = new Uint32Array(DIFF_DEPTH);
const shapeBytes = new Uint8Array(SHAPE_CAP);

const writer = new OpWriter(frameBytes, opsBytes);
const diffs = new StyleDiffStack(diffKeys, diffPrev, diffBase, diffParents);
const graphics = new Graphics(writer, diffs, shapeBytes);
const playlist = new PlaylistInput();

export function input_ptr(): i32 { return <i32>inputBytes.dataStart; }
export function input_cap(): i32 { return INPUT_CAP; }
export function ops_ptr(): i32 { return <i32>opsBytes.dataStart; }
export function ops_len(): i32 { return writer.outLen; }
export function ops_segments(): i32 { return writer.segments; }
export function overflow(): i32 { return writer.overflow || diffs.overflow ? 1 : 0; }

/* Draw one page from a packed input. Returns the captured ops length, or a
 * negative code when the input record is malformed. The frame counter starts
 * at zero for every draw, as the native capture door does. */
export function draw(len: i32): i32 {
  if (len < 0 || len > INPUT_CAP) return -2;
  writer.outLen = 0;
  writer.segments = 0;
  writer.overflow = false;
  writer.seq = 0;
  writer.len = 0;
  writer.open = false;
  writer.begin();
  if (!playlist.parse(inputBytes, len)) return -1;
  drawPlaylist(graphics, playlist);
  return writer.outLen;
}
