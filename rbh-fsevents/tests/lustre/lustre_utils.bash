#!/usr/bin/env bash

# This file is part of RobinHood.
# Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
#                    alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

. "$(dirname "${BASH_SOURCE[0]}")/../../../utils/tests/verify_utils.bash"

################################################################################
#                                DATABASE UTILS                                #
################################################################################


invoke_rbh-fsevents()
{
    rbh_fsevents --enrich rbh:lustre:"$LUSTRE_DIR" \
        src:lustre:"$LUSTRE_MDT"?ack-user=$userid "rbh:$db:$testdb"
}

invoke_rbh-fsevents_no_ack()
{
    rbh_fsevents --enrich rbh:lustre:"$LUSTRE_DIR" \
        src:lustre:"$LUSTRE_MDT" "rbh:$db:$testdb"
}

################################################################################
#                                 LUSTRE UTILS                                 #
################################################################################

hsm_release_file()
{
    local file="$1"

    lfs hsm_release "$file"

    while ! lfs hsm_state "$file" | grep "released"; do
        sleep 0.5
    done
}

hsm_restore_file()
{
    local file="$1"

    lfs hsm_restore "$file"

    while lfs hsm_state "$file" | grep "released"; do
        sleep 0.5
    done
}

hsm_remove_file()
{
    local file="$1"

    lfs hsm_remove "$file"

    while lfs hsm_state "$file" | grep "archived"; do
        sleep 0.5
    done
}

get_hsm_state()
{
    # retrieve the hsm status which is in-between parentheses
    local state=$(lfs hsm_state "$1" | cut -d '(' -f2 | cut -d ')' -f1)
    # the hsm status is written in hexa, so remove the first two characters (0x)
    state=$(echo "${state:2}")
    # bc only understands uppercase hexadecimals, but hsm state only returns
    # lowercase, so we use some bashism to uppercase the whole string, and then
    # convert the hexa to decimal
    echo "ibase=16; ${state^^}" | bc
}

start_changelogs()
{
    local mdt="$1"

    echo "$(lctl --device "$mdt" changelog_register | cut -d "'" -f2)"
}

clear_changelogs()
{
    local mdt="$1"
    local user="$2"

    lfs changelog_clear "$mdt" "$user" 0
}

stop_changelogs()
{
    local mdt="$1"
    local user="$2"

    lctl --device "$mdt" changelog_deregister "$user"
}

lustre_setup()
{
    clear_changelogs "$LUSTRE_MDT" "$userid"
}

lustre_teardown()
{
    clear_changelogs "$LUSTRE_MDT" "$userid"
}
