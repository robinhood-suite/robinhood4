#!/usr/bin/env bash

# This file is part of RobinHood
# Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
#                    alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

################################################################################
#                                LUSTRE UTILS                                  #
################################################################################

get_comp_values()
{
    local entry="$1"
    local comp_count=$2
    local arr=()

    for i in $(seq 1 $comp_count); do
        local val=$(lfs getstripe $3 --component-id=$i $entry)
        val="${val//EOF/-1}"
        arr+=($val)
    done

    echo "${arr[@]}"
}

get_begin()
{
    local begins=$(get_comp_values $1 $2 --component-start)

    echo "$(build_long_array "${begins[@]}")"
}

get_cflags()
{
    local comp_flags=$(get_comp_values $1 $2 --component-flags)

    for i in $(seq 0 $2); do
        comp_flags[$i]="${comp_flags[$i]//init/16}"
    done

    echo "$(build_long_array "${comp_flags[@]}")"
}

get_end()
{
    local ends=$(get_comp_values $1 $2 --component-end)

    echo "$(build_long_array "${ends[@]}")"
}

get_mirror_id()
{
    local entry="$1"

    local mids=$(lfs getstripe -v "$entry" | grep "lcme_mirror_id" | \
                 cut -d ':' -f2 | xargs)
    echo "$(build_long_array "${mids[@]}")"
}

get_ost()
{
    local entry="$1"
    local comp_count=$2
    local mirror_count=$3
    local osts=()

    if [[ $comp_count == 0 ]]; then
        osts+=$(lfs getstripe -y "$entry" | grep "l_ost_idx" | \
                cut -d ':' -f2 | cut -d ',' -f1 | xargs)
        echo "$(build_long_array "${osts[@]}")"
        return
    fi

    local count
    local option

    # TODO: this does not manage cases where we have a mirrored file with one
    # mirror being on multiple components
    if [[ $mirror_count > 1 ]]; then
        count=$mirror_count
        option="--mirror-id"
    else
        count=$comp_count
        option="--component-id"
    fi

    for i in $(seq 1 $count); do
        local n_objects=$(lfs getstripe -y "$entry" $option=$i | \
                          grep "l_ost_idx" | wc -l)

        if [[ $n_objects == 0 ]]; then
            osts+=(" -1")
        else
            osts+=($(lfs getstripe -y "$entry" $option=$i | grep "l_ost_idx" | \
                     cut -d ':' -f2 | cut -d ',' -f1 | xargs))
        fi
    done

    echo "$(build_long_array "${osts[@]}")"
}

get_pattern()
{
    local entry="$1"

    if [ -d $entry ]; then
        local patterns=$(lfs getstripe -L "$entry" | xargs)
    else
        local patterns=$(lfs getstripe -v "$entry" | grep "lmm_pattern" | \
                         cut -d ':' -f2 | xargs)
    fi

    patterns="${patterns//raid0,overstriped/4}"
    patterns="${patterns//mdt/2}"
    patterns="${patterns//raid0/0}"

    echo "$(build_long_array "${patterns[@]}")"
}

get_pool()
{
    local entry="$1"
    local n_comp=$2
    local n_mirror=$3
    local pools=()

    if [[ $n_comp == 0 ]]; then
        pools+=("\"$(lfs getstripe --pool "$entry")\"")
    elif [[ $n_mirror > 1 ]]; then
        for i in $(seq 1 $n_mirror); do
            pools+=("\"$(lfs getstripe --mirror-id=$i --pool "$entry")\"")
        done
    else
        for i in $(seq 1 $n_comp); do
            pools+=("\"$(lfs getstripe --component-id=$i --pool "$entry")\"")
        done
    fi

    echo "$(build_string_array "${pools[@]}")"
}

get_stripe_count()
{
    local entry="$1"
    local n_comp=$2
    local n_mirror=$3
    local stripes=()

    if [[ $n_comp == 0 ]]; then
        stripes+=("$(lfs getstripe -c "$entry")")
    elif [[ $n_mirror > 1 ]]; then
        for i in $(seq 1 $n_mirror); do
            stripes+=("$(lfs getstripe --mirror-id=$i -c "$entry")")
        done
    else
        for i in $(seq 1 $n_comp); do
            stripes+=("$(lfs getstripe --component-id=$i -c "$entry")")
        done
    fi

    echo "$(build_long_array "${stripes[@]}")"
}

get_stripe_size()
{
    local entry="$1"
    local n_comp=$2
    local n_mirror=$3
    local stripes=()

    if [[ $n_comp == 0 ]]; then
        stripes+=("$(lfs getstripe --stripe-size "$entry")")
    elif [[ $n_mirror > 1 ]]; then
        for i in $(seq 1 $n_mirror); do
            stripes+=("$(lfs getstripe --mirror-id=$i --stripe-size "$entry")")
        done
    else
        for i in $(seq 1 $n_comp); do
            stripes+=("$(lfs getstripe --component-id=$i --stripe-size "$entry")")
        done
    fi

    echo "$(build_long_array "${stripes[@]}")"
}

get_flags()
{
    local entry="$1"

    local flags=$(lfs getstripe -v "$entry" | grep "lcm_flags" | \
                  cut -d ':' -f2 | xargs)
    # Taken from linux/lustre/lustre_user.h, structure lov_comp_md_flags
    flags="${flags//ro/1}"
    flags="${flags//wp/2}"
    flags="${flags//sp/3}"

    echo "$flags"
}

# Verify, with a single query, that the entry, identified by its name and
# path, has all the given attribute filters
#
# With -o, the entry is a path relative to the mountpoint instead of a path
# of the local tree.
verify_entry_attributes()
{
    if [[ "$1" == "-o" ]]; then
        local entry="$2"
        local path="/$entry"
        shift 2
    else
        local entry="$1"
        local path="$(mountless_path "$entry")"
        shift
    fi

    local name="$(basename "$entry")"

    find_attribute '"ns.name":"'$name'"' \
                   '"ns.xattrs.path":"'$path'"' \
                   "$@"
}

verify_lustre()
{
    if [[ "$1" == "-o" ]]; then
        local entry="$2"
    else
        local entry="$1"
    fi

    if [ -L $entry ] || [ -b $entry ] || [ -c $entry ] || [ -p $entry ] ||
       [ -S $entry ]; then
        return 0
    fi

    # $n_comp is 0 if the entry is non-composite
    local n_comp=$(lfs getstripe --component-count "$entry")
    local gen=$(lfs getstripe -g "$entry" | head -n 1)
    local mdt=$(lfs getstripe -m "$entry" | xargs)
    local n_mirror=$(lfs getstripe -N "$entry" | xargs)
    local hash_type=$(lfs getdirstripe -H "$entry")
    local dir_data_layout=$(lfs getstripe -L "$entry" | xargs)

    local -a filters=()

    # If the entry has multiple components but isn't mirrored, check each
    # sub-values of the components
    if [[ $n_comp != 0 && $n_mirror == 1 ]]; then
        filters+=('"xattrs.begin":'$(get_begin "$entry" $n_comp)
                  '"xattrs.comp_flags":'$(get_cflags "$entry" $n_comp)
                  '"xattrs.end":'$(get_end "$entry" $n_comp))
    fi

    # If the entry has multiple components or is mirrored, check the flags
    if [[ $n_comp != 0 || $n_mirror > 1 ]]; then
        filters+=('"xattrs.flags":'$(get_flags "$entry"))
    # Otherwise if the entry isn't a directory or if its default pattern for
    # child entries isn't 0 (which means a default striping for child entries
    # for that directory is set), check the flag is 0
    elif [[ ! -d $entry || $dir_data_layout != "0" ]]; then
        filters+=('"xattrs.flags":0')
    fi

    if [ -f $entry ]; then
        filters+=('"xattrs.gen":'$gen)
    fi

    # If the entry is mirrored, check the count and ids
    if [ ! -z $n_mirror ]; then
        filters+=('"xattrs.mirror_count":'$n_mirror
                  '"xattrs.mirror_id":'$(get_mirror_id "$entry"))
    fi

    # If the entry isn't a directory or if its default pattern for
    # child entries isn't 0 (which means a default striping for child entries
    # for that directory is set), check the other Lustre sub-values
    if [[ ! -d $entry || $dir_data_layout != "0" ]]; then
        filters+=('"xattrs.mdt_index":'$mdt
                  '"xattrs.pool":'$(get_pool "$entry" $n_comp)
                  '"xattrs.stripe_count":'$(get_stripe_count "$entry" \
                                             $n_comp $n_mirror)
                  '"xattrs.pattern":'$(get_pattern "$entry")
                  '"xattrs.stripe_size":'$(get_stripe_size "$entry" \
                                            $n_comp $n_mirror))
    fi

    # Directories's OSTs are not recorded, so skip this verification
    if [ ! -d $entry ]; then
        filters+=('"xattrs.ost":'$(get_ost "$entry" $n_comp $n_mirror))
    fi

    verify_entry_attributes "$@" "${filters[@]}"
}

################################################################################
#                                 POSIX UTILS                                  #
################################################################################

mountless_path()
{
    local entry="$1"

    # Get the fullpath of the file, but remove the starting mountpoint as it is
    # not kept in the database (but keep a '/')
    local path="$(realpath --no-symlinks $entry)"
    echo "/${path//$LUSTRE_DIR/}"
}

statx()
{
    local format="$1"
    local file="$2"

    stat -c "$format" "$file"
}

verify_statx()
{
    if [[ "$1" == "-o" ]]; then
        local entry="$2"
    else
        local entry="$1"
    fi

    local raw_stats="$(stat -c %f "$entry")"
    local raw_mode="$(echo "ibase=16; ${raw_stats^^}" | bc)"
    local type=$((raw_mode & 00170000))
    local mode=$((raw_mode & ~00170000))

    local -a filters=()

    if [ -c $entry ] || [ -S $entry ]; then
        verify_entry_attributes "$@"
        return 0
    fi

    filters+=('"statx.atime.sec":NumberLong("'$(statx %X "$entry")'")'
              '"statx.atime.nsec":0'
              '"statx.ctime.sec":NumberLong("'$(statx %Z "$entry")'")'
              '"statx.ctime.nsec":0'
              '"statx.mtime.sec":NumberLong("'$(statx %Y "$entry")'")'
              '"statx.mtime.nsec":0'
              '"statx.btime.nsec":0'
              '"statx.blksize":'$(statx %o "$entry")
              '"statx.blocks":NumberLong("'$(statx %b "$entry")'")'
              '"statx.nlink":'$(statx %h "$entry")
              '"statx.ino":NumberLong("'$(statx %i "$entry")'")'
              '"statx.gid":'$(statx %g "$entry")
              '"statx.uid":'$(statx %u "$entry")
              '"statx.size":NumberLong("'$(statx %s "$entry")'")'
              '"statx.type":'$type
              '"statx.mode":'$mode)

    verify_entry_attributes "$@" "${filters[@]}"
}
