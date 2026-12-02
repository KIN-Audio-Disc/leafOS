/* device.ts — the AS-side WRITE surface behind @action targets.
 *
 * ONE VERB, ONE AXIS (the rule KIN Connect's interconnect/playback.ts states,
 * and the reason this file carries no readbacks): a verb here moves exactly one
 * fact, and every READ comes from the World block, which the host writes once
 * per tick. `playing()`, `seekValue()` and `selection()` used to live here as a
 * second read door beside World.playing / World.selection — two answers to one
 * question, and the pages already draw from World. They are gone.
 *
 * The core stays the owner of playback, the USER IMAGE and the playlist: this
 * module only names the verbs it already exports.
 */
import * as sk from "./sketch.generated";

/* lk_evtype (include/leafos/leafos_core_events.h). */
const EV_TAP: i32 = 2;

export class Device {
  /* PLAY / PAUSE — and only while PLAYING. The addressless tap this sends is
   * the core's legacy wire: its toggle branch needs a screen whose wedge band
   * is a DRAWN control (LK_CAP_WEDGES, PLAYING alone), so on HOME it pops, on
   * BROWSE it enters the first release, and on a list screen it REFUSES with
   * NO_RING. There is no addressable toggle off the transport until
   * `lk_wasm_toggle_play` exists, so a caller must be on PLAYING to get one. */
  togglePlay(): void { sk.deviceEvent(EV_TAP, 0, 0, 0); }

  /* LIKED is the USER IMAGE bitset, keyed by RECORD index. `recordCurrent()`
   * is the entry the catalogue owner NAMED for the transport's current entry,
   * re-validated on every read; -1 means unnamed, and the core's own hold path
   * REFUSES rather than guessing — the page cursor is a sector or a cell, and
   * liking by it writes a different, persisted song. */
  like(): void {
    const rec: i32 = sk.recordCurrent();
    if (rec >= 0) sk.likedToggle(rec);
  }

  /* The seek AXIS is position only. The relative form reads the live value
   * inside the verb (World carries no seek field yet), so no caller has to
   * mirror it. The queue cursor is a DIFFERENT axis and has no wire verb, so a
   * sketch cannot skip a track without synthesizing a pointer tap. */
  seek(steps: i32): void { sk.seekSet(sk.seekValue() + steps); }

  /* The remaining write axes the core exports. `reportMedia` is the ELEMENT's
   * clock and belongs to the host, not to a sketch: only the element knows a
   * duration, and a sketch that invented one would print a total nobody
   * measured. */
  setVolume(v: i32): void { sk.volumeSet(v); }
  reportMedia(duration: i32, position: i32): void { sk.mediaSet(duration, position); }
  advance(releaseId: i32, trackNo: i32): void { sk.playbackAdvance(releaseId, trackNo); }
}
