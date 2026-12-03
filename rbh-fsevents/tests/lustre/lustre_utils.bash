#!/usr/bin/env bash

# This file is part of RobinHood.
# Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
#                    alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

. "$(dirname "${BASH_SOURCE[0]}")/../../../utils/tests/verify_utils.bash"

################################################################################
#                                DATABASE UTILS                                #
################################################################################


invoke_rbh-fsevents()
{
    rbh_fsevents --enrich rbh:lustre:"$LUSTRE_DIR" \
        src:lustre:"$LUSTRE_MDT"?ack-user=$userid "rbh:$db:$testdb"
}

invoke_rbh-fsevents_no_ack()
{
    rbh_fsevents --enrich rbh:lustre:"$LUSTRE_DIR" \
        src:lustre:"$LUSTRE_MDT" "rbh:$db:$testdb"
}

################################################################################
#                                MDT ALLOCATION                                #
################################################################################

# Time after which claiming an MDT, or all of them at once, fails.
# Claiming a single MDT only waits when more tests run concurrently than
# there are MDTs on the test filesystem, which does not happen when the
# tests are run with '--num-processes' set to the number of MDTs; claiming
# them all waits for every other test to release its own.
MDT_ACQUIRE_TIMEOUT=480

# One lock file per MDT of the test filesystem: the test holding the lock of
# an MDT is the only one allowed to use it, which guarantees that no two
# tests read the changelogs of the same MDT at the same time.
MDT_LOCK_DIR=/tmp/robinhood-lustre-tests

# MDT device names of the test filesystem, in MDT index order, as listed by
# 'lfs mdts'
declare -a MDT_NAMES

# File descriptors of the MDT lock files; they stay open, holding their
# locks, until the end of the test script
declare -A MDT_LOCK_FDS

load_mdts()
{
    # 'lfs mdts' lists the MDTs of the filesystem of the given path, under
    # a "MDTS:" header, one per line as "<index>: <fsname>-MDT<index>_UUID
    # <status>"; only keep the device names, as expected by the other lustre
    # tools. The path is needed: without it, 'lfs mdts' lists the MDTs of
    # every mounted lustre filesystem.
    mapfile -t MDT_NAMES < <(lfs mdts "$LUSTRE_DIR" |
                             grep -oE '[[:alnum:]_.-]+-MDT[0-9]+')

    if [[ ${#MDT_NAMES[@]} -eq 0 ]]; then
        error "no MDT found in the output of 'lfs mdts'"
    fi
}

open_mdt_locks()
{
    local name

    mkdir -p "$MDT_LOCK_DIR"

    for name in "${MDT_NAMES[@]}"; do
        [ -n "${MDT_LOCK_FDS[$name]}" ] && continue

        local fd
        exec {fd}>"$MDT_LOCK_DIR/$name.lock" ||
            error "failed to open the MDT lock file" \
                  "'$MDT_LOCK_DIR/$name.lock'"
        MDT_LOCK_FDS[$name]=$fd
    done
}

# Whether the staging directory of every MDT of the test filesystem exists
staging_dirs_exist()
{
    local name index

    for name in "${MDT_NAMES[@]}"; do
        index=$((10#${name##*-MDT}))
        [ -d "$LUSTRE_DIR/.rbh_tests_mdt$index" ] || return 1
    done
}

# Make the staging directory of every MDT of the test filesystem exist.
# Their creation is recorded on the changelog of the MDT of their parent
# directory (the root of the filesystem), not on the MDT they are created
# on, so they must not be created while another test reads the changelogs:
# only the test that holds every MDT lock at once creates them (no test
# runs on any MDT then); the other tests retry until the directories
# exist, so that a failed creation is retried by another one.
ensure_staging_dirs()
{
    local name index staging
    local -a locked
    local deadline=$((SECONDS + MDT_ACQUIRE_TIMEOUT))

    while :; do
        staging_dirs_exist && return 0

        # Try to hold every MDT lock at once, to be the test that creates
        # the staging directories; back off on the first already-claimed
        # MDT
        locked=()
        for name in "${MDT_NAMES[@]}"; do
            flock -n "${MDT_LOCK_FDS[$name]}" || break
            locked+=("$name")
        done

        if [[ ${#locked[@]} -eq ${#MDT_NAMES[@]} ]]; then
            for name in "${MDT_NAMES[@]}"; do
                index=$((10#${name##*-MDT}))
                staging="$LUSTRE_DIR/.rbh_tests_mdt$index"
                [ -d "$staging" ] && continue

                lfs mkdir -i "$index" "$staging" ||
                    error "failed to create the staging directory" \
                          "'$staging' on '$name'"
                lfs setdirstripe -D -i "$index" "$staging" ||
                    error "failed to set the default dirstripe of" \
                          "'$staging'"
            done

            for name in "${MDT_NAMES[@]}"; do
                flock -u "${MDT_LOCK_FDS[$name]}"
            done

            return 0
        fi

        for name in "${locked[@]}"; do
            flock -u "${MDT_LOCK_FDS[$name]}"
        done

        # Another test is creating the staging directories, or has failed
        # to create them: try again
        if (( SECONDS >= deadline )); then
            error "the staging directories were not created within" \
                  "${MDT_ACQUIRE_TIMEOUT}s"
        fi

        sleep 1
    done
}

# Claim an MDT of the test filesystem for the whole duration of the test
# script, and set 'LUSTRE_MDT' to its device name, 'LUSTRE_MDT_INDEX' to its
# index, and 'LUSTRE_STAGING' to a directory of the filesystem located on
# that MDT, in which the test should create its own directories so that all
# the changelog records it generates land on the claimed MDT. Entries created
# with the usual filesystem calls stay on the MDT of their parent directory,
# but 'lfs mkdir' without an explicit index may place the new directory on
# any MDT of the filesystem: always pass it '-i $LUSTRE_MDT_INDEX'.
#
# The claim is an exclusive lock on the MDT's lock file, only released when
# the script exits. The MDTs are tried one after the other, so claiming only
# waits when every MDT is already claimed by another test. Tests that meson
# runs one at a time pass 'serial' as first argument: they cannot queue on
# the MDTs, so the test filesystem does not need a spare MDT for them.
acquire_mdt()
{
    local serial="$1"
    local name

    load_mdts

    # Isolating a test on its own MDT requires a spare MDT, otherwise all
    # the tests would end up queued on the only one available
    if [[ ${#MDT_NAMES[@]} -lt 2 && "$serial" != "serial" ]]; then
        skip "the test filesystem needs at least 2 MDTs for the tests to" \
             "run in parallel"
    fi

    open_mdt_locks
    ensure_staging_dirs

    local deadline=$((SECONDS + MDT_ACQUIRE_TIMEOUT))
    while :; do
        for name in "${MDT_NAMES[@]}"; do
            flock -n "${MDT_LOCK_FDS[$name]}" || continue

            LUSTRE_MDT=$name
            LUSTRE_MDT_INDEX=$((10#${name##*-MDT}))
            LUSTRE_STAGING="$LUSTRE_DIR/.rbh_tests_mdt$LUSTRE_MDT_INDEX"

            return 0
        done

        if (( SECONDS >= deadline )); then
            error "failed to claim an MDT within ${MDT_ACQUIRE_TIMEOUT}s"
        fi

        sleep 1
    done
}

# Create a temporary directory on the MDT claimed by acquire_mdt, for the
# test to run in; the caller is responsible for removing it.
mdt_tmpdir()
{
    local dir

    dir=$(mktemp --directory --tmpdir="$LUSTRE_STAGING")
    lfs setdirstripe -D -i "$LUSTRE_MDT_INDEX" "$dir"

    echo "$dir"
}

# Claim every MDT of the test filesystem, for the tests that operate on
# several MDTs at once (cross-MDT operations, several changelog streams) and
# can thus not be isolated on a single one. Waits for all the MDTs to be
# free, so these tests never run at the same time as any other test, and
# fails if they are not all free within MDT_ACQUIRE_TIMEOUT.
acquire_all_mdts()
{
    local name
    local deadline=$((SECONDS + MDT_ACQUIRE_TIMEOUT))

    load_mdts
    open_mdt_locks

    for name in "${MDT_NAMES[@]}"; do
        until flock -w 1 "${MDT_LOCK_FDS[$name]}"; do
            if (( SECONDS >= deadline )); then
                error "failed to claim every MDT within" \
                      "${MDT_ACQUIRE_TIMEOUT}s"
            fi
        done
    done
}

################################################################################
#                                 LUSTRE UTILS                                 #
################################################################################

hsm_release_file()
{
    local file="$1"

    lfs hsm_release "$file"

    while ! lfs hsm_state "$file" | grep "released"; do
        sleep 0.5
    done
}

hsm_restore_file()
{
    local file="$1"

    lfs hsm_restore "$file"

    while lfs hsm_state "$file" | grep "released"; do
        sleep 0.5
    done
}

hsm_remove_file()
{
    local file="$1"

    lfs hsm_remove "$file"

    while lfs hsm_state "$file" | grep "archived"; do
        sleep 0.5
    done
}

get_hsm_state()
{
    # retrieve the hsm status which is in-between parentheses
    local state=$(lfs hsm_state "$1" | cut -d '(' -f2 | cut -d ')' -f1)
    # the hsm status is written in hexa, so remove the first two characters (0x)
    state=$(echo "${state:2}")
    # bc only understands uppercase hexadecimals, but hsm state only returns
    # lowercase, so we use some bashism to uppercase the whole string, and then
    # convert the hexa to decimal
    echo "ibase=16; ${state^^}" | bc
}

start_changelogs()
{
    local mdt="$1"

    echo "$(lctl --device "$mdt" changelog_register | cut -d "'" -f2)"
}

clear_changelogs()
{
    local mdt="$1"
    local user="$2"

    lfs changelog_clear "$mdt" "$user" 0
}

stop_changelogs()
{
    local mdt="$1"
    local user="$2"

    lctl --device "$mdt" changelog_deregister "$user"
}

lustre_setup()
{
    clear_changelogs "$LUSTRE_MDT" "$userid"
}

lustre_teardown()
{
    clear_changelogs "$LUSTRE_MDT" "$userid"
}
