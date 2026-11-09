#!/bin/sh
# scripts/gate.sh — the leafos host gate (AGENTS.md §7).
#
# Three steps, no skip path. A step that cannot run is a failure, not a
# warning: a gate that can skip is not a gate.
#
# ── WHY --clean-first IS ACCEPTED AND NOTHING ELSE IS ───────────────────────
# Dispatch contracts and the delivery workflow spell a leafos gate
# `scripts/gate.sh --clean-first`, because a leafos result is evidence only
# after a clean build (AGENTS.md §7, skills/kin-delivery). That word is not an
# option: the build step below already passes `--clean-first` to cmake on
# every run, so accepting it can neither skip a step nor change what is
# tested. Refusing it made the documented invocation exit 2 before configure,
# which reads as a failed change (reproduced: `scripts/gate.sh --clean-first`
# -> `gate: this gate has no options ...` exit 2, nothing built, nothing
# tested). Every other token is still refused with the same exit 2.
#
# ── WHY --clean-first IS NOT OPTIONAL ───────────────────────────────────────
# /usr/bin/make here is GNU Make 3.81 (2006) and the default generator is Unix
# Makefiles (build/CMakeCache.txt: CMAKE_GENERATOR=Unix Makefiles). Make 3.81
# compares file mtimes in WHOLE SECONDS, so a source edit and the build that
# follows it inside the SAME second leave the previous object in place while
# the build still prints "Built target". The gate then tests the previous
# object and passes. Reproduced on this tree: an early `return 4242` injected
# into src/math.c lk_clamp() in the same second as its object produced
# `Built target leafos_core` with no compile line, and `math-gate ... Passed
# 0.00 sec` — while `math gate: 6 failure(s)` is what that source actually
# reports once it is compiled.
#
# --clean-first deletes every object the build system owns before compiling
# anything, so an object that predates this run cannot be linked or tested,
# including one that was already wedged before the gate started. The cost is
# measured, not guessed: 2.6-2.8 s for the full 115-file rebuild here, against
# ~24 s for ctest.
#
# ── WHY NOT NINJA ──────────────────────────────────────────────────────────
# ninja 1.13.2 on this machine does compare at nanosecond resolution: given a
# source 200 ms newer than its object inside one whole second it recompiles,
# where make 3.81 reports the target up to date. That closes the same-second
# window, but it cannot see an object that was ALREADY wedged (its mtime is
# newer than the source, so ninja is content), and the generator is chosen at
# configure time — adopting it means a new build directory and a changed
# command, not one kept promise.
#
# ── WHY NOT A POST-BUILD FRESHNESS ASSERTION ───────────────────────────────
# The objects are spread over nested sub-builds (build/nautilus-build,
# build/weaver-build, ...) and this tree already contains orphan objects, so a
# per-object check needs CMake's generated depfiles to avoid false failures,
# and the coarse "every object newer than every source" form fails on any
# single-file edit. --clean-first prevents the condition instead of guessing
# at it.
#
# ── KNOWN_RED IS EMPTY ─────────────────────────────────────────────────────
# It was red by owner decision on six goldens (golden-frames-core,
# radial-shadow-off-golden, frame-golden-status, pack-no-mount-golden,
# pack-refusals, pack-remount) while a permanent 1 px rim outline at r 118 was
# removed from the aperture edge and the goldens still pinned the old pixels.
# Those six were re-baselined in the change that emptied this list — every one
# of them now pins the bare edge, and ctest is green with no exemptions.
#
# ── HOW THE GATE TREATS THE LIST ───────────────────────────────────────────
# The gate passes when, and only when, the failing set is the declared set in
# KNOWN_RED below (the same names and count as `session.knownRed` in the
# workspace queue). This is an ASSERTION about which tests may fail, not a
# skip: a declared test still runs and still prints its failure by name. The
# moment a test fails that is not declared the gate exits nonzero and names
# it; so does a ctest error, a missing failure list, or a build that does not
# compile. Nothing is filtered out of ctest's output and no expectation is
# changed.
#
# THE LIST IS EMPTY AND SHOULD STAY THAT WAY. When a change re-baselines a
# golden, delete its name here IN THE SAME CHANGE; do not add a name to make a
# run go green. A declared name that starts passing is reported and does not
# fail the gate — that is the owner's decision landing, not a regression.
#
# Usage: scripts/gate.sh [--clean-first]

set -eu

# There is no SKIP option, because an option is where a skip path starts.
# Refuse rather than ignore, so nobody can believe `--fast` or `--incremental`
# did something. `--clean-first` is the single accepted token and it only
# names the build below (see the header): it is not a way past a step.
if [ "$#" -gt 1 ] || { [ "$#" -eq 1 ] && [ "$1" != "--clean-first" ]; }; then
  printf 'gate: this gate has no options, and no way to skip a step (got: %s)\n' "$*" >&2
  exit 2
fi

root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
build="$root/build"
step_name='startup'

on_exit() {
  rc=$?
  if [ "$rc" -ne 0 ]; then
    printf '\ngate: FAILED — %s exited %s\n' "$step_name" "$rc" >&2
  fi
}
trap on_exit EXIT

step() {
  step_name=$1
  printf '\n== gate: %s\n' "$1" >&2
}

step 'configure'
cmake -S "$root" -B "$build"

step 'build (--clean-first: no object survives into the test run)'
cmake --build "$build" --clean-first -j

step 'ctest'

# The declared known-red set: EMPTY. Keep it in step with the workspace queue's
# session.knownRed for leafos/ctest (count 0). The six goldens that used to be
# listed here (golden-frames-core, radial-shadow-off-golden, frame-golden-status,
# pack-no-mount-golden, pack-refusals, pack-remount) were re-baselined for the
# bare aperture edge in the same change that emptied this list. Do not add a
# name here to make a run go green.
KNOWN_RED=''

# ctest's own machine-readable failure list, deleted first so that a stale file
# from a previous run can never be read as this run's result.
failed_log="$build/Testing/Temporary/LastTestsFailed.log"
rm -f "$failed_log"

set +e
ctest --test-dir "$build" --output-on-failure
ctest_rc=$?
set -e

if [ "$ctest_rc" -eq 0 ]; then
  printf '\ngate: PASS — ctest is fully green; KNOWN_RED is now empty and can be trimmed\n' >&2
  exit 0
fi

if [ ! -f "$failed_log" ]; then
  step_name='ctest (no failure list)'
  printf '\ngate: FAILED — ctest exited %s and wrote no failure list (%s); an error is not a known red\n' \
    "$ctest_rc" "$failed_log" >&2
  exit 1
fi

unexpected=''
while IFS= read -r line; do
  case $line in ''|'#'*) continue ;; esac
  name=${line#*:}
  declared=0
  for k in $KNOWN_RED; do
    if [ "$k" = "$name" ]; then declared=1; break; fi
  done
  if [ "$declared" -eq 0 ]; then unexpected="$unexpected\n  - $name"; fi
done < "$failed_log"

if [ -n "$unexpected" ]; then
  step_name='the known-red assertion'
  printf '\ngate: FAILED — test(s) failed outside the declared known-red set:' >&2
  printf "$unexpected\n" >&2
  printf 'A seventh red name is a regression; see KNOWN_RED in %s\n' "$0" >&2
  exit 1
fi

for k in $KNOWN_RED; do
  grep -q ":$k\$" "$failed_log" ||
    printf 'gate: note — declared known-red %s passed; the owner decision landed, trim KNOWN_RED\n' "$k" >&2
done

printf '\ngate: PASS — %s test(s) failed and every one is declared known-red; no seventh\n' \
  "$(wc -l < "$failed_log" | tr -d ' ')" >&2
exit 0
