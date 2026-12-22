#!/usr/bin/env bash

# This file is part of RobinHood
# Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
#                    alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

test_dir=$(dirname $(readlink -e $0))
. $test_dir/../../../utils/tests/framework.bash
. $test_dir/s3_utils.bash

bucket=test-s3-bucket
bucket2=test-s3-bucket2

################################################################################
#                                    TESTS                                     #
################################################################################

test_name()
{
    rbh_find "rbh:$db:$testdb" -name "obj1" | sort |
        difflines "$bucket/obj1"
    rbh_find "rbh:$db:$testdb" -name "obj*" | sort |
        difflines "$bucket/obj1" "$bucket/obj2"
    rbh_find "rbh:$db:$testdb" -name "object" | sort | difflines
}

test_size()
{
    rbh_find "rbh:$db:$testdb" -size 1k | sort | difflines "$bucket/1K"
    rbh_find "rbh:$db:$testdb" -size +1k | sort | difflines "$bucket/1K+1"
    rbh_find "rbh:$db:$testdb" -size -1k | sort |
        difflines "$bucket/empty" "$bucket/fileA" "$bucket/obj1" \
                  "$bucket/obj2" "$bucket2/fileB"
}

test_bucket()
{
    rbh_find "rbh:$db:$testdb" -bucket "$bucket" | sort |
        difflines "$bucket/1K" "$bucket/1K+1" "$bucket/empty" \
                  "$bucket/fileA" "$bucket/obj1" "$bucket/obj2"
    rbh_find "rbh:$db:$testdb" -bucket "not-a-bucket" | sort | difflines
    rbh_find "rbh:$db:$testdb" -bucket "$bucket*" | sort |
        difflines "$bucket/1K" "$bucket/1K+1" "$bucket/empty" \
                  "$bucket/fileA" "$bucket/obj1" "$bucket/obj2" \
                  "$bucket2/fileB"
}

################################################################################
#                                     MAIN                                     #
################################################################################

mongo_only_test

declare -a tests=(test_name test_size test_bucket)

minio_teardown()
{
    mc rb --force --dangerous local/$bucket 2>/dev/null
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

    touch obj1 obj2 empty fileA fileB
    truncate --size 1K 1K
    truncate --size 1025 1K+1

    mc mb --ignore-existing local/$bucket
    mc mb --ignore-existing local/$bucket2
    mc cp obj1 obj2 empty 1K 1K+1 fileA local/$bucket/
    mc cp fileB local/$bucket2/
) || exit 1
rm -rf "$fixture_dir"

do_db drop "$SUITE"
rbh_sync "rbh:s3:#$bucket" "rbh:$db:$SUITE"
rbh_sync "rbh:s3:#$bucket2" "rbh:$db:$SUITE"

run_tests ${tests[@]}
