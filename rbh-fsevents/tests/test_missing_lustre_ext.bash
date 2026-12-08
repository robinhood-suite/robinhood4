#!/usr/bin/env bash

# This file is part of RobinHood
# Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
#                    alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

# rbh-fsevents resolves the Lustre changelog reader and the fid-to-path
# resolution from the Lustre extension of the POSIX backend at runtime. Check
# that it reports a clean error when the extension cannot be loaded; no Lustre
# filesystem is involved.

test_dir=$(dirname $(readlink -e $0))
. $test_dir/../../utils/tests/framework.bash

################################################################################
#                                    TESTS                                     #
################################################################################

# Hide the Lustre extension behind a library that cannot be loaded: this way
# the failure does not depend on the extension being absent from the other
# library paths.
tmpdir=$(mktemp --directory)
trap -- "rm -rf '$tmpdir'" EXIT
: > "$tmpdir/librbh-posix-lustre-ext.so"
export LD_LIBRARY_PATH="$tmpdir:$LD_LIBRARY_PATH"

# Check that an rbh-fsevents invocation failed with an error message (not a
# signal), and that its error output mentions the given pattern.
check_load_failure()
{
    local name="$1"
    local pattern="$2"
    local rc="$3"

    if (( rc == 0 )); then
        error "rbh-fsevents should have failed to load the lustre $name"
    elif (( rc > 128 )); then
        error "rbh-fsevents died from a signal (rc: $rc) when loading the lustre $name"
    fi

    grep "$pattern" "$tmpdir/$name.log" > /dev/null || {
        echo "rbh-fsevents' error output was:" >&2
        cat "$tmpdir/$name.log" >&2
        error "rbh-fsevents should have reported why it could not load the lustre $name"
    }
}

test_source_load_failure()
{
    local rc

    rbh_fsevents src:lustre:lustre-MDT0000 - > /dev/null 2> "$tmpdir/source.log"
    rc=$?

    check_load_failure "source" "Unable to load posix extension 'lustre'" "$rc"
}

# Creating the enrichment backend loads the extensions configured for it
# (the 'lustre' enricher of the test configuration), so a missing Lustre
# extension is reported by the backend itself, before rbh-fsevents gets to
# import the fid-to-path resolution from it.
test_enricher_load_failure()
{
    local rc

    rbh_fsevents --enrich rbh:lustre:"$tmpdir" - - > /dev/null \
        2> "$tmpdir/enricher.log" < /dev/null
    rc=$?

    check_load_failure "enricher" "failed to load extension 'lustre'" "$rc"
}

test_source_load_failure
test_enricher_load_failure
