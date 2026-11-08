/* test_audio_desc.c — the CURRENT RECORD's audio descriptor (leafos_pack.h
 * lk_audio_desc_t, src/pack.c lk_audio_current).
 *
 * WHAT THIS GATE EXISTS FOR. The browser has to turn "what is playing" into
 * `audio/<sha256>.mp3`, and the only place that fact lives is the pack's AUDIO
 * frame (the pin's FORMAT_V2.md §7.6, docs/AUDIO.md). Doing it in TypeScript
 * would be a second pack parser in a consumer — the duplicated authority this
 * workspace keeps deleting. So the core answers, and this gate proves the
 * answer is the TRANSPORT'S record and not a constant:
 *
 *   audio-unmounted-refuses     no mount: 0, and the out param is untouched
 *   audio-current-track         the pinned fixture mounts; the transport is
 *                               loaded on release 0; lk_audio_current returns 1
 *                               with codec MP3, 44100 Hz, 1..2 channels and a
 *                               NON-ZERO asset id. The fixture's audio is real
 *                               (the pin's fixtures/audio/mp3, listed in
 *                               catalog.assets.json),
 *                               so a 0 here would mean the id never reached the
 *                               frame — not "unprovisioned".
 *   audio-follows-the-transport moving the BROWSE selection to another release
 *                               reloads the queue and the descriptor CHANGES:
 *                               the accessor reads the entry under the cursor,
 *                               not the first record the catalog happens to hold
 *                               (the negative control against a hardcoded id)
 *   audio-no-record-refuses     a transport entry whose (release_id, track_no)
 *                               matches no catalog record returns 0 and writes
 *                               NOTHING to the out param (the sentinels survive
 *                               byte for byte) — the same "a refusal writes
 *                               nothing" discipline as pica's own accessors
 *
 * Fixture: the PIN's fixtures/catalog.seed.pack (committed in the submodule, so
 * this gate needs no network and no second copy of the image).
 *
 * Host code: libc is fine here (this binary is never linked into the module). */
#include <stdio.h>
#include <string.h>

#include "leafos_core.h"
#include "leafos_pack.h"

#include "weaver/weaver.h" /* the ONE way to write a fabricated transport entry */
#include "pica/pica.h"     /* the codes the descriptor restates */

#ifndef LEAFOS_KIN_ENGINES_DIR_BUILD
#define LEAFOS_KIN_ENGINES_DIR_BUILD "third_party/kin-engines"
#endif

#define PACK_PATH \
  LEAFOS_KIN_ENGINES_DIR_BUILD "/pica/fixtures/catalog.seed.pack"

/* The shipped image at the kin-engines 7d1a33b pin: TEN releases of one song
 * each, every one carrying a real MP3. The old image (20 releases, 213 records)
 * was 1,382,037 B; this one is 676,888 B. */
#define PACK_BYTES_EXPECTED 676888u
/* A release id no record in the fixture carries. The fixture's album_ids are
 * 1, 3, 6, 9, 11, 13, 15, 16, 18, 19; 4096 is not one of them and is not a
 * plausible truncation of one. */
#define NO_SUCH_RELEASE 4096u
/* The sentinel a refusal must not disturb. Not 0: a byte written as zero would
 * then be invisible, and "the id reached the frame" is exactly what we test. */
#define SENTINEL 0xA5u

static uint8_t g_arena[LK_CORE_ARENA_BYTES];
static uint8_t g_pack[PACK_BYTES_EXPECTED + 4096];
static uint32_t g_pack_len;
static int g_failures;

#define CHECK(cond, msg)                                                       \
  do {                                                                         \
    if (!(cond)) {                                                             \
      printf("CHECK FAILED: %s\n", (msg));                                     \
      g_failures++;                                                            \
    }                                                                          \
  } while (0)

/* One case name per line, so a red run names the claim that broke. */
static void case_name(const char *name) { printf("CASE %s\n", name); }

static int load_pack(void) {
  FILE *f;
  size_t n;
  if (g_pack_len != 0u)
    return 1;
  f = fopen(PACK_PATH, "rb");
  if (f == 0) {
    printf("CHECK FAILED: cannot open the fixture pack %s\n", PACK_PATH);
    return 0;
  }
  n = fread(g_pack, 1, sizeof(g_pack), f);
  fclose(f);
  g_pack_len = (uint32_t)n;
  CHECK(n == (size_t)PACK_BYTES_EXPECTED,
        "the pinned fixture is the shipped image's size");
  return n > 0 ? 1 : 0;
}

/* Every byte of the out param set to a value the accessor never produces. */
static void poison_desc(lk_audio_desc_t *d) {
  memset(d, (int)SENTINEL, sizeof(*d));
}

static int desc_is_poisoned(const lk_audio_desc_t *d) {
  const uint8_t *p = (const uint8_t *)d;
  size_t i;
  for (i = 0; i < sizeof(*d); i++) {
    if (p[i] != SENTINEL)
      return 0;
  }
  return 1;
}

int main(void) {
  lk_core *c;
  lk_audio_desc_t d;
  uint32_t first_asset;

  if (!load_pack())
    return 1;

  memset(g_arena, 0, sizeof(g_arena));
  c = lk_init(g_arena, sizeof(g_arena), &LK_PROFILE_KIN_BASE);
  CHECK(c != 0, "lk_init accepts the full arena");
  if (c == 0)
    return 1;

  /* ── audio-unmounted-refuses ───────────────────────────────────────────
   * No pack: there is no catalog to read a record out of, so the answer is 0
   * and the out param keeps every sentinel byte. */
  {
    case_name("audio-unmounted-refuses");
    poison_desc(&d);
    CHECK(lk_audio_current(c, &d) == 0,
          "no mount: there is no current record to describe");
    CHECK(desc_is_poisoned(&d), "and the out param was NOT written");
    CHECK(lk_audio_current(c, 0) == 0, "a NULL out param is refused, not dereferenced");
  }

  /* ── audio-current-track ───────────────────────────────────────────────
   * The mount loads the CURRENT release's records into the transport queue
   * (src/pack.c queue_load_current -> weaver_load_release), so the descriptor
   * is available as soon as the pack is mounted. */
  {
    case_name("audio-current-track");
    CHECK(lk_pack_mount(c, g_pack, g_pack_len) == LK_PACK_OK,
          "the pinned fixture mounts");
    CHECK(lk_pack_release_count(c) > 0, "and it has releases");
    CHECK(lk_queue_count(c) > 0,
          "the mount filled the transport for the current release");

    poison_desc(&d);
    CHECK(lk_audio_current(c, &d) == 1,
          "the transport's record describes its audio");
    CHECK(d.codec == LK_AUDIO_CODEC_MP3, "the codec is MP3 (minimp3 on the device)");
    CHECK(d.sample_rate == 44100u, "44100 Hz, a bare Hz count (the fixture's own)");
    CHECK(d.channels == 1u || d.channels == 2u,
          "mono or stereo, never the 0 that means 'no metadata'");
    CHECK(d.asset != 0u,
          "the asset id is NON-ZERO: the fixture's audio is real, so 0 would "
          "mean the id never reached the frame");
    first_asset = d.asset;
    printf("AUDIO codec=%u channels=%u rate=%u asset=%lu release=%d track=%d\n",
           (unsigned)d.codec, (unsigned)d.channels, (unsigned)d.sample_rate,
           (unsigned long)d.asset, (int)lk_queue_release(c), lk_queue_track(c));

    /* The same descriptor, read twice, is the same four values: nothing in
     * this path is sticky, random or time-dependent. */
    {
      lk_audio_desc_t again;
      poison_desc(&again);
      CHECK(lk_audio_current(c, &again) == 1, "a second read answers");
      CHECK(memcmp(&again, &d, sizeof(d)) == 0,
            "and it is byte-identical (no sticky, no clock, no RNG)");
    }
  }

  /* ── audio-follows-the-transport ───────────────────────────────────────
   * Move the grid to another release. lk_pack_tick reloads the queue for the
   * release the grid is on, so the descriptor must describe THAT record. The
   * fixture's ten records are ten different songs, so the asset id must move:
   * an accessor that returned a constant would pass every check above and
   * fail this one. */
  {
    lk_audio_desc_t other;
    int32_t other_asset;
    case_name("audio-follows-the-transport");
    lk_screen_request(c, (uint8_t)LK_SCREEN_BROWSE);
    lk_browse_set(&c->browse, 1);
    c->reg.crate.selected = 1;
    lk_tick(c, 0, 0);
    CHECK(lk_pack_current(c) == 1, "the grid moved to release 1");
    CHECK(lk_queue_release(c) == lk_pack_release_id(c, 1),
          "and the transport loaded THAT release");
    poison_desc(&other);
    CHECK(lk_audio_current(c, &other) == 1,
          "the new current record describes its audio too");
    printf("AUDIO moved release=%d track=%d asset=%lu (was %lu)\n",
           (int)lk_queue_release(c), lk_queue_track(c),
           (unsigned long)other.asset, (unsigned long)first_asset);
    CHECK(other.asset != first_asset,
          "the asset id followed the transport (it is not a constant)");
    other_asset = (int32_t)other.asset;
    CHECK(other_asset != 0, "and it is non-zero as well");

    /* Back to release 0: the descriptor is the one we started with, so the
     * read is a pure function of (catalog, transport entry). */
    lk_browse_set(&c->browse, 0);
    c->reg.crate.selected = 0;
    lk_tick(c, 0, 0);
    poison_desc(&d);
    CHECK(lk_audio_current(c, &d) == 1, "the return to release 0 answers");
    CHECK(d.asset == first_asset, "and it is the release-0 asset again");
  }

  /* ── audio-no-record-refuses ───────────────────────────────────────────
   * THE REFUSAL. A transport entry that matches no catalog record is not a
   * descriptor: the accessor returns 0 and writes NOTHING, so a caller that
   * reads the struct after a 0 can never read a half-filled one. The entry is
   * written through weaver's own API on the transport queue the core hands out
   * (lk_transport_queue) — no private struct is reached into, and the state is
   * restored afterwards so the claims above stay valid. */
  {
    weaver_queue_t *q = lk_transport_queue(c);
    uint16_t count_before;
    int32_t rel_before;
    int track_before;
    case_name("audio-no-record-refuses");
    CHECK(q != 0, "the core hands out its transport queue while mounted");
    if (q != 0) {
      count_before = weaver_count(q);
      rel_before = lk_queue_release(c);
      track_before = lk_queue_track(c);

      CHECK(weaver_append(q, NO_SUCH_RELEASE, 1u) == WEAVER_OK,
            "a fabricated entry for a release no record carries is accepted by "
            "the queue (the queue does not know the catalog)");
      CHECK(lk_queue_release(c) == rel_before,
            "appending did not move the cursor off the entry that was playing");
      /* Put the cursor on it: seek takes a playback position. */
      CHECK(weaver_seek(q, (uint16_t)(weaver_count(q) - 1u)) == WEAVER_OK,
            "the cursor moves onto the fabricated entry");

      poison_desc(&d);
      CHECK(lk_audio_current(c, &d) == 0,
            "an entry with NO matching record is refused, not guessed");
      CHECK(desc_is_poisoned(&d),
            "and the out param was NOT written: not one byte describes a record "
            "that does not exist");
      printf("AUDIO refusal release=%d count=%u poisoned=%d\n",
             (int)lk_queue_release(c), (unsigned)weaver_count(q),
             desc_is_poisoned(&d));

      /* Restore: drop the fabricated entry and put the cursor back, so the
       * refusal is proven to have changed nothing it did not own. */
      CHECK(weaver_remove_at(q, (uint16_t)(weaver_count(q) - 1u)) == WEAVER_OK,
            "the fabricated entry is removable");
      CHECK((int)weaver_count(q) == (int)count_before,
            "and the queue is the mount's own again");
      if (track_before > 0) {
        CHECK(weaver_seek(q, 0) == WEAVER_OK, "the cursor is back at position 0");
      }
      CHECK(lk_queue_release(c) == rel_before,
            "with the release the transport was on");
    }
  }

  lk_pack_unmount(c);
  if (g_failures != 0) {
    printf("FAILURES: %d\n", g_failures);
    return 1;
  }
  printf("OK audio-desc cases\n");
  return 0;
}
