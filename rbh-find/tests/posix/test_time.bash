#!/usr/bin/env bash

# This file is part of RobinHood
# Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
#                    alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

test_dir=$(dirname $(readlink -e $0))
. $test_dir/../../../utils/tests/framework.bash

################################################################################
#                                    TESTS                                     #
################################################################################

test_generic_a_m_time()
{
    touch fileA
    touch -d "5 $1 ago" fileB
    touch -d "10 $1 ago" fileC

    sleep 1

    rbh_sync "rbh:posix:." "rbh:$db:$testdb"

    rbh_find "rbh:$db:$testdb" "$2" 0 | sort |
        difflines "/" "/fileA"
    rbh_find "rbh:$db:$testdb" "$2" 1 | sort |
        difflines
    rbh_find "rbh:$db:$testdb" "$2" +2 | sort |
        difflines "/fileB" "/fileC"
    rbh_find "rbh:$db:$testdb" "$2" 6 | sort |
        difflines
    rbh_find "rbh:$db:$testdb" "$2" -6 | sort |
        difflines "/" "/fileA" "/fileB"
}

test_a_m_time()
{
    test_generic_a_m_time "minutes" "-amin"
    test_generic_a_m_time "minutes" "-mmin"
    test_generic_a_m_time "days" "-atime"
    test_generic_a_m_time "days" "-mtime"
}

test_generic_b_c_time()
{
    # Unfortunately there is no way to change the "birth" and "change" time,
    # so there's not much to test
    touch filetest

    sleep 1

    rbh_sync "rbh:posix:." "rbh:$db:$testdb"

    rbh_find "rbh:$db:$testdb" "$1" 0 | sort |
        difflines "/" "/filetest"
    rbh_find "rbh:$db:$testdb" "$1" 1 | sort |
        difflines
    # Like find(1), "+0" means at least one whole unit old
    rbh_find "rbh:$db:$testdb" "$1" +0 | sort |
        difflines
    rbh_find "rbh:$db:$testdb" "$1" +2 | sort |
        difflines
    rbh_find "rbh:$db:$testdb" "$1" -3 | sort |
        difflines  "/" "/filetest"

}

test_b_c_time()
{
    test_generic_b_c_time "-bmin"
    test_generic_b_c_time "-btime"
    test_generic_b_c_time "-cmin"
    test_generic_b_c_time "-ctime"
}

test_generic_time_boundaries()
{
    local unit=$1
    local predicate=$2
    local now=$(date +%s)

    # Same expectations as find(1), which discards the remainder of the age:
    # fileA is 2.5 units old, it is "2 units old";
    # fileB is 1.5 units old, it is "1 unit old".
    touch -d "@$((now - 2 * unit - unit / 2))" fileA
    touch -d "@$((now - unit - unit / 2))" fileB

    rbh_sync "rbh:posix:." "rbh:$db:$testdb"

    rbh_find "rbh:$db:$testdb" -type f "$predicate" +2 | sort |
        difflines
    rbh_find "rbh:$db:$testdb" -type f "$predicate" +1 | sort |
        difflines "/fileA"
    rbh_find "rbh:$db:$testdb" -type f "$predicate" +0 | sort |
        difflines "/fileA" "/fileB"
    rbh_find "rbh:$db:$testdb" -type f "$predicate" 2 | sort |
        difflines "/fileA"
    rbh_find "rbh:$db:$testdb" -type f "$predicate" 1 | sort |
        difflines "/fileB"
    rbh_find "rbh:$db:$testdb" -type f "$predicate" -2 | sort |
        difflines "/fileB"
    rbh_find "rbh:$db:$testdb" -type f "$predicate" -1 | sort |
        difflines
}

test_time_boundaries()
{
    test_generic_time_boundaries 60 "-amin"
    test_generic_time_boundaries 60 "-mmin"
    test_generic_time_boundaries 86400 "-atime"
    test_generic_time_boundaries 86400 "-mtime"
}

################################################################################
#                                     MAIN                                     #
################################################################################

declare -a tests=(test_a_m_time test_b_c_time test_time_boundaries)

tmpdir=$(mktemp --directory)
trap -- "rm -rf '$tmpdir'" EXIT
cd "$tmpdir"

run_tests ${tests[@]}
