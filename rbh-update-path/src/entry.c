/* This file is part of RobinHood
 * Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
 *                    alternatives
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include <glib.h>

#include "rbh_update_path.h"
#include "utils.h"

#include <robinhood.h>

static struct rbh_fsentry *
get_entry_parent(struct rbh_backend *backend, struct rbh_fsentry *entry)
{
    const struct rbh_filter_projection proj = {
        .fsentry_mask = RBH_FP_ID | RBH_FP_PARENT_ID | RBH_FP_NAME |
                        RBH_FP_NAMESPACE_XATTRS,
        .statx_mask = 0,
    };
    struct rbh_metadata metadata = { 0 };
    const struct rbh_filter_field *field;
    struct rbh_fsentry *parent;
    struct rbh_filter *filter;

    field = str2filter_field("id");
    filter = rbh_filter_compare_binary_new(RBH_FOP_EQUAL, field,
                                           entry->parent_id.data,
                                           entry->parent_id.size);
    if (filter == NULL)
        error(EXIT_FAILURE, errno, "failed to create filter");

    parent = rbh_backend_filter_one(backend, filter, &proj, &metadata);

    free(filter);

    return parent;
}

static guint
parent_id_hash(gconstpointer key)
{
    return rbh_id_hash(key);
}

static gboolean
parent_id_equals(gconstpointer first, gconstpointer second)
{
    return rbh_id_equal(first, second);
}

/* Paths are only written at the end of a batch: a parent cached as "no
 * path" may well have one in the next batch, so the cache is emptied
 * between batches.
 */
void
rbh_update_context_clear(struct rbh_update_context *ctx)
{
    g_clear_pointer(&ctx->parents, g_hash_table_destroy);
}

static const struct rbh_value *
get_parent_path(struct rbh_backend *backend, struct rbh_fsentry *entry,
                struct rbh_update_context *ctx)
{
    const struct rbh_value *path;
    struct rbh_fsentry *parent;

    if (ctx->parents == NULL)
        /* The table owns the parents: it frees them with free(). */
        ctx->parents = g_hash_table_new_full(parent_id_hash, parent_id_equals,
                                             NULL, free);

    parent = g_hash_table_lookup(ctx->parents, &entry->parent_id);
    if (parent == NULL) {
        parent = get_entry_parent(backend, entry);
        if (parent == NULL) {
            /* Skip this entry if it doesn't have a parent, will be updated
             * later
             */
            if (errno == ENODATA)
                return NULL;

            if (errno == RBH_BACKEND_ERROR)
                error(EXIT_FAILURE, 0, "%s", rbh_backend_error);
            else
                error(EXIT_FAILURE, errno,
                      "failed to get the parent of '%s'", entry->name);
        }

        /* The key points into "parent": it dies with its value, which the
         * table frees.
         */
        g_hash_table_insert(ctx->parents, &parent->id, parent);
    }

    /* NULL: the parent has no path, the entry will be updated later */
    path = rbh_fsentry_find_ns_xattr(parent, "path");
    if (path == NULL) {
        errno = ENODATA;
        return NULL;
    }

    return path;
}

struct rbh_fsevent *
get_entry_path(struct rbh_backend *backend, struct rbh_fsentry *entry,
               struct rbh_update_context *ctx)
{
    const struct rbh_value *value_path;
    struct rbh_fsevent *fsevent;

    value_path = get_parent_path(backend, entry, ctx);
    if (value_path == NULL)
        return NULL;

    fsevent = generate_fsevent_update_path(entry, value_path);

    return fsevent;
}
