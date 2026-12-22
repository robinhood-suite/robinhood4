#!/usr/bin/env bash

# This file is part of RobinHood
# Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
#                    alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

test_dir=$(dirname $(readlink -e $0))
. $test_dir/../../../utils/tests/framework.bash
. $test_dir/s3_utils.bash

################################################################################
#                                    TESTS                                     #
################################################################################

test_delete()
{
    mc mb --ignore-existing local/$bucket
    touch to_delete
    touch do_not_delete

    mc cp to_delete do_not_delete local/$bucket/

    rbh_sync "rbh:s3:#$bucket" "rbh:$db:$testdb"
    rbh_find "rbh:$db:$testdb" -name to_delete -delete

    local output=$(mc ls local/$bucket)
    if ! grep -qw do_not_delete <<< "$output"; then
        error "Object 'do_not_delete' should not have been deleted"
    fi

    if grep -qw to_delete <<< "$output"; then
        error "Object 'to_delete' should have been deleted"
    fi
}

################################################################################
#                                     MAIN                                     #
################################################################################

mongo_only_test

bucket=test-actions-bucket

minio_teardown()
{
    mc rb --force --dangerous local/$bucket 2>/dev/null
}

declare -a tests=(test_delete)

trap -- "minio_teardown" EXIT

sub_teardown=minio_teardown
minio_setup
run_tests ${tests[@]}
