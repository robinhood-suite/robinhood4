/* This file is part of RobinHood
 * Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
 *                    alternatives
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#ifndef RBH_LUSTRE_FSEVENTS_INTERNALS_H
#define RBH_LUSTRE_FSEVENTS_INTERNALS_H

#include <stdbool.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <pthread.h>

#include <lustre/lustreapi.h>

#include <robinhood/list.h>
#include <robinhood/iterator.h>
#include <robinhood/source.h>
#include <robinhood/stats.h>

/** Use the changelog enum from Lustre to determine the number of changelogs
 *  we should handle.
 *
 *  At the time of writing this, CL_LAST = 25.
 */
struct lustre_source_md {
    size_t changelog_count[CL_LAST];
};

int
print_lustre_source_md(struct rbh_fsevents_metadata *fsevents_md,
                       char *message, size_t *message_avail_size);

struct rbh_value_map *
convert_lustre_source_md(struct rbh_fsevents_metadata *fsevents_md);

/** This structure contains all the information of one batch (or,
 *  without deduplication, of one changelog record) sent to enrichment. It
 *  contains the last changelog index read for it, and the number of
 *  acknowledgements still required before it can be cleared.
 */
struct source_batch_node {
    struct rbh_list_node link;
    uint64_t first_batch_id;       /** Id of the first batch of the changelog
                                    *  record (the batch itself with
                                    *  deduplication)
                                    */
    uint64_t last_batch_id;        /** Id of the last batch of the changelog
                                    *  record (the batch itself with
                                    *  deduplication)
                                    */
    uint64_t last_changelog_index; /** Index of the last changelog index read */
    size_t ack_required;           /** Number of acknowledgements still
                                    *  required before the changelog record
                                    *  can be cleared: one per non-empty
                                    *  sub-batch of the batch with
                                    *  deduplication, one per fsevent of the
                                    *  record without
                                    */
};

struct lustre_changelog_iterator {
    struct rbh_iterator iterator;

    void *reader;
    struct rbh_backend *backend;
    struct rbh_iterator *fsevents_iterator;

    char *username;
    char *mdt_name;
    int32_t source_mdt_index;
    uint64_t last_changelog_index;
    uint64_t last_batch_changelog_index;
    uint64_t max_changelog;
    /* Whether the changelog stream is exhausted: set when no more records
     * can be read, reset when one is received. Read by the acknowledgers
     * to know if the record being read may still generate new batches,
     * hence the atomicity. */
    _Atomic bool empty;

    /* Reference to the batch of the changelog record currently being read,
     * to avoid iterating over the list of batches each time a record
     * generates a new fsevent.
     */
    struct source_batch_node *curr_batch;

    FILE *dump_file;

    struct rbh_fsevents_metadata *fsevents_md;
};

struct lustre_source {
    struct source source;

    /** List of all the batch sent to enrichment */
    struct rbh_list_node *batch_list;
    pthread_mutex_t batch_lock;
    /** Current batch id */
    uint64_t batch_id;
    struct lustre_changelog_iterator events;
};

void lustre_changelog_save_batch(void *source, size_t ack_required,
                                 bool dedup);

void lustre_changelog_ack_batch(void *source, uint64_t batch_id,
                                struct rbh_backend *backend);

void lustre_changelog_clear_acked_records(void *source,
                                          struct rbh_backend *backend);

const void *
lustre_changelog_iter_next(void *iterator);

void
lustre_changelog_iter_destroy(void *iterator);

#endif
