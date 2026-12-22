#!/usr/bin/env bash

# This file is part of RobinHood
# Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
#                    alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

test_dir=$(dirname $(readlink -e $0))
. $test_dir/../../../utils/tests/framework.bash

rbh_sync_s3()
{
    if [[ "$WITH_MPI" == "true" ]]; then
        rbh_sync "rbh:s3-mpi:$1" "$2"
    else
        rbh_sync "rbh:s3:$1" "$2"
    fi
}

minio_setup()
{
    export MC_INSECURE=1
    export MC_HOST_local="https://minioadmin:minioadmin@127.0.0.1:9000"
}

################################################################################
#                                    TESTS                                     #
################################################################################

test_sync_content()
{
    # Cover in a single sync the basic checks that used to each rebuild and
    # resync the same fixture: metadata, size and mtime of an object, and
    # buckets with objects alongside empty ones.
    truncate -s 1025 test_obj
    mc mb local/test-bucket
    mc cp --attr "test_metadata1=test_value1;test_metadata2=test_value2" \
          test_obj local/test-bucket/test_obj
    local length=$(stat -c %s "test_obj")
    rm test_obj

    for i in `seq 1 7`
    do
        mc mb local/test-bucket-$i
    done

    touch test_obj
    for i in `seq 1 5`
    do
        mc cp test_obj local/test-bucket-$i/test_obj_$i
    done

    mc cp test_obj local/test-bucket-3/test_obj_3-

    rbh_sync_s3 "" "rbh:$db:$testdb"

    local filemtime=$(mc stat local/test-bucket/test_obj | grep "Date" | \
                      awk -F" : " '{print $2}' | xargs -I {} date -d "{}" +%s)

    find_attribute '"ns.name":"test_obj"' \
                   '"ns.xattrs.path":"test-bucket/test_obj"' \
                   '"statx.size" : '$length \
                   '"statx.mtime.sec":NumberLong('$filemtime')' \
                   '"xattrs.user_metadata.test_metadata1":"test_value1"' \
                   '"xattrs.user_metadata.test_metadata2":"test_value2"'

    for i in `seq 1 5`
    do
        find_attribute '"ns.name":"test_obj_'$i'"'
    done

    find_attribute '"ns.name":"test_obj_3-"'

    for i in 2 3 4
    do
        find_attribute '"ns.name":"test_obj_'$i'"'
    done
}

test_sync_empty()
{
    rbh_sync_s3 "" "rbh:$db:$testdb"
    local count=$(count_documents)

    if [[ $count -ne 0 ]]; then
        error "Found '$count' entries instead of 0"
    fi
}

test_sync_empty_bucket()
{
    mc mb local/test-bucket

    rbh_sync_s3 "" "rbh:$db:$testdb"
    local count=$(count_documents)

    if [[ $count -ne 0 ]]; then
        error "Found '$count' entries instead of 0"
    fi
}

test_sync_branch()
{
    local bucket_1="test-bucket-1"
    local bucket_2="test-bucket-2"

    local object_1="test-1"
    local object_2="test-2"

    mc mb local/$bucket_1
    mc mb local/$bucket_2
    touch test_obj
    mc cp test_obj local/$bucket_1/$object_1
    mc cp test_obj local/$bucket_2/$object_2

    local output=$(rbh_sync_s3 "#not_a_bucket" "rbh:$db:$testdb" 2>&1)

    if [[ $output != *"specified bucket does not exist"* ]]; then
        error "Branching with invalid bucket name should have failed"
    fi

    rbh_sync_s3 "#$bucket_1" "rbh:$db:$testdb"

    find_attribute '"ns.name":"'$object_1'"' \
                   '"ns.xattrs.path":"'$bucket_1/$object_1'"'
    ! (find_attribute '"ns.xattrs.path":"'$bucket_2/$object_2'"')

    rbh_sync_s3 "#$bucket_2" "rbh:$db:$testdb"

    find_attribute '"ns.name":"'$object_2'"' \
                   '"ns.xattrs.path":"'$bucket_2/$object_2'"'
}

test_sync_valid_uri()
{
    mc mb local/test-bucket
    touch test_obj
    mc cp test_obj local/test-bucket

    rbh_sync "rbh://minioadmin:minioadmin@127.0.0.1:9000/s3:" "rbh:$db:$testdb"

    find_attribute '"ns.name":"test_obj"' \
                   '"ns.xattrs.path":"test-bucket/test_obj"'
}

test_sync_partial_uri()
{
    mc mb local/test-bucket
    touch test_obj
    mc cp test_obj local/test-bucket

    rbh_sync "rbh://127.0.0.1:9000/s3:" "rbh:$db:$testdb"

    find_attribute '"ns.name":"test_obj"' \
                   '"ns.xattrs.path":"test-bucket/test_obj"'
}

test_sync_invalid_uri()
{
    mc mb local/test-bucket
    touch test_obj
    mc cp test_obj local/test-bucket

    if rbh_sync "rbh://wrong-user:wrong-password@127.0.0.1:9000/s3:" \
                "rbh:$db:$testdb" 2>/dev/null; then
        error "Sync with URI containing wrong informations should " \
              "have failed"
    fi
}

test_sync_with_region()
{
    local conf="test_conf"

cat > $conf <<EOF
s3:
  region : "eu-west-3"
  user: minioadmin
  password: minioadmin
  connect_timeout_ms : "500"
EOF

    local output
    output=$(rbh_sync --config "$conf" "rbh:s3:" "rbh:$db:$testdb" 2>&1) \
        || true

    if ! grep -q "Failed to retrieve bucket list" <<< "$output"; then
        error "Sync with a region and no address should have tried to " \
              "reach the region's endpoint"
    fi

    rm -f "$conf"
}

################################################################################
#                                     MAIN                                     #
################################################################################

minio_teardown()
{
    mc rb --force --dangerous local
}

declare -a tests=(test_sync_content test_sync_empty test_sync_empty_bucket
                  test_sync_valid_uri test_sync_partial_uri
                  test_sync_with_region)

if [[ $WITH_MPI == false ]]; then
    tests+=(test_sync_branch test_sync_invalid_uri)
fi

trap -- "minio_teardown" EXIT


sub_teardown=minio_teardown
minio_setup
run_tests ${tests[@]}
