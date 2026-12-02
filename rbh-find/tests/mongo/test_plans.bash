#!/usr/bin/env bash

# This file is part of RobinHood
# Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
#                    alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

test_dir=$(dirname $(readlink -e $0))
. $test_dir/../../../utils/tests/framework.bash
. $test_dir/../../../utils/tests/mongo.bash

################################################################################
#                                    TESTS                                     #
################################################################################

test_plans()
{
    local file="foo"
    local other="bar"
    local uid="$(id -u)"

    touch $file $other
    ln $file $file.2

    rbh_sync "rbh:posix:." "rbh:mongo:$testdb"

    # No robinhood tool creates secondary indexes: one is needed per field
    # filtered on below.
    mongo "$testdb" --eval 'db.entries.createIndex({ "ns.name": 1 });
                            db.entries.createIndex({ "statx.uid": 1 });' \
        > /dev/null

    # A positive test on an ns field gets its $match copied before the
    # $unwind: the index is used.
    check_plan rbh_find '$match' IXSCAN -name $file
    # A negation on an ns field must not be copied before the $unwind: no
    # index.
    check_plan rbh_find '$unwind' COLLSCAN -not -name $file
    # A negation inside an AND makes the whole filter unsafe: no copy
    # either.
    check_plan rbh_find '$unwind' COLLSCAN -name $other -not -name $file
    # A test on any other field is an exact duplicate: the index is used.
    check_plan rbh_find '$match' IXSCAN -uid $uid

    # The copy must not change the results: the $match after the $unwind
    # keeps only the "foo" element of the hardlinked file, and a negation
    # must not drop its "foo.2" element.
    rbh_find "rbh:mongo:$testdb" -name $file | sort | difflines "/$file"
    rbh_find "rbh:mongo:$testdb" -not -name $file | sort |
        difflines "/" "/$other" "/$file.2"
    rbh_find "rbh:mongo:$testdb" -name $other -not -name $file | sort |
        difflines "/$other"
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
