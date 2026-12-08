/* runtime.ts — the 30 Hz creative-template loop and its AS router.
 *
 * The logical core stays at 60 Hz. This ring is the PRESENTATION ring: it
 * accepts a tick, presents on even ticks only, and refuses a repeated tick.
 * The router selects one sketch per screen from world.screen (the displayed
 * screen fact), while nav.ts resolves the input from the CORE's generated
 * state fields and calls the one screenReq door for a page target. The C core
 * records the same hit but does not navigate it while a guest is bound.
 */
import * as sk from "./sketch.generated";
import * as st from "./state.generated";
import { Q16_ONE, bamCosQ16 } from "./pins.generated";
import { Graphics } from "./graphics";
import { World } from "./world";
import { SketchPage } from "./pages/interface";
import { PAGES, PAGE_COUNT } from "./pages";
import { NavResolver, NavStack, HIT_SECTOR_HOLD } from "./nav";
import { LK_NAV_SCREEN_HOME } from "./nav.generated";
import { U32, I32, Slot, BAM16, i32FromU8 } from "./types";

export const SCREEN_COUNT: Slot = 6;
export const PRESENT_DIVISOR: I32 = 2;

/* The CORE owns the transition sweep. The shared presentation path reads its
 * honest from/to/progress fields and uses the pin's ONE BAM table for both
 * halves; no second easing authority, lane or door is added. */
const TR_VISIBLE: I32 = 0;
const SWEEP_HALF: I32 = Q16_ONE >> 1;
const PEN_ALPHA_MAX: I32 = 255;

/* Only the SCROLL count is still read straight from the hit record: the four
 * input facts used for routing come from state_core's generated accessors. */
const NAV_STEPS: I32 = 7;

export class KestrelRouter {
  active: I32 = -1;
  /* The resolver owns nav_seq dedupe; the mirror is for readers of this class. */
  lastNavSeq: I32 = -1;
  readonly nav: NavResolver = new NavResolver();
  /* The ROUTER owns history: C never sees this stack on the guest path. */
  readonly stack: NavStack = new NavStack();

  constructor() { this.stack.reset(LK_NAV_SCREEN_HOME); }

  select(screen: Slot): I32 {
    return screen < SCREEN_COUNT ? i32FromU8(screen) : 0;
  }

  private dispatchNav(page: SketchPage, world: World): void {
    const steps: I32 = sk.navEvent(NAV_STEPS);
    const decision = this.nav.resolve(world.bytes, world.len);
    this.lastNavSeq = this.nav.lastSeq;
    if (decision.seen) {
      if (decision.kind == HIT_SECTOR_HOLD) {
        page.onHold(decision.sector);
      } else if (decision.kind != 0) {
        page.onHit(decision.kind, decision.sector,
                   decision.action, decision.target);
      }
      /* ONE navigation per nav_seq: the AS decision is the only caller of
       * this door. A page crossing pushes here, a declared pop/root crossing
       * pops, and an @action or self-link (target -1 or current page) leaves
       * the stack alone. A refused push/pop never adds a second navigation. */
      if (decision.target >= 0) {
        if (decision.isPop)
          this.stack.pop();
        else if (decision.target != this.stack.current())
          this.stack.push(decision.target);
        sk.screenReq(decision.target);
      }
    }
    if (steps != 0) page.onScroll(steps);
  }

  /* The one shared draw path: absent/inactive/VISIBLE/invalid lanes draw the
   * routed page exactly as before. An active sweep draws the core's FROM page
   * fading out in the first half, then its TO page fading in in the second.
   * Only pen alpha changes — push/pop restores the ink, and neither half ever
   * transforms the canvas (a scale about the origin read as an off-centre
   * zoom, and its settle as a snap-back). */
  private drawPage(g: Graphics, page: SketchPage, world: World, tick: I32): void {
    const active: I32 = st.motionStateTransitionActive(world.bytes, world.len);
    if (active != 1) {
      page.draw(g, world, tick);
      return;
    }
    const kind: I32 = st.motionStateTransitionKind(world.bytes, world.len);
    if (kind == TR_VISIBLE) {
      page.draw(g, world, tick);
      return;
    }
    const from: I32 = st.motionStateTransitionFrom(world.bytes, world.len);
    const to: I32 = st.motionStateTransitionTo(world.bytes, world.len);
    if (from < 0 || from >= PAGE_COUNT || to < 0 || to >= PAGE_COUNT || from == to) {
      page.draw(g, world, tick);
      return;
    }
    const prog: I32 = st.motionStateTransitionProgQ16(world.bytes, world.len);
    if (prog < 0 || prog > Q16_ONE) {
      page.draw(g, world, tick);
      return;
    }
    const fadingOut: bool = prog < SWEEP_HALF;
    /* Each half spans a full 0..Q16_ONE ease, so both halves have zero slope
     * at their endpoints: the midpoint settles, then the new page rises. */
    const tQ16: I32 = fadingOut ? prog << 1 : (prog - SWEEP_HALF) << 1;
    /* BAM16's turn is Q16_ONE, so (tQ16 * 32768) >> 16 is exactly tQ16 >> 1;
     * the shift form avoids the i32 overflow at the full-turn endpoint. */
    const angle: BAM16 = tQ16 >> 1;
    const eased: I32 = (Q16_ONE - bamCosQ16(angle)) >> 1;
    const alphaQ16: I32 = fadingOut ? Q16_ONE - eased : eased;
    let alpha: I32 = (alphaQ16 * PEN_ALPHA_MAX) >> 16;
    if (alpha < 0) alpha = 0;
    else if (alpha > PEN_ALPHA_MAX) alpha = PEN_ALPHA_MAX;
    g.push();
    g.penAlpha(alpha);
    if (fadingOut) PAGES[from].draw(g, world, tick);
    else PAGES[to].draw(g, world, tick);
    g.pop();
  }

  draw(g: Graphics, world: World, tick: I32): void {
    const route: I32 = this.select(world.screen);
    this.active = route;
    // One named p5-shaped sketch per screen. The array owns the order; this
    // router owns only the choice among generated AS pages.
    if (route >= 0 && route < PAGE_COUNT) {
      this.dispatchNav(PAGES[route], world);
      this.drawPage(g, PAGES[route], world, tick);
    }
  }
}

export class PresentationLoop {
  readonly router: KestrelRouter;
  lastTick: I32 = -1;
  presented: U32 = 0;

  constructor(router: KestrelRouter) { this.router = router; }

  /* -1: not a presentation tick (odd, negative or repeated). 1: drew.
   * The host may call this once per logical 60 Hz tick; the panel sees 30 Hz. */
  draw(g: Graphics, world: World, tick: I32): I32 {
    if (tick < 0 || (tick % PRESENT_DIVISOR) != 0 || tick == this.lastTick) return -1;
    this.lastTick = tick;
    this.presented += 1;
    this.router.draw(g, world, tick);
    g.flush();
    return 1;
  }
}
