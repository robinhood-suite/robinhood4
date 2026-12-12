/* This file is part of RobinHood
 * Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
 *                    alternatives
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "utils.h"
#include "rbh_update_path.h"

#include <robinhood.h>

static struct rbh_mut_iterator *
get_entry_children(struct rbh_backend *backend, struct rbh_fsentry *entry)
{
    const struct rbh_filter_field *field;
    struct rbh_filter *filter;

    field = str2filter_field("parent-id");
    filter = rbh_filter_compare_binary_new(RBH_FOP_EQUAL, field,
                                           entry->id.data, entry->id.size);
    if (filter == NULL)
        error(EXIT_FAILURE, errno, "failed to create filter");

    return get_entries(backend, filter);
}

/* The next batch is made of the children of the first queued directory,
 * fetched again when its turn comes: keeping them in memory since the
 * removal of their path would make the memory usage grow with the size
 * of a whole level of the subtree.
 */
struct rbh_mut_iterator *
get_next_batch(struct rbh_backend *backend, struct rbh_list_node *batches)
{
    struct rbh_mut_iterator *children;
    struct rbh_fsentry *parent;

    parent = get_data_list(batches);
    if (parent == NULL)
        return NULL;

    children = get_entry_children(backend, parent);
    free(parent);

    return children;
}

/* Remove the paths of the children of "entry" -- they hold the prefix of
 * before the rename and would never be picked up again otherwise, the
 * mirror only returns entries without a path -- and queue "entry" so its
 * children get their new path in a later batch, once its own path has
 * been written.
 *
 * Takes ownership of "entry": it is freed when its children are fetched,
 * by get_next_batch().
 */
int
remove_children_path(struct rbh_backend *backend, struct rbh_fsentry *entry,
                     struct rbh_list_node *batches)
{
    struct rbh_list_node *fsevents;
    struct rbh_mut_iterator *children;
    struct rbh_iterator *update_iter;
    int rc;

    children = get_entry_children(backend, entry);

    fsevents = xmalloc(sizeof(*fsevents));
    rbh_list_init(fsevents);

    while (true) {
        struct rbh_fsevent *fsevent;
        struct rbh_fsentry *child = rbh_mut_iter_next(children);

        if (child == NULL) {
            if (errno == ENODATA)
                break;

            if (errno == RBH_BACKEND_ERROR)
                error(EXIT_FAILURE, 0, "%s", rbh_backend_error);
            else
                error(EXIT_FAILURE, errno, "failed to retrieve child");
        }

        fsevent = generate_fsevent_ns_xattrs(child, NULL);
        add_data_list(fsevents, fsevent);

        /* The fsevent holds a copy of the child's id, parent id and name:
         * the fsentry is not needed anymore.
         */
        free(child);
    }

    rbh_mut_iter_destroy(children);

    if (rbh_list_empty(fsevents)) {
        free(fsevents);
    } else {
        update_iter = _rbh_iter_list(fsevents);
        rc = chunkify_update(update_iter, backend);
        if (rc)
            return -1;
    }

    /* Queue the entry: its children will be updated once its own path has
     * been written, at the end of the current batch.
     */
    add_data_list(batches, entry);

    return 0;
}
