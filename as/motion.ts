/* motion.ts — page-owned tweens over the nautilus Q16 sampler.
 *
 * The C shim supplies the maths; this module supplies only the state a page
 * needs: a current value, elapsed ticks and a target. No float, no clock and
 * no second easing implementation. A retarget starts from the LAST SAMPLE,
 * so interrupting a tween never snaps back to its old origin.
 */
import * as sk from "./sketch.generated";

export const MOTION_LINEAR: i32 = 0;
export const MOTION_SMOOTH: i32 = 1;

export class Tween {
  from: i32 = 0;
  to: i32 = 0;
  elapsed: i32 = 0;
  duration: i32 = 1;
  curve: i32 = MOTION_LINEAR;

  constructor(from: i32, to: i32, duration: i32, curve: i32) {
    this.reset(from, to, duration, curve);
  }

  reset(from: i32, to: i32, duration: i32, curve: i32): void {
    this.from = from;
    this.to = to;
    this.elapsed = 0;
    this.duration = duration < 1 ? 1 : duration;
    this.curve = curve;
  }

  sample(): i32 {
    return sk.motionEase(this.from, this.to, this.elapsed, this.duration, this.curve);
  }

  tick(): void {
    if (this.elapsed < this.duration) this.elapsed++;
  }

  settled(): bool { return this.elapsed >= this.duration; }

  /* Interrupt: the new tween begins where the old one currently stands. */
  retarget(to: i32, duration: i32, curve: i32): void {
    this.reset(this.sample(), to, duration, curve);
  }
}

/* A fixed registry so pages can name tweens without allocating per frame. */
export class Motion {
  private slots: Tween[] = [];

  constructor(count: i32) {
    for (let i = 0; i < count; i++)
      this.slots.push(new Tween(0, 0, 1, MOTION_LINEAR));
  }

  to(id: i32, from: i32, to: i32, duration: i32, curve: i32): void {
    if (id < 0 || id >= this.slots.length) return;
    this.slots[id].reset(from, to, duration, curve);
  }

  sample(id: i32): i32 {
    return id >= 0 && id < this.slots.length ? this.slots[id].sample() : 0;
  }

  tick(): void {
    for (let i = 0; i < this.slots.length; i++) this.slots[i].tick();
  }

  settled(id: i32): bool {
    return id < 0 || id >= this.slots.length || this.slots[id].settled();
  }
}
