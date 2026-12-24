#!/usr/bin/env bash
#
# Build and run communityfinder_tests on Linux, inside the container from
# docker/load_container.cmd.
#
#   ./docker/build_and_test.sh                        # full suite
#   ./docker/build_and_test.sh --gtest_filter=Event*   # args go to the runner
#
# The exe links BOTH test bags, so this runs the app's own tests AND the honuware
# component tests composed against the app's schema:
#   communityfinder_test_cases  app *_test.cpp
#   honuware_tests              component *_test.cpp
#
# It drives `test_communityfinder_linux`, which it DROPs and CREATEs at startup.
# honuware Phase 10.2 made the name PLATFORM-QUALIFIED: the test main supplies the
# base name and the harness appends a compile-time token (_linux here, _windows on
# Windows). That is distinct from knottyyoga's `test_knottyyoga_*` and honuware's
# `honuware_test_*`, so all three suites coexist on one server -- and the same
# suite may now run on Windows and Linux AT ONCE, which the old warning here
# forbade.
#
# Two Linux gates from two checkouts of this repo still collide: same suffix.
# The old unsuffixed `test_communityfinder` database is orphaned; drop it by hand.
#
# Overridable:
#   SRC_DIR / BUILD_DIR / HONUWARE_SRC_DIR   see build_common.sh
#   MIN_EXPECTED_TESTS                       floor for the count assertion (3808)
#
# THE FLOOR TRACKS THE COUNT AND MUST BE RAISED AS THE SUITE GROWS (honuware
# Phase 12.1). It exists to catch a suite that silently stops running -- the
# endpoint-anchor dead-strip found in honuware 6.2 linked fine and ran a
# FRACTION of the tests. A floor left at its original 1000 against an actual
# 1793 would have let 44% of the suite disappear unnoticed.
#
# Actual count 2026-09-11: 1793 (Windows and Linux agree).
# Actual count 2026-10-28: 2068 at the EV1 bucket exit (Windows and Linux agree);
# floor raised to 2058.
# Actual count 2026-10-29: 2093 at the EV2 bucket exit (Windows and Linux agree);
# floor raised to 2083.
# Actual count 2026-10-29: 2225 at the GD2 bucket exit (Windows and Linux agree);
# floor raised to 2215.
# Actual count 2026-11-03: 2324 at the EV3 bucket exit (Windows and Linux agree);
# floor raised to 2314.
# Actual count 2026-11-03: 2390 at the EV4 bucket exit (Windows and Linux agree);
# floor raised to 2380.
# Actual count 2026-11-03: 2417 after EV4 §10, past events (Windows and Linux
# agree); floor raised to 2407.
# Actual count 2026-11-05: 2500 after CM3's server side, pinned to honuware
# f445a49 (Windows and Linux agree); floor raised to 2490.
# Actual count 2026-11-18: 2525 with all of CM3's server side (the public photo
# cap, and "My submissions"' photo flag and video), pinned to honuware 838045f
# (Windows and Linux agree); floor raised to 2515.
# Actual count 2026-11-19: 2572 with CM3 Phase 2 (curator search, flyer removal,
# the Curator role, photo-removal requests, sample media, the startup schema
# check and the upload limit), pinned to honuware 0b249be (Windows and Linux
# agree); floor raised to 2562.
# Actual count 2026-12-05: 2799 at the CM1 bucket exit (reports, tips, claims,
# the feedback queue, its paced emails and clean-up, and the test_helper
# commands), pinned to honuware 7635ec2 (Windows and Linux agree); floor raised
# to 2789.
# Actual count 2026-12-05: 2802 after CM1's live walkthrough fixes (a venue's
# verified stamp reaching its guide profile, the queue's "can notify" flag, and
# the curators' email naming their pace), pinned to honuware 7635ec2; floor
# raised to 2792.
# Actual count 2026-12-06: 2849 with AD1 (Manage Data for developers only: the
# Developer role and honuware's route census, the guide curator role and its
# migration, the admin user endpoints refusing before the body), pinned to
# honuware 6908d29 (strict pinned Linux gate); floor raised to 2839.
# Actual count 2026-12-06: 2855 after AD1's walkthrough found curators couldn't
# delete a venue (the delete check's reference counts moved to the server),
# pinned to honuware 6908d29 (strict pinned Linux gate); floor raised to 2845.
# Actual count 2026-12-23: 2957 with PL5 Phase 1 (the slot tooling: installing the
# schema, the test helper's sample data and set_secret), pinned to honuware
# 6a252e5 (Linux); floor raised to 2947.
# Actual count 2026-12-23: 3818 with PL5 Phase 3 (the current honuware, whose own
# suite grew by about 850: payments, provider sign-in, person merge, the Claude
# client; and this app's merge rules), built on honuware c574c72 (Linux); floor
# raised to 3808.
# Actual count 2026-12-23: 3018 with EV7 Phase 1 (18+ events: the marks, the one
# visibility rule, and each member's own choice), pinned to honuware 6a252e5
# (Linux); floor raised to 3008.
# Actual count 2026-12-23: 3087 with GD4 Phase 1 (the fixed-list dropdowns, the
# registry loader and the page checker), pinned to honuware 6a252e5 (Linux); floor
# raised to 3077.
# Actual count 2026-12-23: 4407 with EV7 Phase 1, PL5 Phase 3 and GD4 Phase 1
# merged together (Linux); floor raised to 4397.

set -euo pipefail

case "${1:-}" in
    -h|--help)
        awk 'NR == 1 { next } /^#/ { sub(/^# ?/, ""); print; next } { exit }' "$0"
        exit 0
        ;;
esac

SCRIPT_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
# shellcheck source=build_common.sh
. "$SCRIPT_DIR/build_common.sh"

# The honuware component suite alone clears ~1000 even before CommunityFinder grows
# its own tests, so this floor is safe from the first build. BUMP it as app tests
# accumulate; never lower it to make a broken endpoint anchor pass -- a silent drop
# in the count (routes/tests vanishing at -O2 while the exit code stays 0) is
# exactly what it guards.
MIN_EXPECTED_TESTS=${MIN_EXPECTED_TESTS:-4397}

cf_build communityfinder_tests

TEST_BIN="$BUILD_DIR/test/communityfinder_tests"
if [ ! -x "$TEST_BIN" ]; then
    # Locate it rather than hardcode a path a CMake reorg could invalidate.
    TEST_BIN=$(find "$BUILD_DIR" -name communityfinder_tests -type f -perm -u+x | head -n 1)
fi
if [ -z "$TEST_BIN" ] || [ ! -x "$TEST_BIN" ]; then
    echo "ERROR: communityfinder_tests binary not found under $BUILD_DIR" >&2
    exit 1
fi

# Run from the build dir: the build copies certs/cacert.pem to
# ${CMAKE_BINARY_DIR}/certs and the real HTTP client resolves it at the
# CWD-relative "certs/cacert.pem".
cd "$BUILD_DIR"

echo "[communityfinder] running tests: $TEST_BIN"
"$TEST_BIN" "$@" 2>&1 | tee test-output.txt

if [ "$#" -ne 0 ]; then
    echo "[communityfinder] filtered run -- skipping the test-count floor."
    exit 0
fi

count=$(sed -n 's/^\[==========\] Running \([0-9][0-9]*\) test.*/\1/p' \
        test-output.txt | head -n 1)

if [ -z "$count" ]; then
    echo "ERROR: could not parse a test count from the runner output." >&2
    exit 1
fi

echo "[communityfinder] tests executed: $count (floor: $MIN_EXPECTED_TESTS)"

if [ "$count" -lt "$MIN_EXPECTED_TESTS" ]; then
    echo "ERROR: only $count tests ran, expected >= $MIN_EXPECTED_TESTS." >&2
    echo "       The suite did not fully link -- see this script's comment." >&2
    exit 1
fi

echo "[communityfinder] OK"
