/* This file is part of RobinHood
 * Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
 *                    alternatives
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include <glib.h>
#include <robinhood.h>

/* Per-batch cache of the parents' paths: entries of a batch often share
 * their parent, and paths are only written at the end of a batch, so a
 * parent without a path stays without one for the whole batch.
 */
struct rbh_update_context {
    GHashTable *parents; /* parent ids to parent fsentries */
};

void
rbh_update_context_clear(struct rbh_update_context *ctx);

int
remove_children_path(struct rbh_backend *backend, struct rbh_fsentry *entry,
                     struct rbh_list_node *batches);

struct rbh_mut_iterator *
get_next_batch(struct rbh_backend *backend, struct rbh_list_node *batches);

struct rbh_fsevent *
get_entry_path(struct rbh_backend *backend, struct rbh_fsentry *entry,
               struct rbh_update_context *ctx);

int
chunkify_update(struct rbh_iterator *iter, struct rbh_backend *backend);
