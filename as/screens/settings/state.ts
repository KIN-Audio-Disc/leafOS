/* screens/settings/state.ts — the PACKED record in, typed fields out.
 *
 * The native fixture driver (tests/test_as_text_seam.c) drives the real C
 * SETTINGS page, reads its CLOSED wire segments through the sketch capture
 * door and interprets each op into one of the records below. It writes SCALAR
 * FIELDS and blob bytes — never a frame header, a CRC, an opcode or a run of
 * payload bytes lifted from the capture. This parser validates the whole
 * record stream up front and the page emits ops from the parsed fields.
 *
 * HEADER (12 bytes): u8 magic 0x54, u8 version 1, u16 record_count,
 *                    u8 name[8] = "SETTINGS".
 * Each record begins with a u8 tag. Fixed fields are little endian and are
 * followed, where named, by exactly `n` blob bytes.
 *   1 PEN_FILL   u16 colour
 *   2 PEN_RGB    u8 which, r, g, b
 *   3 PEN_ALPHA  u8 alpha
 *   4 PEN_RECT   i16 x, y; u16 w, h
 *   5 PEN_DISC   i16 cx, cy; u16 r
 *   6 FLUSH      (segment boundary, in the C page's order)
 *   7 COVERAGE   i16 x, y; u16 w, h, stride, n; u8 r, g, b, a; u8 cov[n]
 *   8 FACE       u8 font, flags; u16 weight; u8 fallback, n; u8 name[n]
 *   9 RUN        i16 x, y; u8 font, size; u16 colour; u8 n; u8 utf8[n]
 *  10 RUN_ANGLE  i16 x, y; u8 font, size; u16 colour; i16 angle_bam16;
 *                u8 n; u8 utf8[n]
 */
export const SETTINGS_MAGIC: u8 = 0x54;
export const SETTINGS_VERSION: u8 = 1;
export const SETTINGS_HEADER: i32 = 12;
export const MAX_RECORDS: i32 = 256;

export const TAG_PEN_FILL: u8 = 1;
export const TAG_PEN_RGB: u8 = 2;
export const TAG_PEN_ALPHA: u8 = 3;
export const TAG_PEN_RECT: u8 = 4;
export const TAG_PEN_DISC: u8 = 5;
export const TAG_FLUSH: u8 = 6;
export const TAG_COVERAGE: u8 = 7;
export const TAG_FACE: u8 = 8;
export const TAG_RUN: u8 = 9;
export const TAG_RUN_ANGLE: u8 = 10;

const SCREEN_NAME: u8[] = [83, 69, 84, 84, 73, 78, 71, 83]; /* SETTINGS */

/* One reusable field record. No draw allocates: parse() keeps offsets in a
 * fixed Int32Array and record() overwrites this same object. */
export class SettingsRecord {
  tag: u8 = 0;
  at: i32 = 0;
  size: i32 = 0;
  x: i32 = 0;
  y: i32 = 0;
  w: i32 = 0;
  h: i32 = 0;
  stride: i32 = 0;
  angle: i32 = 0;
  colour: u16 = 0;
  weight: u16 = 0;
  font: u8 = 0;
  flags: u8 = 0;
  fallback: u8 = 0;
  sizeByte: u8 = 0;
  which: u8 = 0;
  alpha: u8 = 0;
  r: u8 = 0;
  g: u8 = 0;
  b: u8 = 0;
  a: u8 = 0;
  n: i32 = 0;
  blobAt: i32 = 0;
}

export class SettingsInput {
  bytes: Uint8Array = new Uint8Array(0);
  offsets: Int32Array = new Int32Array(MAX_RECORDS);
  count: i32 = 0;
  bad: bool = false;
  private limit: i32 = 0;

  private u8at(b: Uint8Array, at: i32): i32 {
    if (at < 0 || at >= this.limit || at >= b.length) { this.bad = true; return 0; }
    return <i32>b[at];
  }

  private u16at(b: Uint8Array, at: i32): i32 {
    return this.u8at(b, at) | (this.u8at(b, at + 1) << 8);
  }

  private i16at(b: Uint8Array, at: i32): i32 {
    const v: i32 = this.u16at(b, at);
    return v < 0x8000 ? v : v - 0x10000;
  }

  /* Validate the complete stream, including declared counts and every blob,
   * before the page consumes a single record. An unknown tag is a refusal:
   * this page must never fall through an opcode it does not understand. */
  parse(b: Uint8Array, len: i32): bool {
    this.bytes = b;
    this.limit = len;
    this.bad = false;
    this.count = 0;
    if (len < SETTINGS_HEADER || this.u8at(b, 0) != <i32>SETTINGS_MAGIC ||
        this.u8at(b, 1) != <i32>SETTINGS_VERSION) return false;
    for (let i: i32 = 0; i < SCREEN_NAME.length; i++) {
      if (this.u8at(b, 4 + i) != <i32>SCREEN_NAME[i]) return false;
    }
    const declared: i32 = this.u16at(b, 2);
    let at: i32 = SETTINGS_HEADER;
    while (at < len) {
      if (this.count >= this.offsets.length) { this.bad = true; return false; }
      const tag: i32 = this.u8at(b, at);
      let size: i32 = 0;
      if (tag == <i32>TAG_PEN_FILL) {
        size = 3;
      } else if (tag == <i32>TAG_PEN_RGB) {
        size = 5;
      } else if (tag == <i32>TAG_PEN_ALPHA) {
        size = 2;
      } else if (tag == <i32>TAG_PEN_RECT) {
        size = 9;
      } else if (tag == <i32>TAG_PEN_DISC) {
        size = 7;
      } else if (tag == <i32>TAG_FLUSH) {
        size = 1;
      } else if (tag == <i32>TAG_COVERAGE) {
        size = 17 + this.u16at(b, at + 11);
      } else if (tag == <i32>TAG_FACE) {
        size = 7 + this.u8at(b, at + 6);
      } else if (tag == <i32>TAG_RUN) {
        size = 10 + this.u8at(b, at + 9);
      } else if (tag == <i32>TAG_RUN_ANGLE) {
        size = 12 + this.u8at(b, at + 11);
      } else {
        this.bad = true;
        return false;
      }
      if (size <= 0 || at + size > len) { this.bad = true; return false; }
      this.offsets[this.count] = at;
      this.count += 1;
      at += size;
    }
    if (this.count != declared || this.bad) return false;
    return true;
  }

  record(index: i32, out: SettingsRecord): void {
    const b: Uint8Array = this.bytes;
    const at: i32 = this.offsets[index];
    out.at = at;
    out.tag = <u8>this.u8at(b, at);
    out.n = 0;
    out.blobAt = 0;
    switch (<i32>out.tag) {
      case <i32>TAG_PEN_FILL:
        out.colour = <u16>this.u16at(b, at + 1);
        break;
      case <i32>TAG_PEN_RGB:
        out.which = <u8>this.u8at(b, at + 1);
        out.r = <u8>this.u8at(b, at + 2);
        out.g = <u8>this.u8at(b, at + 3);
        out.b = <u8>this.u8at(b, at + 4);
        break;
      case <i32>TAG_PEN_ALPHA:
        out.alpha = <u8>this.u8at(b, at + 1);
        break;
      case <i32>TAG_PEN_RECT:
        out.x = this.i16at(b, at + 1);
        out.y = this.i16at(b, at + 3);
        out.w = this.u16at(b, at + 5);
        out.h = this.u16at(b, at + 7);
        break;
      case <i32>TAG_PEN_DISC:
        out.x = this.i16at(b, at + 1);
        out.y = this.i16at(b, at + 3);
        out.w = this.u16at(b, at + 5);
        break;
      case <i32>TAG_COVERAGE:
        out.x = this.i16at(b, at + 1);
        out.y = this.i16at(b, at + 3);
        out.w = this.u16at(b, at + 5);
        out.h = this.u16at(b, at + 7);
        out.stride = this.u16at(b, at + 9);
        out.n = this.u16at(b, at + 11);
        out.r = <u8>this.u8at(b, at + 13);
        out.g = <u8>this.u8at(b, at + 14);
        out.b = <u8>this.u8at(b, at + 15);
        out.a = <u8>this.u8at(b, at + 16);
        out.blobAt = at + 17;
        break;
      case <i32>TAG_FACE:
        out.font = <u8>this.u8at(b, at + 1);
        out.flags = <u8>this.u8at(b, at + 2);
        out.weight = <u16>this.u16at(b, at + 3);
        out.fallback = <u8>this.u8at(b, at + 5);
        out.n = this.u8at(b, at + 6);
        out.blobAt = at + 7;
        break;
      case <i32>TAG_RUN:
      case <i32>TAG_RUN_ANGLE:
        out.x = this.i16at(b, at + 1);
        out.y = this.i16at(b, at + 3);
        out.font = <u8>this.u8at(b, at + 5);
        out.sizeByte = <u8>this.u8at(b, at + 6);
        out.colour = <u16>this.u16at(b, at + 7);
        if (out.tag == TAG_RUN_ANGLE) {
          out.angle = this.i16at(b, at + 9);
          out.n = this.u8at(b, at + 11);
          out.blobAt = at + 12;
        } else {
          out.n = this.u8at(b, at + 9);
          out.blobAt = at + 10;
        }
        break;
    }
  }
}
