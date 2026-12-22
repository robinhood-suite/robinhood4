#!/usr/bin/env bash

# This file is part of RobinHood
# Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
#                    alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

test_dir=$(dirname $(readlink -e $0))
. $test_dir/../../../utils/tests/framework.bash
. $test_dir/s3_utils.bash

bucket=test-s3-printf-bucket
bucket1=test-s3-printf-bucket1
bucket2=test-s3-printf-bucket2

################################################################################
#                                    TESTS                                     #
################################################################################

test_filename()
{
    rbh_find "rbh:$db:$testdb" -name obj -printf "%f\n" | sort |
        difflines "obj"
}

test_backend_name()
{
    do_db drop "$other_db"
    do_db drop "${SUITE}2"

    rbh_sync "rbh:s3:#$bucket" "rbh:$db:$other_db"
    rbh_sync "rbh:s3:#$bucket" "rbh:$db:${SUITE}2"

    rbh_find "rbh:$db:$testdb" "rbh:$db:$other_db" "rbh:$db:${SUITE}2" \
        -name obj -printf "%H\n" | sort |
            difflines "rbh:$db:$SUITE" "rbh:$db:$other_db" \
                      "rbh:$db:${SUITE}2"

    do_db drop "$other_db"
    do_db drop "${SUITE}2"
}

test_size()
{
    local s=$(rbh_find "rbh:$db:$testdb" -name obj -printf "%R3s\n")

    if [[ $s != 512 ]]; then
        error "wrong size: $s != 512"
    fi
}

test_id()
{
    local IDA=$(rbh_find "rbh:$db:$testdb" -name objA -printf "%I\n")
    local IDB=$(rbh_find "rbh:$db:$testdb" -name objB -printf "%I\n")

    local countA=$(do_db count "$testdb" '"_id": BinData(0, "'$IDA'")')
    local countB=$(do_db count "$testdb" '"_id": BinData(0, "'$IDB'")')

    if [[ "$countA" != "1" ]]; then
        error "Couldn't find entry with ID '$IDA'"
    fi

    if [[ "$countB" != "1" ]]; then
        error "Couldn't find entry with ID '$IDB'"
    fi
}

test_path()
{
    rbh_find "rbh:$db:$testdb" -name obj -printf "%p\n" | sort |
        difflines "$bucket/obj"
}

test_bucket()
{
    rbh_find "rbh:$db:$testdb" -printf "%R3b\n" | sort |
        difflines "$bucket" "$bucket" "$bucket" "$bucket1" "$bucket2"
}

################################################################################
#                                     MAIN                                     #
################################################################################

mongo_only_test

declare -a tests=(test_filename test_backend_name test_size test_id test_path
                  test_bucket)

other_db=${SUITE}-other

minio_teardown()
{
    mc rb --force --dangerous local/$bucket 2>/dev/null
    mc rb --force --dangerous local/$bucket1 2>/dev/null
    mc rb --force --dangerous local/$bucket2 2>/dev/null
}

# All the sub-tests run their queries against a single fixture, synced once
# into a database shared by the whole suite.
shared_testdb=true

trap -- "minio_teardown; do_db drop $SUITE" EXIT

minio_setup

fixture_dir=$(mktemp --directory)
(
    set -e
    cd "$fixture_dir"

    truncate --size 512 obj
    touch objA objB obj1 obj2

    mc mb --ignore-existing local/$bucket
    mc mb --ignore-existing local/$bucket1
    mc mb --ignore-existing local/$bucket2
    mc cp obj objA objB local/$bucket/
    mc cp obj1 local/$bucket1/
    mc cp obj2 local/$bucket2/
) || exit 1
rm -rf "$fixture_dir"

do_db drop "$SUITE"
rbh_sync "rbh:s3:#$bucket" "rbh:$db:$SUITE"
rbh_sync "rbh:s3:#$bucket1" "rbh:$db:$SUITE"
rbh_sync "rbh:s3:#$bucket2" "rbh:$db:$SUITE"

run_tests ${tests[@]}
