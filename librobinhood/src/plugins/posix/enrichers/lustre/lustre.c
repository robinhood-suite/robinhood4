/**
 * This file is part of RobinHood
 *
 * Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
 * alternatives
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */
#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <libgen.h>
#include <sys/ioctl.h>
#include <sys/param.h>
#include <sys/types.h>
#include <sys/xattr.h>

#include <lustre/lustreapi.h>
#include <lustre/lustre_user.h>
#include <linux/lustre/lustre_idl.h>

#include "robinhood/backends/lustre.h"
#include "robinhood/utils.h"
#include "robinhood/backends/posix_extension.h"

#include "robinhood/statx.h"
#include "value.h"

#ifndef HAVE_LUSTRE_FILE_HANDLE
/* This structure is not defined before 2.15, so we define it to retrieve the
 * fid of a file
 */
struct lustre_file_handle {
    struct lu_fid lfh_child;
    struct lu_fid lfh_parent;
};
#endif

/**
 * The values collected so far for one attribute
 *
 * The values array is sized to hold one value per component; an attribute
 * whose components provide a variable number of values (the OST indexes)
 * grows it as needed.
 */
struct comp_attr_state {
    struct rbh_value *values;
    size_t length;
    size_t capacity;
    bool present;
};

static __thread struct rbh_value_pair *_inode_xattrs;
static __thread ssize_t *_inode_xattrs_count;
static __thread struct rbh_sstack *_values;
static __thread uint16_t mode;

/**
 * Record a file's fid in \p pairs
 *
 * @param fd        file descriptor to check
 * @param pairs     list of pairs to fill
 *
 * @return          number of filled \p pairs
 */
static int
xattrs_get_fid(int fd, struct rbh_value_pair *pairs, int available_pairs)
{
    size_t handle_size = sizeof(struct lustre_file_handle);
    static struct file_handle *handle;
    int mount_id;
    int rc;

    if (available_pairs < 1)
        return -1;

    if (handle == NULL) {
        /* Per-thread initialization of `handle' */
        handle = xmalloc(sizeof(*handle) + handle_size);

        handle->handle_bytes = handle_size;
    }

retry:
    handle->handle_bytes = handle_size;
    if (name_to_handle_at(fd, "", handle, &mount_id, AT_EMPTY_PATH)) {
        struct file_handle *tmp;

        if (errno != EOVERFLOW || handle->handle_bytes <= handle_size)
            return -1;

        tmp = xmalloc(sizeof(*tmp) + handle->handle_bytes);

        handle_size = handle->handle_bytes;
        free(handle);
        handle = tmp;
        goto retry;
    }

    rc = fill_binary_pair(
        "fid", &((struct lustre_file_handle *)handle->f_handle)->lfh_child,
        sizeof(struct lu_fid), pairs, _values
    );

    return rc ? : 1;
}

/**
 * Record a file's hsm attributes (state and archive_id) in \p pairs
 *
 * @param fd        file descriptor to check
 * @param pairs     list of pairs to fill
 *
 * @return          number of filled \p pairs
 */
static int
xattrs_get_hsm(int fd, struct rbh_value_pair *pairs, int available_pairs)
{
    struct hsm_user_state hus;
    int subcount = 0;
    int rc;

    if (!S_ISREG(mode))
        /* Only regular files can be archived */
        return 0;

    if (available_pairs < 2)
        return -1;

    rc = llapi_hsm_state_get_fd(fd, &hus);
    if (rc && rc != -ENODATA) {
        errno = -rc;
        return -1;
    }

    if (rc == -ENODATA || (hus.hus_archive_id == 0 && hus.hus_states == 0))
        return 0;

    rc = fill_uint32_pair("hsm_state", hus.hus_states, &pairs[subcount++],
                          _values);
    if (rc)
        return -1;

    rc = fill_uint32_pair("hsm_archive_id", hus.hus_archive_id,
                          &pairs[subcount++], _values);
    if (rc)
        return -1;

    return subcount;
}

static int
xattrs_get_project_id(int fd, struct rbh_value_pair *pairs, int available_pairs)
{
    struct fsxattr fsx;
    int subcount = 0;
    int rc;

    if (!S_ISREG(mode) && !S_ISDIR(mode))
        /* no project ID to fetch for links, block device, character device,
         * fifo and socket
         */
        return 0;

    if (available_pairs < 1)
        return -1;

    rc = ioctl(fd, FS_IOC_FSGETXATTR, &fsx);
    if (rc && rc != -ENODATA) {
        errno = -rc;
        return -1;
    }

    if (rc == -ENODATA)
        return 0;

    rc = fill_uint32_pair("project_id", fsx.fsx_projid, &pairs[subcount++],
                          _values);
    if (rc)
        return -1;

    return subcount;
}

static inline struct rbh_value
create_uint64_value(uint64_t integer)
{
    struct rbh_value val = {
        .type = RBH_VT_UINT64,
        .uint64 = integer,
    };

    return val;
}

static inline struct rbh_value
create_int64_value(uint64_t integer)
{
    struct rbh_value val = {
        .type = RBH_VT_INT64,
        .int64 = integer,
    };

    return val;
}

static inline struct rbh_value
create_uint32_value(uint32_t integer)
{
    struct rbh_value val = {
        .type = RBH_VT_UINT32,
        .uint32 = integer,
    };

    return val;
}

static inline struct rbh_value
create_string_value(char *str, size_t len)
{
    struct rbh_value val = {
        .type = RBH_VT_STRING,
        .string = RBH_SSTACK_PUSH(_values, str, len),
    };

    return val;
}

/**
 * Make room for \p additional more values in \p state, growing its values
 * array if needed
 *
 * The capacity is at least doubled on growth: the values of each
 * component are appended to the ones of the components before it, so
 * growing the array by just enough room for one component would
 * reallocate it, and copy every value collected so far, once per
 * component.
 */
static void
comp_attr_state_grow(struct comp_attr_state *state, size_t additional)
{
    size_t capacity = state->length + additional;

    if (capacity <= state->capacity)
        return;

    if (capacity < state->capacity * 2)
        capacity = state->capacity * 2;

    state->capacity = capacity;
    state->values = xreallocarray(state->values, state->capacity,
                                  sizeof(*state->values));
}

/**
 * Flags telling for which layouts a component attribute is collected
 */
enum comp_attr_flags {
    CAF_NONE = 0,
    /* composite layouts only */
    CAF_COMPOSITE_ONLY = 1 << 0,
    /* not for directories, whose OST indexes are not fetched */
    CAF_REGULAR_ONLY = 1 << 1,
    /* reported only if at least one component provided it */
    CAF_OPTIONAL = 1 << 2,
    /* the getter collects a variable number of values per component and
     * allocates its values itself */
    CAF_VARIABLE = 1 << 3,
};

/**
 * A layout component attribute: its key in the lustre xattrs, how to collect
 * the value(s) of the current component, and the layouts it applies to
 *
 * A getter can collect the values of several consecutive attributes with
 * a single call to the llapi, when it returns their information all at
 * once: it then fills the state of each of them, starting with its own,
 * and the rows of the other attributes have no getter.
 */
struct comp_attr {
    const char *key;
    int (*get)(struct llapi_layout *layout, struct comp_attr_state *states);
    enum comp_attr_flags flags;
};

static int
comp_attr_stripe_count_get(struct llapi_layout *layout,
                           struct comp_attr_state *state)
{
    uint64_t stripe_count;

    if (llapi_layout_stripe_count_get(layout, &stripe_count))
        return -1;

    state->values[state->length++] = create_uint64_value(stripe_count);
    return 0;
}

static int
comp_attr_stripe_size_get(struct llapi_layout *layout,
                          struct comp_attr_state *state)
{
    uint64_t stripe_size = 0;
    uint32_t flags;

    if (llapi_layout_comp_flags_get(layout, &flags))
        return -1;

    /* extension components have no stripe size of their own */
    if (!(flags & LCME_FL_EXTENSION)) {
        if (llapi_layout_stripe_size_get(layout, &stripe_size))
            return -1;
    }

    state->values[state->length++] = create_uint64_value(stripe_size);
    return 0;
}

static int
comp_attr_pattern_get(struct llapi_layout *layout,
                      struct comp_attr_state *state)
{
    uint64_t pattern;

    if (llapi_layout_pattern_get(layout, &pattern))
        return -1;

    state->values[state->length++] = create_uint64_value(pattern);
    return 0;
}

static int
comp_attr_flags_get(struct llapi_layout *layout, struct comp_attr_state *state)
{
    uint32_t flags;

    if (llapi_layout_comp_flags_get(layout, &flags))
        return -1;

    state->values[state->length++] = create_uint32_value(flags);
    return 0;
}

static int
comp_attr_pool_get(struct llapi_layout *layout, struct comp_attr_state *state)
{
    char pool[LOV_MAXPOOLNAME + 1];

    if (llapi_layout_pool_name_get(layout, pool, sizeof(pool)))
        return -1;

    state->values[state->length++] =
        create_string_value(pool, strlen(pool) + 1);
    return 0;
}

static int
comp_attr_mirror_id_get(struct llapi_layout *layout,
                        struct comp_attr_state *state)
{
    uint32_t mirror_id;

    if (llapi_layout_mirror_id_get(layout, &mirror_id))
        return -1;

    state->values[state->length++] = create_uint32_value(mirror_id);
    return 0;
}

/**
 * Collect the extent of the current component
 *
 * The beginning and the end of an extent are returned by a single call to
 * the llapi: the states of the "begin" and "end" attributes, whose rows
 * are consecutive in the table, are both filled here, and the "end"
 * attribute has no getter of its own.
 */
static int
comp_attr_extent_get(struct llapi_layout *layout,
                     struct comp_attr_state *states)
{
    uint64_t begin;
    uint64_t end;

    if (llapi_layout_comp_extent_get(layout, &begin, &end))
        return -1;

    states[0].values[states[0].length++] = create_uint64_value(begin);
    states[1].values[states[1].length++] = create_uint64_value(end);
    return 0;
}

/**
 * Collect the OST indexes of the current component
 *
 * Components that are not instantiated have no OST indexes of their own, a
 * placeholder value is reported for them instead.
 */
static int
comp_attr_osts_get(struct llapi_layout *layout, struct comp_attr_state *state)
{
    uint64_t stripe_count = 0;
    bool get_ost_index;
    uint32_t flags = 0;
    uint64_t i;
    int rc;

    if (llapi_layout_comp_flags_get(layout, &flags))
        return -1;

    if (llapi_layout_stripe_count_get(layout, &stripe_count))
        return -1;

    get_ost_index = (flags == LCME_FL_INIT ||
                     flags == LCME_FL_EXTENSION ||
                     !llapi_layout_is_composite(layout));

    if (!get_ost_index) {
        comp_attr_state_grow(state, 1);
        state->values[state->length++] = create_int64_value(-1);
        return 0;
    }

    /* The stripe count of a component is only a usable upper bound on its
     * number of OST indexes when it is an actual count: a component can
     * also be requested with a stripe count of "all the OSTs", which is
     * not. In that case the loop grows the values array along the way. */
    if (stripe_count <= LOV_MAX_STRIPE_COUNT)
        comp_attr_state_grow(state, stripe_count);

    for (i = 0; i < stripe_count; ++i) {
        uint64_t ost_index;

        rc = llapi_layout_ost_index_get(layout, i, &ost_index);
        if (rc == -1 && errno == EINVAL)
            break;
        else if (rc)
            return -1;

        comp_attr_state_grow(state, 1);
        state->values[state->length++] = create_int64_value(ost_index);
    }

    return 0;
}

static int
comp_attr_extension_size_get(struct llapi_layout *layout,
                             struct comp_attr_state *state)
{
    uint64_t extension_size = 0;
    uint32_t flags;

    if (llapi_layout_comp_flags_get(layout, &flags))
        return -1;

    if (flags & LCME_FL_EXTENSION) {
        if (llapi_layout_extension_size_get(layout, &extension_size))
            return -1;

        state->present = true;
    }

    state->values[state->length++] = create_uint64_value(extension_size);
    return 0;
}

/**
 * The layout component attributes, in the order they are reported
 */
static const struct comp_attr COMPONENT_ATTRS[] = {
    {"stripe_count",   comp_attr_stripe_count_get,   CAF_NONE},
    {"stripe_size",    comp_attr_stripe_size_get,    CAF_NONE},
    {"pattern",        comp_attr_pattern_get,        CAF_NONE},
    {"comp_flags",     comp_attr_flags_get,          CAF_NONE},
    {"pool",           comp_attr_pool_get,           CAF_NONE},
    {"mirror_id",      comp_attr_mirror_id_get,      CAF_COMPOSITE_ONLY},
    {"begin",          comp_attr_extent_get,         CAF_COMPOSITE_ONLY},
    /* the values of "end" are collected by the getter of "begin"; the row
     * stays, as it is what reserves room for them and reports them */
    {"end",            NULL,                         CAF_COMPOSITE_ONLY},
    {"ost",            comp_attr_osts_get,
     CAF_REGULAR_ONLY | CAF_VARIABLE},
    {"extension_size", comp_attr_extension_size_get, CAF_OPTIONAL},
};

/**
 * Round a size up to the next power of 2
 *
 * @param size     the size to round up
 *
 * @return         the smallest power of 2 that is not smaller than \p size
 */
static size_t
size_pow2(size_t size)
{
    size_t pow2 = 1;

    while (pow2 < size)
        pow2 <<= 1;

    return pow2;
}

/* The sstack the values of the component attributes are reserved on: one
 * per thread, created on first use and emptied after each enriched entry,
 * so its chunks are reused instead of reallocated. */
static __thread struct rbh_sstack *scratch;

/**
 * Reserve room for \p size bytes on the scratch sstack
 *
 * A reservation is pushed in one go: it must fit in a single chunk of the
 * sstack. Component attributes reserve room for one value per component,
 * and a layout can have enough components for that not to fit in a whole
 * chunk: when the reservation does not fit, raise the chunk size of the
 * sstack to the next power of 2 big enough for the reservation and try
 * again. Only the chunks allocated afterwards are affected, the data
 * already reserved stays where it is.
 *
 * @param size     the number of bytes to reserve
 *
 * @return         the address of the reserved bytes on success, NULL on
 *                 error and errno is set appropriately
 */
static void *
scratch_reserve(size_t size)
{
    void *reservation;

    if (scratch == NULL) {
        /* room for the reservations of all the component attributes */
        size_t chunk_size = size_pow2(size * ARRAY_SIZE(COMPONENT_ATTRS));

        scratch = rbh_sstack_new(chunk_size);
    }

    reservation = rbh_sstack_push(scratch, NULL, size);
    if (reservation != NULL || errno != EINVAL)
        return reservation;

    /* The reservation does not fit in a whole chunk of the sstack: raise
     * its chunk size to the next power of 2 big enough for the reservation
     * and try again. */
    rbh_sstack_increase_chunk_size(scratch, size_pow2(size));
    return rbh_sstack_push(scratch, NULL, size);
}

/**
 * The component attributes activated for a layout
 *
 * Only the attributes applying to the layout (composite or not, directory or
 * not) are activated, in table order.
 */
struct comp_attrs {
    const struct comp_attr *attrs[ARRAY_SIZE(COMPONENT_ATTRS)];
    struct comp_attr_state states[ARRAY_SIZE(COMPONENT_ATTRS)];
    size_t count;
};

/**
 * Activate the component attributes to collect for a layout, and reserve
 * room for their values on the scratch sstack
 *
 * An attribute that collects a fixed number of values per component
 * reserves room for all of them in one go. The ones whose getters collect
 * a variable number of values per component (CAF_VARIABLE) start with no
 * room at all: their getter allocates what it needs.
 *
 * @param cattrs       the component attributes to activate
 * @param is_composite whether the layout is composite
 * @param nb_comp      the number of components of the layout
 *
 * @return             0 on success, -1 on error and errno is set
 *                     appropriately
 */
static int
comp_attrs_init(struct comp_attrs *cattrs, bool is_composite, uint32_t nb_comp)
{
    *cattrs = (struct comp_attrs) {0};

    for (size_t i = 0; i < ARRAY_SIZE(COMPONENT_ATTRS); ++i) {
        const struct comp_attr *attr = &COMPONENT_ATTRS[i];
        struct comp_attr_state *state;

        if ((attr->flags & CAF_COMPOSITE_ONLY) && !is_composite)
            continue;
        if ((attr->flags & CAF_REGULAR_ONLY) && S_ISDIR(mode))
            continue;

        state = &cattrs->states[cattrs->count];
        cattrs->attrs[cattrs->count++] = attr;

        if (attr->flags & CAF_VARIABLE)
            continue;

        state->values = scratch_reserve(nb_comp * sizeof(*state->values));
        if (state->values == NULL) {
            /* drop the reservations of this entry, if any */
            rbh_sstack_clear(scratch);
            return -1;
        }

        state->capacity = nb_comp;
    }

    return 0;
}

/**
 * Free the values of the component attributes of an entry
 *
 * The values of the CAF_VARIABLE attributes are allocated by their getters
 * and freed here; the other ones are reserved on the scratch sstack, which
 * is emptied so its chunks can be reused for the next entry.
 */
static void
comp_attrs_destroy(struct comp_attrs *cattrs)
{
    for (size_t i = 0; i < cattrs->count; ++i) {
        if (cattrs->attrs[i]->flags & CAF_VARIABLE)
            free(cattrs->states[i].values);
    }

    rbh_sstack_clear(scratch);
}

/**
 * Callback for llapi_layout_comp_iterate(): collect the values of the
 * active attributes of the current component
 */
static int
comp_attr_collect_cb(struct llapi_layout *layout, void *cbdata)
{
    struct comp_attrs *cattrs = (struct comp_attrs *) cbdata;

    for (size_t i = 0; i < cattrs->count; ++i) {
        if (cattrs->attrs[i]->get == NULL)
            /* its values are collected by the getter of another attribute */
            continue;

        if (cattrs->attrs[i]->get(layout, &cattrs->states[i]))
            return -1;
    }

    return 0;
}

static int
layout_get_nb_comp(struct llapi_layout *layout, void *cbdata)
{
    uint32_t *nb_comp = (uint32_t *) cbdata;

    (*nb_comp)++;

    return 0;
}

/**
 * Fill a sequence pair, making sure the values sstack can hold the sequence
 *
 * A sequence is pushed in one go on the sstack: one of its chunks must be
 * big enough to hold the whole sequence. Lustre can push a lot of values
 * at once, and their size depends on the number of components of each
 * file: the values sstack given by the posix backend may not have enough
 * space for them, so we need to increase the size of its chunks. When the
 * sequence does not fit in a whole chunk, raise the chunk size of the
 * sstack to the next power of 2 big enough for the sequence and fill the
 * pair again. Only the chunks allocated afterwards are affected, the data
 * already pushed on the sstack stays where it is.
 *
 * @param key      the key of the pair to fill
 * @param values   the sequence of values to push on the sstack
 * @param length   the number of values in the sequence
 * @param pair     the pair to fill
 *
 * @return         0 on success, -1 on error and errno is set appropriately
 */
static int
lustre_fill_sequence_pair(const char *key, struct rbh_value *values,
                          uint64_t length, struct rbh_value_pair *pair)
{
    int rc;

    rc = fill_sequence_pair(key, values, length, pair, _values);
    if (rc == 0 || errno != EINVAL)
        return rc;

    /* The sequence does not fit in a whole chunk of the sstack: raise its
     * chunk size to the next power of 2 big enough for the sequence and
     * fill the pair again. */
    rbh_sstack_increase_chunk_size(_values,
                                   size_pow2(length * sizeof(*values)));

    return fill_sequence_pair(key, values, length, pair, _values);
}

/**
 * Collect the values of the active component attributes of \p layout
 *
 * For a composite layout, the collection runs for each component, as Lustre
 * presents them; a plain layout has a single implicit component.
 */
static int
comp_attrs_collect(struct llapi_layout *layout, struct comp_attrs *cattrs)
{
    if (llapi_layout_is_composite(layout))
        return llapi_layout_comp_iterate(layout, comp_attr_collect_cb,
                                         cattrs);

    return comp_attr_collect_cb(layout, cattrs);
}

/**
 * Fill one sequence pair per collected component attribute
 *
 * The number of pairs to fill is computed before filling any of them, so a
 * layout is either fully reported or not at all. All the sequences go
 * through lustre_fill_sequence_pair(), which grows the values sstack when
 * needed.
 */
static int
comp_attrs_fill_pairs(struct comp_attrs *cattrs,
                      struct rbh_value_pair *pairs, int available_pairs)
{
    int required_pairs = 0;
    int subcount = 0;

    for (size_t i = 0; i < cattrs->count; ++i) {
        const struct comp_attr *attr = cattrs->attrs[i];

        if ((attr->flags & CAF_OPTIONAL) && !cattrs->states[i].present)
            continue;
        required_pairs++;
    }

    if (available_pairs < required_pairs) {
        errno = EOVERFLOW;
        return -1;
    }

    for (size_t i = 0; i < cattrs->count; ++i) {
        const struct comp_attr *attr = cattrs->attrs[i];
        struct comp_attr_state *state = &cattrs->states[i];

        if ((attr->flags & CAF_OPTIONAL) && !state->present)
            continue;

        if (lustre_fill_sequence_pair(attr->key, state->values,
                                      state->length, &pairs[subcount++]))
            return -1;
    }

    return subcount;
}

static int
xattrs_get_magic_and_gen(const char *lov_buf,
                         struct rbh_value_pair *pairs)
{
    uint32_t magic = 0;
    int subcount = 0;
    uint32_t gen = 0;
    char *magic_str;
    int rc;

    magic = ((struct lov_user_md *) lov_buf)->lmm_magic;

    switch (magic) {
    case LOV_USER_MAGIC_V1:
        magic_str = "LOV_USER_MAGIC_V1";
        gen = ((struct lov_user_md_v1 *) lov_buf)->lmm_layout_gen;
        break;
    case LOV_USER_MAGIC_COMP_V1:
        magic_str = "LOV_USER_MAGIC_COMP_V1";
        gen = ((struct lov_comp_md_v1 *) lov_buf)->lcm_layout_gen;
        break;
#ifdef HAVE_LOV_USER_MAGIC_SEL
    case LOV_USER_MAGIC_SEL:
        magic_str = "LOV_USER_MAGIC_SEL";
        gen = ((struct lov_comp_md_v1 *) lov_buf)->lcm_layout_gen;
        break;
#endif
    case LOV_USER_MAGIC_V3:
        magic_str = "LOV_USER_MAGIC_V3";
        gen = ((struct lov_user_md_v3 *) lov_buf)->lmm_layout_gen;
        break;
    case LOV_USER_MAGIC_SPECIFIC:
        magic_str = "LOV_USER_MAGIC_SPECIFIC";
        gen = ((struct lov_user_md_v3 *) lov_buf)->lmm_layout_gen;
        break;
#ifdef HAVE_LOV_USER_MAGIC_FOREIGN
    case LOV_USER_MAGIC_FOREIGN:
        magic_str = "LOV_USER_MAGIC_FOREIGN";
        gen = -1;
        break;
#endif
    default:
        errno = EINVAL;
        return -1;
    }

    rc = fill_string_pair("magic", magic_str, &pairs[subcount++], _values);
    if (rc)
        return -1;

    rc = fill_uint32_pair("gen", gen, &pairs[subcount++], _values);
    if (rc)
        return -1;

    return subcount;
}

/**
 * Retrieve an entry's lov_user_md struct by using an ioctl.
 *
 * @param fd file descriptor of the entry
 *
 * @return   lov_user_md struct of the entry, or NULL
 */
static void *
get_lov_user_md(int fd)
{
    struct lov_user_md *lum;
    int rc = 0;
    char *tmp;

    tmp = xmalloc(XATTR_SIZE_MAX * sizeof(*tmp));

    memset(tmp, 0, XATTR_SIZE_MAX);
    lum = (struct lov_user_md *)tmp;

    rc = ioctl(fd, LL_IOC_LOV_GETSTRIPE, (void *)lum);
    if (rc) {
        free(tmp);
        return NULL;
    }

    return (void *) lum;
}

/**
 * Retrieve an entry's layout from lov_user_md struct.
 *
 * @param lov_buf   lov_user_md struct of the entry we want the layout of
 * @param is_dir    boolean to indicate if it's a directory or not
 *
 * @return          layout of the entry, or NULL
 */
static struct llapi_layout *
get_data_striping(const char *lov_buf, bool is_dir)
{
    struct llapi_layout *layout;
    struct lov_user_md *lum;
    int lum_size;

    lum = (struct lov_user_md *) lov_buf;

    lum_size = lov_user_md_size(lum->lmm_stripe_count, lum->lmm_magic);
#ifdef HAVE_LLAPI_LAYOUT_GET_CHECK
    layout = llapi_layout_get_by_xattr(lum, lum_size,
                                       is_dir ? 0 : LLAPI_LAYOUT_GET_CHECK);
#else
    (void) is_dir;
    layout = llapi_layout_get_by_xattr(lum, lum_size, 0);
#endif
    if (!layout)
        return NULL;

    return layout;
}

/**
 * Prepare lov extended attribute to be used by the llapi.
 *
 * The "trusted.lov" extended attribute may have additional unused fields on mdt
 * that are not present in the lustre volume.
 * If its value comes from the mdt, we need to clean it before using it with the
 * llapi.
 *
 * The approach used here was to just reduce the announced size of entries in
 * the structs. That way the code stays readable and the unused data is skipped
 * safely by llapi functions.
 *
 * The implemented behaviour was deduced from the way the function lov_lsm_pack
 * (found in the file lustre/lov/lov_pack.c) works.
 *
 * Since the internal Lustre implementation could change, this solution is not
 * optimal and may need to be modified but Lustre does not provide any way to
 * do this without reimplementing this behaviour.
 *
 * @param lum       value of the lov extended attribute
 *
 * @return          -1 if an error occured (and errno is set), 0 otherwise
 */
static int
sanitize_lov_xattr(struct lov_user_md *lum)
{
    struct lov_comp_md_entry_v1 *curr_entry;
    struct lov_user_md *curr_entry_lum;
    struct lov_comp_md_v1 *lcm;
    __u32 expected_size;
    __u32 curr_size;
    __u32 size_diff;

    // no problems with simple layouts
    if (lum->lmm_magic == LOV_MAGIC_V1 || lum->lmm_magic == LOV_MAGIC_V3)
        return 0;

    if (lum->lmm_magic != LOV_MAGIC_COMP_V1) {
        errno = EINVAL;
        return -1;
    }

    lcm = (void *)lum;
    for(int i = 0; i < lcm->lcm_entry_count; i++) {
        curr_entry = &(lcm->lcm_entries[i]);
        curr_size = curr_entry->lcme_size;
        curr_entry_lum = (void *)lum + curr_entry->lcme_offset;

        if(!(curr_entry->lcme_flags & LCME_FL_INIT)) {
            expected_size = lov_user_md_size(0, curr_entry_lum->lmm_magic);
            size_diff = curr_size - expected_size;
            if(size_diff < 0) {
                errno = EINVAL;
                return -1;
            }
            curr_entry->lcme_size -= size_diff;
            lcm->lcm_size -= size_diff;
        }
    }
    return 0;
}

/**
 * Record a file's layout attributes:
 *  - main flags
 *  - magic number and layout generation if the file is regular
 *  - mirror_count if the file is composite
 *  - per component:
 *    - stripe_count
 *    - stripe_size
 *    - pattern
 *    - component flags
 *    - pool
 *    - ost
 *    - if the file is composite, 3 more attributes:
 *      - mirror_id
 *      - begin
 *      - end
 *
 * @param fd        file descriptor to check
 * @param pairs     list of pairs to fill
 *
 * @return          number of filled \p pairs
 */
static int
xattrs_get_layout(int fd, struct rbh_value_pair *pairs, int available_pairs)
{
    struct lov_user_md *lum = NULL;
    struct llapi_layout *layout;
    uint16_t mirror_count = 0;
    struct comp_attrs cattrs;
    int required_pairs = 0;
    int save_errno = 0;
    uint32_t nb_comp;
    int subcount = 0;
    uint32_t flags;
    int rc;

    if (!S_ISREG(mode) && !S_ISDIR(mode))
        /* no layout to fetch for links, block device, character device,
         * fifo and socket
         */
        return 0;

    if (S_ISREG(mode))
        required_pairs = 3;
    else
        required_pairs = 1;

    if (available_pairs < required_pairs)
        return -1;

    if (fd == -1) {
        for (int i = 0; i < *_inode_xattrs_count; i++) {
            if (!strcmp(_inode_xattrs[i].key, "trusted.lov")) {
                lum = malloc(_inode_xattrs[i].value->binary.size);
                memcpy(lum, _inode_xattrs[i].value->binary.data,
                       _inode_xattrs[i].value->binary.size);
                break;
            }
        }
    } else {
        /**
         * The ldiskfs backend calls the enricher with fd = -1 and this will
         * fail regardless so we just skip it in this case.
         */
        lum = (struct lov_user_md *) get_lov_user_md(fd);
    }

    if (!lum && fd == -1) {
        errno = ENODATA;
        return -1;
    }

    if (lum == NULL)
        /* If lum is NULL and errno is ENODATA, that means the ioctl failed
         * because there is no default striping on the directory.
         */
        return (S_ISDIR(mode) && errno == ENODATA) ? 0 : -1;

    rc = sanitize_lov_xattr(lum);
    if (rc) {
        free(lum);
        errno = EINVAL;
        return -1;
    }

    layout = get_data_striping((void *) lum, S_ISDIR(mode));
    if (layout == NULL) {
        free(lum);
        errno = EINVAL;
        return -1;
    }

    rc = llapi_layout_flags_get(layout, &flags);
    if (rc)
        goto err;

    rc = fill_uint32_pair("flags", flags, &pairs[subcount++], _values);
    if (rc)
        goto err;

    if (S_ISREG(mode)) {
        /* Magic number and generation are only meaningful for actual layouts,
         * not the default layout stored in the directory.
         */
        rc = xattrs_get_magic_and_gen((void *) lum, &pairs[subcount]);
        if (rc < 0)
            goto err;

        subcount += rc;
    }

    available_pairs -= subcount;

    if (llapi_layout_is_composite(layout)) {
        struct lov_comp_md_v1 *v1;
        uint32_t state;

        // we need to fill 2 pairs here: mirror_count and mirror_state
        if (available_pairs < 2) {
            errno = EOVERFLOW;
            return -1;
        }

        rc = llapi_layout_mirror_count_get(layout, &mirror_count);
        if (rc)
            goto err;

        rc = fill_uint32_pair("mirror_count", mirror_count, &pairs[subcount++],
                              _values);
        if (rc)
            goto err;

        v1 = (struct lov_comp_md_v1 *) lum;
        state = v1->lcm_flags & LCM_FL_FLR_MASK;

        rc = fill_uint32_pair("mirror_state", state, &pairs[subcount++],
                              _values);
        if (rc)
            goto err;

        nb_comp = 0;
        rc = llapi_layout_comp_iterate(layout, &layout_get_nb_comp, &nb_comp);
        if (rc)
            goto err;

        available_pairs -= 2;

    } else {
        nb_comp = 1;
    }

    if (available_pairs < 1) {
        errno = EOVERFLOW;
        return -1;
    }
    rc = fill_uint32_pair("comp_count", nb_comp, &pairs[subcount++], _values);
    if (rc)
        goto err;
    available_pairs -= 1;

    rc = comp_attrs_init(&cattrs, llapi_layout_is_composite(layout), nb_comp);
    if (rc)
        goto err;

    rc = comp_attrs_collect(layout, &cattrs);
    if (rc)
        goto free_cattrs;

    rc = comp_attrs_fill_pairs(&cattrs, &pairs[subcount], available_pairs);
    if (rc < 0)
        goto free_cattrs;

    subcount += rc;
    rc = 0;

free_cattrs:
    save_errno = errno;
    comp_attrs_destroy(&cattrs);

err:
    save_errno = save_errno ? : errno;
    llapi_layout_free(layout);
    free(lum);
    errno = save_errno;
    return rc ? rc : subcount;
}

/**
 * Initialize \p state to collect up to \p capacity values
 */
static void
comp_attr_state_init(struct comp_attr_state *state, size_t capacity)
{
    state->values = xmalloc(capacity * sizeof(*state->values));
    state->length = 0;
    state->capacity = capacity;
    state->present = false;
}

/**
 * Free the values array of \p state
 */
static void
comp_attr_state_destroy(struct comp_attr_state *state)
{
    free(state->values);
}

static int
xattrs_get_mdt_info(int fd, struct rbh_value_pair *pairs, int available_pairs)
{
    int required_pairs = 0;
    int subcount = 0;
    int rc = 0;

    if (S_ISDIR(mode))
        required_pairs = 5;
    else if (S_ISREG(mode))
        required_pairs = 1;

    if (available_pairs < required_pairs)
        return -1;

    if (S_ISDIR(mode)) {
        /* Fetch meta data striping for directories only */
        struct comp_attr_state child_mdt_idx;
        struct lmv_user_mds_data *objects;
        struct lmv_user_md *lum;
        int stripe_count = 256;
        int save_errno = 0;

        /* This is how it is done in Lustre, initiate the lmv_user_md
         * structure to the correct magic number and a default stripe_count of
         * 256, do the ioctl which will fail because the stripe_count/size is
         * invalid, update the stripe_count, reallocate the structure, and do
         * the ioctl again.
         */
again:
        lum = xcalloc(1,
                      lmv_user_md_size(stripe_count, LMV_USER_MAGIC_SPECIFIC));
        lum->lum_magic = LMV_MAGIC_V1;
        lum->lum_stripe_count = stripe_count;

        rc = ioctl(fd, LL_IOC_LMV_GETSTRIPE, lum);
        if (rc) {
            if (errno == E2BIG)
                stripe_count = lum->lum_stripe_count;

            save_errno = errno;
            free(lum);
            errno = save_errno;

            switch (errno) {
            case E2BIG:
                goto again;
            case ENODATA:
                rc = fill_uint32_pair("mdt_count", 1,
                                      &pairs[subcount++], _values);
                if (rc)
                    return -1;

                goto get_mdt_idx;
            default:
                return rc;
            }
            __builtin_unreachable();
        }

        comp_attr_state_init(&child_mdt_idx, lum->lum_stripe_count);

        objects = lum->lum_objects;

        for (uint32_t i = 0; i < lum->lum_stripe_count; i++)
            child_mdt_idx.values[i] =
                create_uint32_value(objects[i].lum_mds);
        child_mdt_idx.length = lum->lum_stripe_count;

        rc = lustre_fill_sequence_pair("child_mdt_idx", child_mdt_idx.values,
                                       child_mdt_idx.length,
                                       &pairs[subcount++]);
        save_errno = errno;
        comp_attr_state_destroy(&child_mdt_idx);
        errno = save_errno;
        if (rc)
            goto free_lum;

        /* TODO: change this to "mdt_hash_type" when modifying the structure of
         * the Lustre attributes (i.e. "xattrs.mdt : { child_mdt_idx, hash_type,
         * hash_flags, count }")
         */
        rc = fill_uint32_pair("mdt_hash",
                              lum->lum_hash_type & LMV_HASH_TYPE_MASK,
                              &pairs[subcount++], _values);
        if (rc)
            goto free_lum;

        rc = fill_uint32_pair("mdt_hash_flags",
                              lum->lum_hash_type & ~LMV_HASH_TYPE_MASK,
                              &pairs[subcount++], _values);
        if (rc)
            goto free_lum;

        rc = fill_uint32_pair("mdt_count", lum->lum_stripe_count,
                              &pairs[subcount++], _values);

free_lum:
        save_errno = errno;
        free(lum);
        errno = save_errno;
        if (rc)
            return -1;
    }

get_mdt_idx:
    if (S_ISREG(mode) || S_ISDIR(mode)) {
        int32_t mdt;

        rc = llapi_file_fget_mdtidx(fd, &mdt);
        if (rc)
            return -1;

        rc = fill_int32_pair("mdt_index", mdt, &pairs[subcount++], _values);
        if (rc)
            return -1;
    }

    return subcount;
}

static int
_get_attrs(struct rbh_entry_info *entry_info,
           int (*attrs_funcs[])(int, struct rbh_value_pair *, int),
           int nb_attrs_funcs,
           struct rbh_value_pair *pairs,
           int available_pairs,
           struct rbh_sstack *values)
{
    int count = 0;
    int subcount;
    int rc = 0;

    _inode_xattrs_count = entry_info->inode_xattrs_count;
    _inode_xattrs = entry_info->inode_xattrs;
    mode = entry_info->statx->stx_mode;
    _values = values;

    for (int i = 0; i < nb_attrs_funcs; ++i) {
        subcount = attrs_funcs[i](*entry_info->fd, &pairs[count],
                                  available_pairs);
        if (subcount == -1) {
            /* XXX: do we go one step further and never return -1 in the
             * attrs_funcs but only the number of actual pairs filled, even on
             * error ?
             */
            rc = -1;
            continue;
        }

        available_pairs -= subcount;
        count += subcount;
    }

    return rc == -1 ? rc : count;
}

static int
lustre_attrs_get_no_fid(struct rbh_entry_info *entry_info,
                        struct rbh_value_pair *pairs,
                        int available_pairs,
                        struct rbh_sstack *values)
{
    int (*xattrs_funcs[])(int, struct rbh_value_pair *, int) = {
        xattrs_get_hsm, xattrs_get_layout, xattrs_get_mdt_info,
        xattrs_get_project_id
    };

    return _get_attrs(entry_info, xattrs_funcs,
                      sizeof(xattrs_funcs) / sizeof(xattrs_funcs[0]),
                      pairs, available_pairs, values);
}

static int
lustre_attrs_get_layout(struct rbh_entry_info *entry_info,
                        struct rbh_value_pair *pairs,
                        int available_pairs,
                        struct rbh_sstack *values)
{
    int (*xattrs_funcs[])(int, struct rbh_value_pair *, int) = {
        xattrs_get_layout,
    };

    return _get_attrs(entry_info, xattrs_funcs,
                      sizeof(xattrs_funcs) / sizeof(xattrs_funcs[0]),
                      pairs, available_pairs, values);
}

static int
lustre_attrs_get_all(struct rbh_entry_info *entry_info,
                     struct rbh_value_pair *pairs,
                     int available_pairs,
                     struct rbh_sstack *values)
{
    int (*xattrs_funcs[])(int, struct rbh_value_pair *, int) = {
        xattrs_get_fid, xattrs_get_hsm, xattrs_get_layout, xattrs_get_mdt_info,
        xattrs_get_project_id
    };

    return _get_attrs(entry_info, xattrs_funcs,
                      sizeof(xattrs_funcs) / sizeof(xattrs_funcs[0]),
                      pairs, available_pairs, values);
}

static struct rbh_value *
lustre_get_default_dir_stripe(int fd, uint64_t flags)
{
    struct llapi_layout *layout = NULL;
    struct lov_user_md *lum;
    struct rbh_value *value;

    assert(flags & RBH_LEF_DIR_LOV);

    if (flags & ~(RBH_LEF_LUSTRE | RBH_LEF_ALL)) {
        /* Unsupported flag */
        errno = ENOTSUP;
        return NULL;
    }

    value = xmalloc(sizeof(*value));

    lum = (struct lov_user_md *) get_lov_user_md(fd);

    if (lum != NULL)
        layout = get_data_striping((void *) lum, true);

    if (flags & RBH_LEF_STRIPE_COUNT) {
        if (!layout)
            value->uint64 = 0;
        else if (llapi_layout_stripe_count_get(layout, &value->uint64))
            return NULL;

        value->type = RBH_VT_UINT64;

    } else if (flags & RBH_LEF_STRIPE_SIZE) {
        if (!layout)
            value->uint64 = 0;
        else if (llapi_layout_stripe_size_get(layout, &value->uint64))
            return NULL;

        value->type = RBH_VT_UINT64;

    } else if (flags & RBH_LEF_STRIPE_PATTERN) {
        if (!layout)
            value->uint64 = 0;
        else if (llapi_layout_pattern_get(layout, &value->uint64))
            return NULL;

        value->type = RBH_VT_UINT64;
    }

    return value;
}

static struct rbh_value *
lustre_get_fid_from_path(struct rbh_entry_info *einfo)
{
    struct rbh_value *value;
    const char *path = NULL;
    struct rbh_id *id;
    struct lu_fid fid;
    int rc;

    for (int i = 0; i < *(einfo->inode_xattrs_count); ++i) {
        if (strcmp(einfo->inode_xattrs[i].key, "path") != 0)
            continue;

        assert(einfo->inode_xattrs[i].value->type == RBH_VT_STRING);
        path = einfo->inode_xattrs[i].value->string;
        break;
    }

    if (path == NULL)
        return NULL;

    rc = llapi_path2fid(path, &fid);
    if (rc) {
        fprintf(stderr, "Error while using llapi_path2fid\n");
        return NULL;
    }

    id = rbh_id_from_lu_fid(&fid);
    if (id == NULL)
        return NULL;

    value = malloc(sizeof(*value));
    if (value == NULL)
        return NULL;

    value->type = RBH_VT_BINARY;
    value->binary.data = id->data;
    value->binary.size = id->size;

    return value;
}

    /*--------------------------------------------------------------------*
     |                          extension enricher                        |
     *--------------------------------------------------------------------*/

int
rbh_lustre_enrich(struct rbh_entry_info *einfo, uint64_t flags,
                  struct rbh_value_pair *pairs,
                  size_t pairs_count,
                  struct rbh_sstack *values)
{
    if (!rbh_attr_is_lustre(flags))
        /* No lustre flags to retrieve */
        return 0;

    if (flags == (RBH_LEF_LUSTRE | RBH_LEF_ALL_NOFID))
        return lustre_attrs_get_no_fid(einfo, pairs, pairs_count, values);
    else if (flags == 0 || flags == (RBH_LEF_LUSTRE | RBH_LEF_ALL))
        return lustre_attrs_get_all(einfo, pairs, pairs_count, values);

    if (flags & RBH_LEF_LAYOUT)
        return lustre_attrs_get_layout(einfo, pairs, pairs_count, values);

    if (flags & RBH_LEF_DIR_LOV) {
        pairs->value = lustre_get_default_dir_stripe(*einfo->fd, flags);
        if (!pairs->value)
            return -1;

        return 1;
    }

    if (flags & RBH_LEF_FID) {
        pairs->value = lustre_get_fid_from_path(einfo);
        if (!pairs->value)
            return -1;

        return 1;
    }

    return 0;
}
