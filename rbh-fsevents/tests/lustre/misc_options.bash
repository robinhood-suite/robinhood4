#!/usr/bin/env bash

# This file is part of RobinHood
# Copyright (C) 2024 Commissariat a l'energie atomique et aux energies
#                    alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

test_dir=$(dirname $(readlink -e $0))
. $test_dir/../../../utils/tests/framework.bash
. $test_dir/lustre_utils.bash

################################################################################
#                                    TESTS                                     #
################################################################################

no_skip()
{
    local file="test_file"

    lfs setstripe -c 1 $file

    local non_enriched_output=$(rbh_fsevents src:lustre:"$LUSTRE_MDT" -)

    rm $file

    echo "$non_enriched_output" |
        rbh_fsevents --no-skip \
        --enrich rbh:lustre:"$LUSTRE_DIR" - - > /dev/null &&
        error "fsevents with an error at enrich and the 'no-skip' flag should have failed"

    echo "$non_enriched_output" |
        rbh_fsevents --enrich rbh:lustre:"$LUSTRE_DIR" - - > /dev/null ||
        error "fsevents with a skipped error at enrich should have succeeded"
}

no_missing_logs()
{
    local file="test_file"

    lfs setstripe -c 1 $file

    local non_enriched_output=$(rbh_fsevents src:lustre:"$LUSTRE_MDT" -)

    rm $file

    echo "$non_enriched_output" |
        rbh_fsevents --enrich rbh:lustre:"$LUSTRE_DIR" \
        - "rbh:$db:$testdb" 2> output.log ||
        error "fsevents with a skipped ESTALE at enrich should have succeeded"

    grep "stale or deleted entry" output.log ||
        error "fsevents with an ESTALE at enrich should have been logged"

    rm output.log

    echo "$non_enriched_output" |
        rbh_fsevents --no-missing-logs --enrich rbh:lustre:"$LUSTRE_DIR" \
        - "rbh:$db:$testdb" 2> output.log ||
        error "fsevents with a skipped ESTALE at enrich should have succeeded"

    grep "stale or deleted entry" output.log &&
        error "fsevents with an ESTALE at enrich and --no-missing-logs shouldn't have been logged"

    return 0
}

# A deleted directory makes open_by_handle_at() fail at enrich: with ENOENT
# if its parent cannot be resolved anymore, or with ESTALE, depending on the
# Lustre and kernel versions.  Either way, it must be skipped.
skip_deleted_dir()
{
    local dir="test_dir"

    mkdir $dir

    local non_enriched_output=$(rbh_fsevents src:lustre:"$LUSTRE_MDT" -)

    rm -rf $dir

    echo "$non_enriched_output" |
        rbh_fsevents --enrich rbh:lustre:"$LUSTRE_DIR" \
        - "rbh:$db:$testdb" 2> output.log ||
        error "fsevents with a deleted directory at enrich should have succeeded"

    grep "stale or deleted entry" output.log ||
        error "a deleted directory should have been skipped"

    grep "Failed to enrich part of entry" output.log &&
        error "a deleted directory should have been skipped, not partially enriched"

    rm output.log

    echo "$non_enriched_output" |
        rbh_fsevents --no-missing-logs --enrich rbh:lustre:"$LUSTRE_DIR" \
        - "rbh:$db:$testdb" 2> output.log ||
        error "fsevents with a deleted directory at enrich should have succeeded"

    grep "stale or deleted entry" output.log &&
        error "a deleted directory shouldn't have been logged with --no-missing-logs"

    rm output.log

    return 0
}

################################################################################
#                                     MAIN                                     #
################################################################################

declare -a tests=(no_skip no_missing_logs skip_deleted_dir)

LUSTRE_DIR=/mnt/lustre/
cd "$LUSTRE_DIR"

acquire_mdt
userid="$(start_changelogs "$LUSTRE_MDT")"

tmpdir=$(mdt_tmpdir)
trap -- "rm -rf '$tmpdir'; stop_changelogs '$LUSTRE_MDT' '$userid'" EXIT
cd "$tmpdir"

sub_setup=lustre_setup
sub_teardown=lustre_teardown
run_tests "${tests[@]}"
