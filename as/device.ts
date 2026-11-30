/* device.ts — the AS-side state surface behind @action targets.
 *
 * Every method here is one generated sketch import; none of them is a second
 * state model. The core stays the owner of playback, the USER IMAGE and the
 * playlist: this module only names the verbs it already exports. A page
 * binds `@like` to `Device.like()` and the device fact changes on the next
 * readback, the same as a host event would change it.
 */
import * as sk from "./sketch.generated";

/* lk_evtype (include/leafos/leafos_core_events.h). */
const EV_TAP: i32 = 2;

export class Device {
  /* TAP with a=0 is the transport toggle in the core's event dispatcher. */
  togglePlay(): void { sk.deviceEvent(EV_TAP, 0, 0, 0); }

  /* LIKED is the USER IMAGE bitset; toggle the record the transport named. */
  like(): void { sk.likedToggle(this.selection()); }

  seek(steps: i32): void {
    sk.seekSet(sk.seekValue() + steps);
  }

  seekValue(): i32 { return sk.seekValue(); }
  selection(): i32 { return sk.deviceSelection(); }
  playing(): bool { return sk.devicePlaying() != 0; }
}
