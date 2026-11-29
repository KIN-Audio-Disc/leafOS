/* test_nav.c — the generated page/link table as consumed by the C router.
 *
 * The pinned tables name the pages and the target of every action link;
 * kestrel_resolve still classifies the finger and kestrel_stack still owns
 * the back history. This gate proves the C side reads those tables instead
 * of keeping a second count or a second back rule.
 *
 * Usage: leafos-nav-tests --gate nav-generated-table. Exit non-zero on any
 * failure. No heap, no float, no platform headers.
 */
#include <stdio.h>
#include <string.h>

#include "leafos_core.h"
#include "kestrel/kestrel.h"
#include "views.h"

static uint8_t g_arena[LK_CORE_ARENA_BYTES];
static int g_failures = 0;

#define CHECK(cond, msg)                                                       \
  do {                                                                         \
    if (!(cond)) {                                                             \
      printf("CHECK FAILED: %s\n", (msg));                                     \
      g_failures++;                                                            \
    }                                                                          \
  } while (0)

/* The PLAYING spoke band's top wedge radius, as used by the core and liked
 * input tests (their 100 px tap); 0 BAM is kestrel's 12 o'clock. */
#define NAV_TOP_WEDGE_RADIUS 100

static int gate_nav_generated_table(void) {
  lk_core *c;
  int i;

  CHECK((int)KESTREL_PAGE_COUNT == (int)LK_SCREEN_COUNT,
        "generated page count equals the leafos screen count");
  for (i = 0; i < (int)KESTREL_PAGE_COUNT; i++)
    CHECK(kestrel_page_ids[i] == (uint8_t)i,
          "each generated page id equals its row index");

  for (i = 0; i < (int)KESTREL_SCREEN_COUNT; i++)
    CHECK(kestrel_action_links[i][KESTREL_ACTION_BACK] ==
              (uint8_t)KESTREL_LINK_POP,
          "BACK links to POP on every generated screen");

  c = lk_init(g_arena, sizeof(g_arena), &LK_PROFILE_KIN_BASE);
  CHECK(c != 0, "LK_PROFILE_KIN_BASE accepts the host arena");
  if (c == 0)
    return g_failures;
  CHECK(c->reg.n_screens == (uint8_t)KESTREL_PAGE_COUNT,
        "the profile's registry reports the generated page count");
  CHECK(lk_screen(c) == (int)LK_SCREEN_HOME, "init parks at HOME");

  lk_screen_request(c, (uint8_t)LK_SCREEN_PLAYING);
  CHECK(lk_screen(c) == (int)LK_SCREEN_PLAYING, "a second screen is PLAYING");
  CHECK(lk_pointer_tap(c, 0, NAV_TOP_WEDGE_RADIUS) == 0,
        "the PLAYING top wedge tap lands");
  CHECK(lk_screen(c) == (int)LK_SCREEN_HOME,
        "the generated BACK link pops to HOME");
  CHECK(lk_nav_depth(c) == 1, "the stack is back at the root");

  printf("NAV_GENERATED pages=%u screens=%d n_screens=%u after_back=%d\n",
         (unsigned)KESTREL_PAGE_COUNT, (int)LK_SCREEN_COUNT,
         (unsigned)c->reg.n_screens, lk_screen(c));
  return g_failures;
}

int main(int argc, char **argv) {
  if (argc == 3 && strcmp(argv[1], "--gate") == 0) {
    if (strcmp(argv[2], "nav-generated-table") == 0)
      return gate_nav_generated_table() != 0 ? 1 : 0;
    printf("unknown gate %s\n", argv[2]);
    return 2;
  }
  if (gate_nav_generated_table() == 0)
    printf("NAV_GENERATED all gates pass\n");
  return g_failures != 0 ? 1 : 0;
}
