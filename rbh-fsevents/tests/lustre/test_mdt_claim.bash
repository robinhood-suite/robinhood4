#!/usr/bin/env bash

# This file is part of RobinHood
# Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
#                    alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

test_dir=$(dirname $(readlink -e $0))
. $test_dir/../../../utils/tests/framework.bash
. $test_dir/lustre_utils.bash

################################################################################
#                                    TESTS                                     #
################################################################################

# The index 'lfs mdts' reports for the given MDT device name
mdt_index()
{
    lfs mdts "$LUSTRE_DIR" |
        awk -v name="$1" '$2 == name "_UUID" { sub(/:$/, "", $1); print $1 }'
}

test_mdt_claim()
{
    load_mdts

    # Checking that two concurrent claims do not get the same MDT obviously
    # requires two MDTs
    if [[ ${#MDT_NAMES[@]} -lt 2 ]]; then
        skip "the test filesystem needs at least 2 MDTs to claim two" \
             "different MDTs"
    fi

    local claims="$PWD/claims"
    mkdir "$claims"

    # The claims run in subshells, as acquire_mdt exits the calling shell
    # on error and skip, and they hold their MDT until the end of their
    # subshell, so that the two claims do overlap. They poll their owner
    # rather than $PPID, which a subshell inherits from the shell that
    # forked it, and which thus names the test runner: if the test exits
    # before killing them, they release their MDT when it dies.
    local owner=$BASHPID

    ( acquire_mdt
      echo "$LUSTRE_MDT $LUSTRE_MDT_INDEX" >"$claims/first"
      while kill -0 $owner 2>/dev/null; do sleep 1; done ) &
    local first=$!

    ( acquire_mdt
      echo "$LUSTRE_MDT $LUSTRE_MDT_INDEX" >"$claims/second"
      while kill -0 $owner 2>/dev/null; do sleep 1; done ) &
    local second=$!

    local deadline=$((SECONDS + MDT_ACQUIRE_TIMEOUT))
    while [ ! -s "$claims/first" ] || [ ! -s "$claims/second" ]; do
        if ! kill -0 $first 2>/dev/null || ! kill -0 $second 2>/dev/null; then
            error "a concurrent claim failed before two MDTs were claimed"
        fi

        if (( SECONDS >= deadline )); then
            error "failed to claim two MDTs within ${MDT_ACQUIRE_TIMEOUT}s"
        fi

        sleep 1
    done

    local claim name index reported
    for claim in first second; do
        read -r name index <"$claims/$claim"
        reported="$(mdt_index "$name")"
        [[ "$index" == "$reported" ]] ||
            error "the index of the MDT '$name' should be '$reported'," \
                  "got '$index'"
    done

    name="$(cut -d' ' -f1 "$claims/first")"
    [[ "$name" != "$(cut -d' ' -f1 "$claims/second")" ]] ||
        error "two concurrent claims should not get the same MDT:" \
              "both got '$name'"

    kill $first $second
    wait $first $second 2>/dev/null || true
}

################################################################################
#                                     MAIN                                     #
################################################################################

declare -a tests=(test_mdt_claim)

LUSTRE_DIR=/mnt/lustre/

run_tests "${tests[@]}"
