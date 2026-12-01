#!/usr/bin/env bash

# This file is part of RobinHood4
# Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
#                    alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

SUITE=${BASH_SOURCE##*/}
SUITE=${SUITE%.*}

test_dir=$(dirname $(readlink -e $0))
. $test_dir/../utils/tests/framework.bash

################################################################################
#                                    TESTS                                     #
################################################################################

function test_parsing
{
    rbh_retention &&
        error "command should have failed because of missing parameters"

    rbh_retention blob &&
        error "command should have failed because 'blob' does not exist"

    touch blob

    rbh_retention blob blob2 &&
        error "command should have failed because 'blob2' is not a valid date"

    rbh_retention blob 123 blob2 &&
        error "command should have failed because of more parameters than necessary"

    rbh_retention --relative &&
        error "command should have failed because of missing parameters"

    return 0
}

function test_set_retention
{
    local dir="dir"
    local file="file"
    local symlink="symlink"

    touch $file
    mkdir $dir
    ln -s $file $symlink

    local date="$(date -d "3PM - 5 minutes" +%s)"
    rbh_retention $dir "$date"
    local attr="$(getfattr -n user.expires --only-values $dir)"
    if [ "$attr" != "$date" ]; then
        error "'user.expires' value should be set at '$date' for '$dir', got '$attr'"
    fi

    rbh_retention $dir "5 minutes" --relative
    local attr="$(getfattr -n user.expires --only-values $dir)"
    if [ "$attr" != "+300" ]; then
        error "'user.expires' value should be set at '+300' for '$dir', got '$attr'"
    fi

    rbh_retention $file --relative "3 hours"
    local attr="$(getfattr -n user.expires --only-values $file)"
    if [ "$attr" != "+10800" ]; then
        error "'user.expires' value should be set at '+10800' for '$file', got '$attr'"
    fi

    rbh_retention --relative $symlink "1 day"
    local attr="$(getfattr -n user.expires --only-values $symlink)"
    if [ "$attr" != "+86400" ]; then
        error "'user.expires' value should be set at '+86400' for '$symlink', got '$attr'"
    fi
}

function test_set_retention_relative
{
    local file="file"
    local attr

    touch $file

    # make the expected offsets below independent from the local timezone
    # and its daylight saving time, except for the fall-back cases, which
    # set their own
    export TZ=UTC

    # the fixed instant the fake clock is rewound to is taken in February
    # 2009, a month that is not 31 days long, unlike January 1970, to
    # which a buggy anchoring would resolve
    local fake_now=1234567890
    local stub_dir="$PWD/date_stub"
    local real_date="$(command -v date)"

    # fake 'date' answering the readings of the clock from a state file it
    # advances by one second on every reading, so that a regression
    # reading the clock more than once cannot store exact offsets; every
    # other invocation is delegated to the real 'date'
    mkdir $stub_dir
    cat > $stub_dir/date <<EOF
#!/bin/bash
if [ "\$#" -eq 1 ] && [ "\$1" == "+%s" ]; then
    now=\$(cat "$stub_dir/clock" 2>/dev/null || echo $fake_now)
    echo \$(( now + 1 )) > "$stub_dir/clock"
    echo "\$now"
    exit 0
fi
exec "$real_date" "\$@"
EOF
    chmod +x $stub_dir/date

    # run rbh_retention with the fake clock rewound to the fixed instant,
    # so its first reading of the clock answers that exact instant
    fake_rbh_retention()
    {
        echo $fake_now > $stub_dir/clock
        PATH="$stub_dir:$PATH" rbh_retention "$@"
    }

    # a duration resolving before the reading would expire the entry
    # before its last modification: it is rejected, and the retention
    # date set beforehand is left untouched
    assert_rejected()
    {
        local untouched="$(getfattr -n user.expires --only-values $file)"

        fake_rbh_retention $file "$1" --relative &&
            error "'$1' should have failed to set a relative retention date"

        attr="$(getfattr -n user.expires --only-values $file)"
        if [ "$attr" != "$untouched" ]; then
            error "the failed retention date should have left '$untouched' on '$file', got '$attr'"
        fi
    }

    # a non-duration expression is resolved on its own, as its distance to
    # the current time; the distance is measured on both sides of the
    # invocation, as the day may change in between
    assert_resolved_from_now()
    {
        local expr="$1"
        local before="$(( $(date --date="$expr" +%s) - fake_now ))"

        fake_rbh_retention $file "$expr" --relative
        attr="$(getfattr -n user.expires --only-values $file)"

        local after="$(( $(date --date="$expr" +%s) - fake_now ))"
        if [ "$attr" != "+$before" ] && [ "$attr" != "+$after" ]; then
            error "'user.expires' value should be set at '+$before' or '+$after' for '$file', got '$attr'"
        fi
    }

    # a duration is stored with its exact length
    fake_rbh_retention $file "5 minutes" --relative
    attr="$(getfattr -n user.expires --only-values $file)"
    if [ "$attr" != "+300" ]; then
        error "'user.expires' value should be set at '+300' for '$file', got '$attr'"
    fi

    # a zero duration is stored as the offset zero it stands for, in every
    # spelling the duration grammar accepts
    local expr
    for expr in "0 seconds" "0 secs" "0 minutes" "0 mins" "0 hours" \
                "0 days" "0 weeks" "0 fortnights" "0 months" "0 years" \
                "now" "0 minutes ago" "0 hours 0 minutes"; do
        fake_rbh_retention $file "$expr" --relative
        attr="$(getfattr -n user.expires --only-values $file)"
        if [ "$attr" != "+0" ]; then
            error "'user.expires' value should be set at '+0' for '$file' after '$expr', got '$attr'"
        fi
    done

    # a calendar duration keeps the length it has from the current date,
    # and not the one it would have from a fixed one
    fake_rbh_retention $file "1 month" --relative
    attr="$(getfattr -n user.expires --only-values $file)"
    if [ "$attr" != "+2419200" ]; then
        error "'user.expires' value should be set at '+2419200' for '$file', got '$attr'"
    fi

    # a duration, a numeric date, and a date-carrying expression, all
    # resolving before the reading, are rejected, each from its own
    # resolution path
    assert_rejected "-5 minutes"
    assert_rejected 1000
    assert_rejected "2000-01-01"

    # a weekday names a day of the week, not a duration
    assert_resolved_from_now "next thursday"

    # an absolute time of day is not a duration either
    assert_resolved_from_now "3PM"

    # a numeric date is stored as its distance to the current time
    fake_rbh_retention $file 1999999999 --relative
    attr="$(getfattr -n user.expires --only-values $file)"
    if [ "$attr" != "+765432109" ]; then
        error "'user.expires' value should be set at '+765432109' for '$file', got '$attr'"
    fi

    # an infinite retention date needs no offset
    fake_rbh_retention $file "inf" --relative
    attr="$(getfattr -n user.expires --only-values $file)"
    if [ "$attr" != "inf" ]; then
        error "'user.expires' value should be set at 'inf' for '$file', got '$attr'"
    fi

    # 02:30 local occurs twice on the 2026 fall-back day, at 00:30 UTC
    # (summer time) and at 01:30 UTC (winter time): a reading taken during
    # either of them must resolve against the exact instant it was taken
    # at. The timezone is given as a POSIX rule, not as a zoneinfo name,
    # so the local time is ambiguous even on systems without the zoneinfo
    # database, where a name would silently fall back to UTC.
    local repeated_summer="$(date --date="2026-10-25 00:30:00" +%s)"
    local repeated_winter="$(( repeated_summer + 3600 ))"

    export TZ="CET-1CEST,M3.5.0,M10.5.0/3"
    for reading in $repeated_summer $repeated_winter; do
        echo $reading > $stub_dir/clock
        PATH="$stub_dir:$PATH" rbh_retention $file "5 minutes" --relative
        attr="$(getfattr -n user.expires --only-values $file)"
        if [ "$attr" != "+300" ]; then
            error "'user.expires' value should be set at '+300' for '$file' when the clock reads '$reading', got '$attr'"
        fi
    done
    export TZ=UTC
}

function test_get_retention
{
    local dir="dir"
    local file="file"
    local symlink="symlink"

    touch $file
    mkdir $dir
    ln -s $file $symlink

    local date="$(date -d "now - 5 minutes" +%s)"
    setfattr -n user.expires -v "$date" $dir
    local attr="$(rbh_retention $dir)"
    local date2attr="$(date -d "@$date")"
    if [[ "$attr" != *"$date2attr"* ]]; then
        error "'$date' value should have been converted to '$date2attr' for '$dir', got '$attr'"
    fi

    date=600  # 10 minutes
    setfattr -n user.expires -v "+$date" $dir
    local attr="$(rbh_retention $dir)"
    if [[ "$attr" != *"10 minute(s)"* ]]; then
        error "'$date' value should have been converted to '10 minutes' for '$dir', got '$attr'"
    fi

    date=0
    setfattr -n user.expires -v "+$date" $file
    local attr="$(rbh_retention $file)"
    if [[ "$attr" != *"0 second(s)"* ]]; then
        error "'$date' value should have been converted to '0 second(s)' for '$file', got '$attr'"
    fi

    date=43200  # 12 hours
    setfattr -n user.expires -v "+$date" $file
    local attr="$(rbh_retention $file)"
    if [[ "$attr" != *"12 hour(s)"* ]]; then
        error "'$date' value should have been converted to '12 hours' for '$file', got '$attr'"
    fi

    date=172800  # 2 days
    setfattr -n user.expires -v "+$date" $symlink
    local attr="$(rbh_retention $symlink)"
    if [[ "$attr" != *"2 day(s)"* ]]; then
        error "'$date' value should have been converted to '2 days' for '$symlink', got '$attr'"
    fi

    date=176400  # 2 days + 1 hour
    setfattr -n user.expires -v "+$date" $file
    local attr="$(rbh_retention $file)"
    if [[ "$attr" != *"2 day(s) and 1 hour(s)"* ]]; then
        error "'$date' value should have been converted to '2 days and 1 hours' for '$file', got '$attr'"
    fi

    date=180300  # 2 days + 2 hours + 5 minutes
    setfattr -n user.expires -v "+$date" $file
    local attr="$(rbh_retention $file)"
    if [[ "$attr" != *"2 day(s), 2 hour(s) and 5 minute(s)"* ]]; then
        error "'$date' value should have been converted to '2 days, 2 hours and 5 minutes' for '$file', got '$attr'"
    fi
}

function test_no_retention
{
    local file="file"

    touch $file

    local attr="$(rbh_retention $file)"
    if [[ "$attr" != *"no retention date set"* ]]; then
        error "'$file' shouldn't have any retention date set, got '$attr'"
    fi
}

function test_config
{
    local conf_file="config"
    local file="file"

    echo "---
RBH_RETENTION_XATTR: \"user.blob\"
---" > $conf_file

    export RBH_CONFIG_PATH="$conf_file"

    touch $file

    local date="$(date -d "now - 5 minutes" +%s)"
    rbh_retention $file "$date"
    local attr="$(rbh_retention $file)"
    local date2attr="$(date -d "@$date")"
    if [[ "$attr" != *"$date2attr"* ]]; then
        error "'$date' value should have been converted to '$date2attr' for '$file', got '$attr'"
    fi

    attr="$(getfattr -n user.expires --only-values $file 2>/dev/null || true)"
    if [ ! -z "$attr" ]; then
        error "'user.expires' value shouldn't have been set"
    fi

    attr="$(getfattr -n user.blob --only-values $file)"
    if [ -z "$attr" ]; then
        error "'user.blob' value should have been set"
    fi
}

function test_inf_retention
{
    local file="file"

    touch $file

    rbh_retention $file "inf"
    local attr="$(rbh_retention $file)"
    if [[ "$attr" != *"infinite"* ]]; then
        error "'$file' should have an infinite retention date, got '$attr'"
    fi
}

function test_rm_retention
{
    local file="file"

    touch $file

    rbh_retention --remove $file
    local attr="$(getfattr -n user.expires --only-values $file)"
    if [ ! -z "$attr" ]; then
        error "'$file' shouldn't have any retention date set, got '$attr'"
    fi

    rbh_retention --remove $file "30 minutes"
    local attr="$(getfattr -n user.expires --only-values $file)"
    if [ ! -z "$attr" ]; then
        error "'$file' shouldn't have any retention date set, got '$attr'"
    fi

    setfattr -n user.expires -v "+10" $file
    rbh_retention --remove $file "30 minutes"
    local attr="$(getfattr -n user.expires --only-values $file)"
    if [ ! -z "$attr" ]; then
        error "Retention attribute should have been removed on '$file', got '$attr'"
    fi

    setfattr -n user.expires -v "+10" $file
    rbh_retention $file --remove
    local attr="$(getfattr -n user.expires --only-values $file)"
    if [ ! -z "$attr" ]; then
        error "Retention attribute should have been removed on '$file', got '$attr'"
    fi
}

################################################################################
#                                     MAIN                                     #
################################################################################

declare -a tests=(test_parsing test_set_retention test_set_retention_relative
                  test_get_retention test_no_retention test_config
                  test_inf_retention test_rm_retention)

tmpdir=$(mktemp --directory)
trap "rm -r $tmpdir" EXIT

cd "$tmpdir"

run_tests "${tests[@]}"
