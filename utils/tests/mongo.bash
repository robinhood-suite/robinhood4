#!/usr/bin/env bash

# This file is part of RobinHood
# Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
#                    alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

# Mongo helpers shared by the test files: source after framework.bash.

__mongo="$(which mongosh 2>&1)"
if [[ "$__mongo" == *"no mongosh"* ]]; then
    __mongo=$(which mongo)
fi

mongo()
{
    "$__mongo" --quiet "$@"
}

# Log every operation, dropping the previous profile, so the plan of the
# next query can be read unambiguously.
reset_profiling()
{
    mongo "$testdb" --eval 'db.setProfilingLevel(0);
                            db.system.profile.drop();
                            db.setProfilingLevel(1, { slowms: 0 });' \
        > /dev/null
}

# Print the first stage of the pipeline and the plan summary of the
# aggregate run on the entries collection, as "STAGE ..." and "PLAN ..."
# lines: the mongo shell prints a banner before them.
get_plan()
{
    mongo "$testdb" --eval 'var p = db.system.profile.findOne(
                                { op: "command",
                                  "command.aggregate": "entries" });
                            if (p == null) {
                                print("STAGE none");
                                print("PLAN none");
                            } else {
                                print("STAGE " +
                                      Object.keys(p.command.pipeline[0])[0]);
                                print("PLAN " + p.planSummary);
                            }'
}

# check_plan TOOL STAGE PLAN [ARGS...]: run "TOOL rbh:mongo:$testdb ARGS"
# and check the aggregate it ran: first pipeline stage STAGE ("$match": the
# $match is copied before the $unwind; "$unwind": it is not) and plan
# summary PLAN (IXSCAN: an index is used; COLLSCAN: not).
check_plan()
{
    local tool="$1"
    local expected_stage="$2"
    local expected_plan="$3"
    shift 3

    reset_profiling
    "$tool" "rbh:mongo:$testdb" "$@" > /dev/null ||
        error "$tool '$*' failed"

    local output="$(get_plan)"
    local stage="$(echo "$output" | sed -n 's/^STAGE //p')"
    local plan="$(echo "$output" | sed -n 's/^PLAN //p')"

    if [[ "$stage" != "$expected_stage" ]]; then
        error "'$*': expected '$expected_stage' as the first pipeline" \
              "stage, got '$stage'"
    fi
    if [[ "$plan" != *"$expected_plan"* ]]; then
        error "'$*': expected an $expected_plan plan, got '$plan'"
    fi
}
