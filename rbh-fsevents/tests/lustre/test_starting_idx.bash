#!/usr/bin/env bash

# This file is part of RobinHood
# Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
#                    alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

test_dir=$(dirname $(readlink -e $0))
. $test_dir/../../../utils/tests/framework.bash
. $test_dir/lustre_utils.bash

################################################################################
#                                    TESTS                                     #
################################################################################

test_save_idx()
{
    local entry="test_entry"

    touch $entry

    local last_changelog=$(lfs changelog $LUSTRE_MDT | tail -n 1 |
                           cut -d' ' -f1)

    invoke_rbh-fsevents

    local fsevents_source_idx=$(do_db fsevents "$testdb" "$LUSTRE_MDT")

    if [[ $fsevents_source_idx != $last_changelog ]]; then
        error "Fsevents source index should be $last_changelog, got $fsevents_source_idx"
    fi
}

test_save_idx_with_error()
{
    touch entry
    touch entry2
    touch entry3
    rm entry2

    # Enriching of second batch (entry2) will failed because entry2 is already
    # deleted.
    rbh_fsevents -b 2 --no-skip -e rbh:lustre:"$LUSTRE_DIR" \
        src:lustre:"$LUSTRE_MDT"?ack-user="$userid" "rbh:$db:$testdb" &&
        error "Should have failed"

    local fsevents_source_idx=$(do_db fsevents "$testdb" "$LUSTRE_MDT")
    local first_changelog=$(lfs changelog $LUSTRE_MDT | head -n 1 |
                            cut -d' ' -f1)

    if [[ $fsevents_source_idx != $(($first_changelog - 1)) ]]; then
        error "Fsevents source index should be $(($first_changelog - 1)), got" \
              "$fsevents_source_idx"
    fi
}

test_save_idx_multiple_mdt()
{
    local entry="test_entry"
    local userid2=$(start_changelogs lustre-MDT0001)

    lfs mkdir --mdt-index 0 "mdt0"
    touch "mdt0/$entry"

    lfs mkdir --mdt-index 1 "mdt1"
    touch "mdt1/$entry"

    local last_changelog=$(lfs changelog $LUSTRE_MDT | tail -n 1 |
                           cut -d' ' -f1)
    local last_changelog2=$(lfs changelog lustre-MDT0001 | tail -n 1 |
                           cut -d' ' -f1)

    invoke_rbh-fsevents
    rbh_fsevents --enrich rbh:lustre:"$LUSTRE_DIR" \
        src:lustre:lustre-MDT0001?ack-user="$userid2" "rbh:$db:$testdb"

    stop_changelogs lustre-MDT0001 $userid2

    local fsevents_source_idx=$(do_db fsevents "$testdb" "$LUSTRE_MDT")
    local fsevents_source_idx2=$(do_db fsevents "$testdb" "lustre-MDT0001")

    if [[ $fsevents_source_idx != $last_changelog ]]; then
        error "Fsevents source index for $LUSTRE_MDT should be $last_changelog"
    fi

    if [[ $fsevents_source_idx2 != $last_changelog2 ]]; then
        error "Fsevents source index for lustre-MDT0001 " \
              "should be $last_changelog2"
    fi
}

test_start_idx()
{
    local entry="test_entry"
    local entry2="test_entry2"
    local userid2=$(start_changelogs $LUSTRE_MDT)

    touch $entry

    local last_changelog=$(lfs changelog $LUSTRE_MDT | tail -n 1 |
                           cut -d' ' -f1)

    invoke_rbh-fsevents

    local fsevents_source_idx=$(do_db fsevents "$testdb" "$LUSTRE_MDT")
    if [[ $fsevents_source_idx != $last_changelog ]]; then
        stop_changelogs $LUSTRE_MDT $userid2
        error "Fsevents source index for $LUSTRE_MDT should be $last_changelog"
    fi

    # Add another changelog, with 2 users and since only the first has done
    # the acknowledgment, all the changelog are still available.
    # rbh-fsevents should only read the changelog for test_entry2
    touch $entry2

    # Clear all the entries, after rbh-fsevents, we should only have test_entry2
    # in the database
    do_db clear_entries "$testdb"

    last_changelog=$(lfs changelog $LUSTRE_MDT | tail -n 1 | cut -d' ' -f1)

    invoke_rbh-fsevents

    stop_changelogs $LUSTRE_MDT $userid2

    fsevents_source_idx=$(do_db fsevents "$testdb" "$LUSTRE_MDT")
    if [[ $fsevents_source_idx != $last_changelog ]]; then
        error "Fsevents source index for $LUSTRE_MDT should be $last_changelog"
    fi

    local path="$PWD"
    path="${path#/mnt/lustre}"
    rbh_find rbh:$db:$testdb | sort | difflines "$path/test_entry2"
}

test_given_idx()
{
    local entry="test_entry"
    local entry2="test_entry2"

    touch $entry
    local entry_fid="$(lfs path2fid $entry)"
    touch $entry2
    local entry2_fid="$(lfs path2fid $entry2)"

    local first_entry2_changelog="$(lfs changelog $LUSTRE_MDT |
                                    grep $entry2_fid | head -n 1 |
                                    cut -d' ' -f1)"

    ! rbh_fsevents --enrich rbh:lustre:"$LUSTRE_DIR" \
        src:lustre:"$LUSTRE_MDT"?ack-user=$userid \
        --index -3 "rbh:$db:$testdb"

    rbh_fsevents --enrich rbh:lustre:"$LUSTRE_DIR" \
        src:lustre:"$LUSTRE_MDT"?ack-user=$userid \
        --index $first_entry2_changelog "rbh:$db:$testdb"

    # '$entry' should have been skipped as we started reading changelogs after
    # its creation
    ! find_attribute "\"ns.name\": \"$entry\""
    find_attribute "\"ns.name\": \"$entry2\""
}

################################################################################
#                                     MAIN                                     #
################################################################################

declare -a tests=(test_save_idx test_save_idx_with_error
                  test_save_idx_multiple_mdt test_start_idx
                  test_given_idx)

LUSTRE_DIR=/mnt/lustre/
cd "$LUSTRE_DIR"

acquire_all_mdts

LUSTRE_MDT=lustre-MDT0000
userid="$(start_changelogs "$LUSTRE_MDT")"

tmpdir=$(mktemp --directory --tmpdir=$LUSTRE_DIR)
lfs setdirstripe -D -i 0 $tmpdir
trap -- "rm -rf '$tmpdir'; stop_changelogs '$LUSTRE_MDT' '$userid'" EXIT
cd "$tmpdir"

sub_setup=lustre_setup
sub_teardown=lustre_teardown
run_tests "${tests[@]}"
