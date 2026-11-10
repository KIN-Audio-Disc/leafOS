/* tests/design_goldens.h — THE ONE ANSWER to "do the DESIGN goldens run?"
 *
 * WHY THIS FILE EXISTS. A design golden pins PIXELS of the shipped
 * composition: tests/test_frame_golden.c's two coarse frame pins (home_clock,
 * playing_refusal), tests/leafos.test.mjs's four text-playing frame pins and
 * the committed history fixture image. While the UI is being redesigned those
 * pins are the thing that churns, and re-baselining them deliberately — in the
 * commit that changes the design, with the before/after shown — is what the
 * gate is FOR. The redesign needs to see the REST of the suite go green
 * (wasm parity, byte drift, the pin and op-surface records, pack/catalog
 * integrity, library-purity, the radial-scroll budgets, and every PROPERTY
 * these same tests assert) BEFORE the new design is pinned.
 *
 * WHY ONE FILE. The C tests and the node tests both need that answer, and two
 * conventions would drift apart exactly the way the C runner and the node
 * mirror drift apart when they are edited separately. The C test reads getenv
 * in its main and the node test reads process.env, but the namespace, the
 * tokens that turn it on and the line a switched-on run must print live HERE;
 * tests/leafos.test.mjs parses these three macros out of this file instead of
 * restating them, so there is one answer and not two.
 *
 * WHAT IT IS NOT. It is not a skip path for CORRECTNESS, and it is not silent.
 * Only the design goldens named above and in docs/SCREEN.md's classification
 * table may be switched off; a switch-on run prints one line per skipped
 * golden and a summary line, because a skip nobody can see is worse than a
 * red gate. GREEN UNDER THIS SWITCH IS NOT A VERIFIED GREEN.
 *
 * OPT-IN, AND NOTHING IS DELETED. Unset, empty, or any value outside
 * LK_DESIGN_GOLDENS_ON is the enforced behaviour — the default is the gate
 * exactly as it was before this file. The golden assertions are WRAPPED, not
 * removed, so clearing the variable restores every one of them untouched.
 */
#ifndef LEAFOS_TESTS_DESIGN_GOLDENS_H
#define LEAFOS_TESTS_DESIGN_GOLDENS_H

#include <stdio.h>
#include <stdlib.h>

/* The switch. Opt-in: only a token below turns the design goldens OFF. */
#define LK_DESIGN_GOLDENS_ENV "LEAFOS_DESIGN_GOLDENS"
/* The tokens that mean YES (lowercase; both readers compare case-insensitively
 * and trim surrounding whitespace). "0" and "off" are NOT here on purpose: the
 * switch is opt-in, so the only way in is a token that says yes. */
#define LK_DESIGN_GOLDENS_ON "1,true,yes,on"
/* The two lines a switched-on run MUST print: one per skipped golden (name,
 * so the reader can see WHICH pin is off) and one summary with the count.
 * Both runners print these, and the node reader parses the macros out of this
 * file, so the wording cannot drift between them. */
#define LK_DESIGN_GOLDENS_SKIP_LINE "DESIGN SKIP %s"
#define LK_DESIGN_GOLDENS_LINE "DESIGN MODE: %d design golden(s) SKIPPED — green does not mean verified"

/* Does `value` equal the lowercase token `token`, ignoring case and the
 * whitespace around it? strcasecmp is POSIX and this header is included by a
 * freestanding-aware build (-ffreestanding), so the loop is written out. */
static int lk_design_goldens_token(const char *value, const char *token) {
  while (*value == ' ' || *value == '\t')
    value++;
  while (*token != '\0') {
    char c = *value;
    if (c >= 'A' && c <= 'Z')
      c = (char)(c - 'A' + 'a');
    if (c != *token)
      return 0;
    value++;
    token++;
  }
  while (*value == ' ' || *value == '\t' || *value == '\n' || *value == '\r')
    value++;
  return *value == '\0';
}

/* Is `value` one of the tokens in LK_DESIGN_GOLDENS_ON (a comma-separated
 * list)? Kept trivial on purpose: one env var read, one boolean. */
static int lk_design_goldens_yes(const char *value) {
  const char *tok = LK_DESIGN_GOLDENS_ON;
  char buf[8];
  size_t n = 0;
  int hit = 0;

  while (!hit) {
    if (*tok == ',' || *tok == '\0') {
      if (n > 0 && n < sizeof(buf)) {
        buf[n] = '\0';
        hit = lk_design_goldens_token(value, buf);
      }
      n = 0;
      if (*tok == '\0')
        break;
    } else if (n < sizeof(buf)) {
      buf[n++] = *tok;
    }
    tok++;
  }
  return hit;
}

/* THE BOOLEAN. Unset or empty or anything unrecognised => 0 (enforced).
 * Cached because a test main reads the environment once; an env var read
 * twice is two answers waiting to happen. */
static int lk_design_goldens_enabled(void) {
  static int cached = -1;
  if (cached < 0) {
    const char *value = getenv(LK_DESIGN_GOLDENS_ENV);
    cached = (value != NULL && lk_design_goldens_yes(value)) ? 1 : 0;
  }
  return cached;
}

/* Say, by name, that one design golden is not being enforced. */
static void lk_design_goldens_skip(const char *name) {
  printf(LK_DESIGN_GOLDENS_SKIP_LINE "\n", name);
}

/* The summary line, printed only when the switch is ON — including when the
 * count is 0, because "the switch ran and skipped nothing" is a fact a reader
 * needs to see rather than infer. */
static void lk_design_goldens_report(int skipped) {
  if (!lk_design_goldens_enabled())
    return;
  printf("\n" LK_DESIGN_GOLDENS_LINE "\n", skipped);
}

#endif /* LEAFOS_TESTS_DESIGN_GOLDENS_H */
