#!/usr/bin/env bash

# This file is part of RobinHood
# Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
#                    alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

################################################################################
#                                  UTILITIES                                   #
################################################################################

# Use BASH_SOURCE[1] as this file will always be sourced by the actual test file
SUITE=${BASH_SOURCE[1]##*/}
SUITE=${SUITE%.*}

MESON_BUILDDIR=$PWD

# The default OFI BTL has a hard coded 1s sleep on MPI_Finalize(). Since
# we do a lot of small MPI jobs, this has a huge impact on the test
# duration. The self BTL does not have this sleep.
export OMPI_MCA_btl=self

# Some tests rely on the output of date and the sorting order of sort.
# Both of these are local dependant. So we fix the local to C.
export LC_ALL=C

# BASH_SOURCE[0] is the relative path to this file.
export RBH_CONFIG_PATH="$(dirname ${BASH_SOURCE[0]})/test_config.yaml"

__db_cmd_path="$(dirname ${BASH_SOURCE[0]})"

__rbh_sync=$(PATH="$PWD/rbh-sync:$PATH" which rbh-sync)
rbh_sync()
{
    if [[ "$WITH_MPI" == "true" ]]; then
        mpirun --allow-run-as-root "$__rbh_sync" "$@"
    else
        "$__rbh_sync" "$@"
    fi
}

__rbh_find=$(PATH="$PWD/rbh-find:$PATH" which rbh-find)
rbh_find()
{
    "$__rbh_find" "$@"
}

__rbh_report=$(PATH="$PWD/rbh-report:$PATH" which rbh-report)
rbh_report()
{
    "$__rbh_report" "$@"
}

__rbh_fsevents=$(PATH="$PWD/rbh-fsevents:$PATH" which rbh-fsevents)
rbh_fsevents()
{
    "$__rbh_fsevents" "$@"
}

__rbh_info=$(PATH="$PWD/rbh-info:$PATH" which rbh-info)
rbh_info()
{
    "$__rbh_info" "$@"
}

__rbh_gc=$(PATH="$PWD/rbh-gc:$PATH" which rbh-gc)
rbh_gc()
{
    "$__rbh_gc" "$@"
}

__rbh_undelete=$(PATH="$PWD/rbh-undelete:$PATH" which rbh-undelete)
rbh_undelete()
{
    "$__rbh_undelete" "$@"
}

__rbh_update_path=$(PATH="$PWD/rbh-update-path:$PATH" which rbh-update-path)
rbh_update_path()
{
    "$__rbh_update_path" "$@"
}

__rbh_stats=$(PATH="$PWD/rbh-stats:$PATH" which rbh-stats)
rbh_stats()
{
    "$__rbh_stats" "$@"
}

# The retention tools are scripts, not compiled binaries: when the build
# tree was compiled (a built rbh-sync lives in it), run the scripts from
# the sources; otherwise run the installed commands (eg the RPM tests run
# against installed RPMs).
if [ -x "$PWD/rbh-sync/rbh-sync" ]; then
    __rbh_update_retention="$PWD/../retention/update-retention/rbh-update-retention.py"
    __rbh_retention="$PWD/../retention/rbh_retention"
else
    __rbh_update_retention=$(which rbh-update-retention)
    __rbh_retention=$(which rbh-retention)
fi

__update_retention_PATH+="$PWD/rbh-sync:"
__update_retention_PATH+="$PWD/rbh-fsevents:"
__update_retention_PATH+="$PWD/rbh-find:"
__update_retention_PATH+="$PWD/rbh-info"

rbh_update_retention()
{
    PATH="$__update_retention_PATH:$PATH" "$__rbh_update_retention" "$@"
}

rbh_retention()
{
    "$__rbh_retention" "$@"
}

function version_code()
{
    eval set -- $(echo $1 | tr "[:punct:]" " ")

    echo -n "$(( (${1:-0} << 16) | (${2:-0} << 8) | ${3:-0} ))"
}

function mongo_version()
{
    local version="$(mongod --version | head -n 1 | cut -d' ' -f3)"
    version_code "${version:1}"
}

error()
{
    >&2 echo "$*"
    exit 1
}

skip()
{
    >&2 echo "$*"
    exit 77
}

join_arr()
{
    local IFS="$1"

    shift
    echo "$*"
}

build_long_array()
{
    local output="$*"
    local arr=($output)

    for i in "${!arr[@]}"; do
        arr[$i]="NumberLong(\"${arr[$i]}\")"
    done

    echo "[$(join_arr ", " ${arr[@]})]"
}

build_string_array()
{
    local output="$*"
    local arr=($output)

    for i in "${!arr[@]}"; do
        if [ -z ${arr[$i]} ]; then
            arr[$i]='""'
        else
            arr[$i]="${arr[$i]}"
        fi
    done

    echo "[$(join_arr ", " ${arr[@]})]"
}

do_db()
{
    "$__db_cmd_path/db_cmd_$db" "$@"
}

count_documents()
{
    do_db count "$testdb" "$@"
}

find_attribute()
{
    do_db find "$testdb" "$@"
}

find_log()
{
    do_db find_log "$testdb" "$@"
}

difflines()
{
    diff -y -W 200 - <([ $# -eq 0 ] && printf '' || printf '%s\n' "$@")
}

archive_file()
{
    local file="$1"
    local count=0
    local max=60

    lfs hsm_archive "$file"

    while ! lfs hsm_state "$file" | awk -F')' '{print $2}' | grep "archived"; do
        sleep 0.5
        (( ++count >= max )) &&
            error "Failed to archive '$file' after $(echo "$count * 0.5" | bc)s"
    done

    return 0
}

get_test_user()
{
    local test_name="$1"

    local user_name="user_$test_name"
    echo "${user_name:0:31}"
}

add_test_user()
{
    local test_user="$1"

    useradd -K MAIL_DIR=/dev/null -lMN $test_user
}

delete_test_user()
{
    local test_user="$1"

    userdel $test_user
}

avg()
{
    IFS=+
    sum="$(echo "$(($*))")"
    output="$(echo "scale=7; $sum / $#" | bc -l)"
    last="${output: -1}"
    output="${output::-1}"
    if (( last >= 5 )); then
        echo "scale=6; $output + 0.000001" | bc -l
    else
        echo "$output"
    fi
}

dump_hsm_state()
{
    echo "HSM states of the test directory:"
    find "$testdir" -exec lfs hsm_state {} \;
}

dump_hsm_actions()
{
    echo "HSM actions:"
    lctl get_param mdt.*.hsm.actions
}

################################################################################
#                                  TESTS FRAMEWORK                             #
################################################################################

setup()
{
    local sub_setup="$1"

    # Create a test directory and `cd` into it
    testdir=$PWD/$SUITE-$test
    mkdir "$testdir"
    cd "$testdir"

    # Create test database's name. Suites that set 'shared_testdb' before
    # calling run_tests share one database, so a fixture only needs to be
    # synced once for all their sub-tests.
    local db_name=$SUITE-$test

    if [[ "$shared_testdb" == true ]]; then
        db_name=$SUITE
    fi

    if [[ $db == sqlite ]]; then
        testdb=/tmp/$db_name.db
    else
        testdb=$db_name
    fi

    # Load MPI
    if [[ "$WITH_MPI" == "true" ]]; then
        module load mpi/openmpi-x86_64
    fi

    eval "$sub_setup"
}

teardown()
{
    local rc=$?

    local errorfile="$1"
    local sub_teardown="$2"

    # Execute the full teardown regardless of errors otherwise, things aren't
    # properly cleaned.
    set +e

    if (( $rc != 0 )); then
        echo "Test directory content:" > "$errorfile"
        find $testdir >> "$errorfile"
        echo "Test DB content:" >> "$errorfile"
        do_db dump "$testdb" >> "$errorfile"
        # Some failures leave little evidence in the logs, especially under
        # MPI where the output of quickly exiting ranks can be lost. The
        # backend info tells whether the command reached the database at all,
        # and the logged stats record how many entries it converted or
        # skipped, so dump them as well to make those failures diagnosable.
        echo "Test DB backend info:" >> "$errorfile"
        do_db dump_info "$testdb" >> "$errorfile"
        echo "Test DB logged stats:" >> "$errorfile"
        do_db dump_stats "$testdb" >> "$errorfile"

        for dump in "${error_dumps[@]}"; do
            "$dump" >> "$errorfile" 2>&1
        done
    fi

    eval "$sub_teardown"

    if [[ "$shared_testdb" != true ]]; then
        local output=$(do_db drop "$testdb" 2>&1)
        if (( $? != 0 )); then
            echo "Failed to drop '$testdb':"
            echo "$output"
        fi
    fi

    if [ "$(type -t $test_teardown)" == "function" ]; then
        $test_teardown
    fi

    # Remove test dir after teardown otherwise cwd is no longer valid and some
    # commands can fail.
    rm -rf "$testdir"

    return $rc
}

mongo_only_test()
{
    if [[ $db != mongo ]]; then
        if (( $# != 0 )); then
            skip "$@"
        else
            skip "this can only works with mongodb"
        fi
    fi
}

db=${RBH_TEST_DB:-mongo}
# Functions printing values to append to the error file on test failure. Test
# scripts can override this array to request extra dumps (eg HSM states).
declare -a error_dumps=()
if "$WITH_MPI"; then
    # SQLite does not support concurrent writers so skip tests.
    mongo_only_test
fi

run_tests()
{
    local fail=0
    local timefile=$(mktemp)
    local errorfile=$(mktemp)
    local all_skipped=true

    for test in "$@"; do
        (
         set -e
         trap -- "teardown $errorfile $sub_teardown" EXIT

         # The time needs to be stored in a file because we can't propagate bash
         # or env variable outside of this subshell.
         date +%s > "$timefile"

         setup "$sub_setup"

         "$test"
        )
        local rc=$?
        local end=$(date +%s)
        local duration=$(( $end - $(cat "$timefile") ))

        if (( rc == 0 )); then
            all_skipped=false
            echo "$test: ✔  (${duration}s)"
        elif (( rc == 77 )); then
            echo "$test: SKIP"
        else
            all_skipped=false
            echo "$test: ✖  (${duration}s)"
            fail=$rc
            >&2 cat "$errorfile"
        fi
    done

    rm "$timefile"
    rm "$errorfile"

    # Mark the whole test as skipped if all the subtests where skipped
    if $all_skipped; then
        return 77
    fi

    return $fail
}
