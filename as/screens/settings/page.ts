/* screens/settings/page.ts — SETTINGS' op production, replayed from the
 * structured records the native fixture driver read out of the REAL C page
 * (src/screens/settings/page.c:lk_settings_page_draw and its frozen callees).
 *
 * The page owns NO pixels and NO second rasteriser. It walks the records in
 * the C page's captured order: wash, placeholder medallion ground/disc, one
 * coverage row per C raster segment, the once-per-segment face declaration,
 * the upright run intents, then the closing flush. Each record names scalar
 * fields and its own blob inside the packed input; the emitters write those
 * fields into the frozen wire in the pin's order. */
import { Color } from "../../wire";
import { Graphics } from "../../graphics";
import {
  SettingsInput, SettingsRecord, TAG_PEN_FILL, TAG_PEN_RGB, TAG_PEN_ALPHA,
  TAG_PEN_RECT, TAG_PEN_DISC, TAG_FLUSH, TAG_COVERAGE, TAG_FACE, TAG_RUN,
  TAG_RUN_ANGLE,
} from "./state";

const record = new SettingsRecord();
const ink = new Color();

export function drawSettings(g: Graphics, input: SettingsInput): void {
  const bytes = input.bytes;
  for (let i: i32 = 0; i < input.count; i++) {
    input.record(i, record);
    switch (<i32>record.tag) {
      case <i32>TAG_PEN_FILL:
        g.w.fill(record.colour);
        break;
      case <i32>TAG_PEN_RGB:
        g.w.penRgb888(<i32>record.which, <i32>record.r,
                      <i32>record.g, <i32>record.b);
        break;
      case <i32>TAG_PEN_ALPHA:
        g.w.penAlpha(<i32>record.alpha);
        break;
      case <i32>TAG_PEN_RECT:
        g.w.penRect(record.x, record.y, record.w, record.h);
        break;
      case <i32>TAG_PEN_DISC:
        g.w.penDisc(record.x, record.y, record.w);
        break;
      case <i32>TAG_FLUSH:
        g.flush();
        break;
      case <i32>TAG_COVERAGE:
        ink.r = record.r; ink.g = record.g; ink.b = record.b; ink.a = record.a;
        g.coverageRow(record.x, record.y, record.w, record.h, record.stride,
                      ink, bytes, record.n, record.blobAt);
        break;
      case <i32>TAG_FACE:
        g.fontFace(<i32>record.font, <i32>record.flags,
                   <i32>record.weight, <i32>record.fallback,
                   bytes, record.n, record.blobAt);
        break;
      case <i32>TAG_RUN:
        g.textRun(record.x, record.y, <i32>record.font,
                  <i32>record.sizeByte, record.colour,
                  bytes, record.n, record.blobAt);
        break;
      case <i32>TAG_RUN_ANGLE:
        g.textRunAngle(record.x, record.y, <i32>record.font,
                       <i32>record.sizeByte, record.colour, record.angle,
                       bytes, record.n, record.blobAt);
        break;
    }
  }
}
