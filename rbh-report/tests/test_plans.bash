#!/usr/bin/env bash

# This file is part of RobinHood
# Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
#                    alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

test_dir=$(dirname $(readlink -e $0))
. $test_dir/../../utils/tests/framework.bash
. $test_dir/../../utils/tests/mongo.bash

################################################################################
#                                    TESTS                                     #
################################################################################

test_plans()
{
    local uid="$(id -u)"

    truncate --size=1M foo

    rbh_sync "rbh:posix:." "rbh:mongo:$testdb"

    local root_size="$(stat -c %s .)"

    # No robinhood tool creates secondary indexes: one is needed per field
    # filtered on below.
    mongo "$testdb" --eval 'db.entries.createIndex({ "statx.uid": 1 });' \
        > /dev/null

    # A group request gets its filter copied before the $unwind: the
    # index is used.
    check_plan rbh_report '$match' IXSCAN --csv --group-by "statx.uid" \
        --output "sum(statx.size)" -uid $uid

    # The copy must not change the report: the entries of "$uid" are the
    # root directory and the 1M "foo".
    rbh_report "rbh:mongo:$testdb" --csv --group-by "statx.uid" \
        --output "sum(statx.size)" -uid $uid |
        difflines "$uid: $((root_size + 1024 * 1024))"
}

################################################################################
#                                     MAIN                                     #
################################################################################

mongo_only_test
declare -a tests=(test_plans)

tmpdir=$(mktemp --directory)
trap -- "rm -rf '$tmpdir'"  EXIT
cd "$tmpdir"

run_tests ${tests[@]}
