#!/usr/bin/env bash

# This file is part of RobinHood.
# Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
#                    alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

test_dir=$(dirname $(readlink -e $0))
. $test_dir/../../utils/tests/framework.bash

################################################################################
#                                    TESTS                                     #
################################################################################

tests_backend_installed_list()
{
    local output=$(rbh_info --list)
    echo "$output" | grep -q "mongo"
    echo "$output" | grep -q "posix"
    echo "$output" | grep -q "List"
}

tests_mongo_capabilities()
{
    local output=$(rbh_info mongo)
    echo "$output" | grep -q "update"
    echo "$output" | grep -q "filter"
    echo "$output" | grep -q "synchronisation"
    echo "$output" | grep -q "branch"
}

tests_posix_capabilities()
{
    local output=$(rbh_info posix)
    echo "$output" | grep -q "synchronisation"
    echo "$output" | grep -q "branch"
}

tests_mongo_info()
{
    local output=$(rbh_info rbh:$db:$testdb)
    echo "$output" | grep -q "size"
}

tests_not_find_backend_list()
{
    (rbh_info -l | grep -q "find") &&
        error "rbh-info -l must not return anything other than backends"

    return 0
}

tests_not_installed_capabilities()
{
    rbh_info not_a_backend &&
        error "Expected info with an unknown backend to fail"

    return 0
}

tests_library_path_env_not_exist()
{
    if [ ! -z "$LD_LIBRARY_PATH" ]; then
        local TEMP_VAR=$LD_LIBRARY_PATH
        unset LD_LIBRARY_PATH
        tests_backend_installed_list
        export LD_LIBRARY_PATH=$TEMP_VAR
        unset TEMP_VAR
    else
        tests_backend_installed_list
    fi
}

tests_library_path_env_invalid()
{
    if [ ! -z "$LD_LIBRARY_PATH" ]; then
        local TEMP_VAR=$LD_LIBRARY_PATH
    fi

    export LD_LIBRARY_PATH="/home/username/none:/tmp/none:/usr"
    tests_backend_installed_list
    export LD_LIBRARY_PATH="text.txt"
    tests_backend_installed_list

    if [ ! -z "$TEMP_VAR" ]; then
        export LD_LIBRARY_PATH=$TEMP_VAR
        unset TEMP_VAR
    fi
}

tests_library_path_correctly_set()
{
    export LD_LIBRARY_PATH="${LD_LIBRARY_PATH}:/usr/lib64"

    local output=$(rbh_info mongo)
    if echo "$output" | grep -q "Capabilities of mongo:"; then
        echo "Mongo backend imported successfully as expected"
    else
        error "Mongo backend import failed: Expected 'Capabilities of mongo:'
            but got: $output"
    fi
}

# Paths of the libraries tests_mongo_backend_detection relocates, for its
# teardown to restore them on any exit path.
mongo_plugin_dir=
mongo_non_standard_path=

tests_mongo_backend_detection_teardown()
{
    # Restore the build tree's mongo plugin, and the installed ones the
    # subtest hid to check that they are not found in the default paths.
    if [ -d "$mongo_non_standard_path" ]; then
        mv "$mongo_non_standard_path"/* "$mongo_plugin_dir"
        rmdir "$mongo_non_standard_path"
    fi

    test -f /tmp/librbh-mongo.so.lib &&
        mv /tmp/librbh-mongo.so.lib /usr/lib/librbh-mongo.so
    test -f /tmp/librbh-mongo.so.1.lib &&
        mv /tmp/librbh-mongo.so.1.lib /usr/lib/librbh-mongo.so.1
    test -f /tmp/librbh-mongo.so.lib64 &&
        mv /tmp/librbh-mongo.so.lib64 /usr/lib64/librbh-mongo.so
    test -f /tmp/librbh-mongo.so.1.lib64 &&
        mv /tmp/librbh-mongo.so.1.lib64 /usr/lib64/librbh-mongo.so.1
}

tests_mongo_backend_detection()
{
    local mongo_plugin="$(find "$MESON_BUILDDIR" -name librbh-mongo.so |
        head -n 1)"

    # With an unbuilt build tree (eg when the tests run against installed
    # RPMs), the only librbh-mongo.so to be found is a dangling symlink:
    # there is no built plugin to relocate and detect.
    if [ ! -e "$mongo_plugin" ]; then
        skip "no built mongo plugin to relocate"
    fi

    mongo_plugin_dir="$(dirname "$mongo_plugin")"
    mongo_non_standard_path="$PWD/non_standard"

    mkdir -p $mongo_non_standard_path

    test -f /usr/lib/librbh-mongo.so &&
        mv /usr/lib/librbh-mongo.so /tmp/librbh-mongo.so.lib
    test -f /usr/lib/librbh-mongo.so.1 &&
        mv /usr/lib/librbh-mongo.so.1 /tmp/librbh-mongo.so.1.lib
    test -f /usr/lib64/librbh-mongo.so &&
        mv /usr/lib64/librbh-mongo.so /tmp/librbh-mongo.so.lib64
    test -f /usr/lib64/librbh-mongo.so.1 &&
        mv /usr/lib64/librbh-mongo.so.1 /tmp/librbh-mongo.so.1.lib64

    mv $mongo_plugin_dir/* $mongo_non_standard_path

    local output

    unset LD_LIBRARY_PATH
    output=$(rbh_info mongo 2>&1 || true)

    if echo "$output" | grep -q "Failed to import plugin 'mongo'"; then
        echo "Mongo backend correctly not imported as expected"
    else
        error "Mongo backend was unexpectedly detected in default paths"
    fi

    export LD_LIBRARY_PATH=$mongo_non_standard_path
    output=$(rbh_info mongo 2>&1 || true)

    if echo "$output" | grep -q "Capabilities of mongo"; then
        echo "Mongo backend imported successfully from non-standard path"
    else
        error "Mongo backend import failed from non-standard path: $output"
    fi
}

################################################################################
#                                     MAIN                                     #
################################################################################

declare -a tests=(tests_backend_installed_list tests_mongo_capabilities
                  tests_posix_capabilities tests_not_installed_capabilities
                  tests_not_find_backend_list tests_library_path_correctly_set
                  tests_mongo_backend_detection)
                  # tests_library_path_env_not_exist
                  # tests_library_path_env_invalid)

tmpdir=$(mktemp --directory)
trap -- "rm -rf '$tmpdir'" EXIT
cd "$tmpdir"

sub_teardown=tests_mongo_backend_detection_teardown

run_tests ${tests[@]}
