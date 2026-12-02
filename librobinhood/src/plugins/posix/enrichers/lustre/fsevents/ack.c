/* This file is part of RobinHood
 * Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
 *                    alternatives
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include <error.h>

#include <robinhood/utils.h>

#include "lustre_utils.h"

/** How the batch save/ack works:
 *
 *  When we send a batch for enrichment, we call the lustre_changelog_save_batch
 *  function to record the last changelog index for that batch. When a thread
 *  finishes enriching its sub-batch, it calls the lustre_changelog_ack_batch
 *  function, which decrements the ack_required counter. If ack_required reaches
 *  0, it means that all threads have finished enriching the batch, and the
 *  changelogs for that batch can be acknowledged.
 *
 *  However, there’s a trickier case where a newer batch might finish before an
 *  older one. In that case, we need to check if there is no older batches that
 *  aren't done before acknowledging the changelog.
 *
 *  Without deduplication, each fsevent of a changelog record is its own
 *  batch: a record spans a range of batch ids, and every batch of that range
 *  must be acknowledged before the record can be cleared. The record
 *  currently being read is never cleared, as it may still generate new
 *  batches.
 */
void lustre_changelog_save_batch(void *source, size_t ack_required,
                                        bool dedup)
{
    struct lustre_changelog_iterator *events;
    struct lustre_source *lustre = source;
    struct source_batch_node *new_node;

    events = &lustre->events;

    if (events->username == NULL)
        return;

    /** Without deduplication, each changelog generates fsevents, and each
     *  fsevent is treated as a batch. A changelog record must not be
     *  acknowledged before every fsevent it generated has been processed:
     *  each new fsevent of the current record extends the range of batches
     *  of that record and requires one more acknowledgement. There is no
     *  current record before the first batch is saved.
     */
    if (!dedup && events->curr_batch != NULL &&
        events->last_batch_changelog_index == events->last_changelog_index) {
        /* A consumer may already be acknowledging a batch of that record:
         * the update must not be lost. */
        pthread_mutex_lock(&lustre->batch_lock);
        events->curr_batch->last_batch_id++;
        events->curr_batch->ack_required++;
        pthread_mutex_unlock(&lustre->batch_lock);
        lustre->batch_id++;
        return;
    }

    new_node = xmalloc(sizeof(*new_node));
    new_node->first_batch_id = lustre->batch_id;
    new_node->last_batch_id = lustre->batch_id;
    /* We need to do last_changelog_index - 1 because with the dedup we always
     * try to read the next changelog until the batch is full. If the batch is
     * full, the last changelog is kept in memory.
     */
    if (dedup && !events->empty)
        new_node->last_changelog_index = events->last_changelog_index - 1;
    else
        new_node->last_changelog_index = events->last_changelog_index;

    new_node->ack_required = ack_required;

    pthread_mutex_lock(&lustre->batch_lock);
    rbh_list_add_tail(lustre->batch_list, &new_node->link);
    /* curr_batch is read by the acknowledgers: publish it with the list. */
    events->curr_batch = new_node;
    pthread_mutex_unlock(&lustre->batch_lock);

    lustre->batch_id++;
    events->last_batch_changelog_index = events->last_changelog_index;
}

static int
lustre_changelog_set_last_read(void *iterator, uint64_t last_changelog_index,
                               struct rbh_backend *backend)
{
    struct rbh_value_pair last_read_pair, mdt_pair, fsevents_pair;
    struct lustre_changelog_iterator *records = iterator;
    struct rbh_value *last_read_value;
    struct rbh_value *map, *mdt_map;
    struct rbh_value_map value_map;
    int rc = 0;

    if (backend == NULL)
        /* Without a backend as destination, there is nowhere to persist
         * the last changelog index read.
         */
        return 0;

    last_read_value = rbh_value_uint64_new(last_changelog_index);

    last_read_pair.key = "last_read";
    last_read_pair.value = last_read_value;

    mdt_map = rbh_value_map_new(&last_read_pair, 1);

    mdt_pair.key = records->mdt_name;
    mdt_pair.value = mdt_map;

    map = rbh_value_map_new(&mdt_pair, 1);

    fsevents_pair.key = "fsevents_source";
    fsevents_pair.value = map;
    value_map.pairs = &fsevents_pair;
    value_map.count = 1;

    rc = rbh_backend_insert_info(backend, &value_map);

    free(last_read_value);
    free(mdt_map);
    free(map);

    return errno != ENOTSUP ? rc : 0;
}

/** Clear a fully acknowledged record from the list of batches, acknowledge
 *  its last changelog index, and save the new last changelog index read.
 *
 *  The batch lock must be held.
 */
static void
clear_batch_node(struct lustre_source *lustre, struct source_batch_node *elem,
                 struct rbh_backend *backend)
{
    int rc;

    rbh_list_del(&elem->link);

    rc = llapi_changelog_clear(lustre->events.mdt_name,
                               lustre->events.username,
                               elem->last_changelog_index);
    if (rc < 0)
        error(EXIT_FAILURE, errno, "llapi_changelog_clear");

    rc = lustre_changelog_set_last_read(&lustre->events,
                                        elem->last_changelog_index, backend);
    if (rc < 0)
        error(EXIT_FAILURE, -rc, "Failed to set last changelog read in info");

    /* Do not leave curr_batch dangling on the freed record: a subsequent
     * batch of the same record must create a new entry instead of
     * extending a freed one. */
    if (elem == lustre->events.curr_batch)
        lustre->events.curr_batch = NULL;

    free(elem);
}

void lustre_changelog_ack_batch(void *source, uint64_t batch_id,
                                struct rbh_backend *backend)
{
    struct lustre_source *lustre = source;
    struct source_batch_node *elem, *tmp;
    bool can_clear = true;

    if (lustre->events.username == NULL)
        return;

    pthread_mutex_lock(&lustre->batch_lock);

    /** Every acknowledged batch brings its changelog record closer to being
     *  acknowledged itself. A record is only cleared once all of its batches
     *  have been acknowledged, once no older record still waits for an
     *  acknowledgement (clearing a changelog index also clears every older
     *  record), and once it has been read entirely: the record currently
     *  being read may still generate new batches.
     */
    rbh_list_foreach_safe(lustre->batch_list, elem, tmp, link) {
        if (elem->first_batch_id <= batch_id &&
            batch_id <= elem->last_batch_id)
            elem->ack_required--;

        if (elem->ack_required == 0 && can_clear &&
            (elem != lustre->events.curr_batch || lustre->events.empty)) {
            clear_batch_node(lustre, elem, backend);
        } else if (elem->ack_required > 0 ||
                   elem == lustre->events.curr_batch) {
            /* This record is not fully acknowledged, or may still generate
             * new batches: no newer record can be cleared. */
            can_clear = false;
            if (elem->first_batch_id > batch_id)
                break;
        }
    }

    pthread_mutex_unlock(&lustre->batch_lock);
}

/** Clear every fully acknowledged record, from the oldest one to the first
 *  one still waiting for an acknowledgement.
 *
 *  A record is never cleared by a batch acknowledgement while it is being
 *  read, as it may still generate new batches. This pass runs once the
 *  whole run is over and every worker stopped: no new batch can be saved
 *  anymore, so even the record being read can be cleared if all of its
 *  batches were acknowledged. The records still waiting for an
 *  acknowledgement (e.g. after a failed batch) are left in the changelog
 *  and replayed on the next run.
 */
void
lustre_changelog_clear_acked_records(void *source, struct rbh_backend *backend)
{
    struct lustre_source *lustre = source;
    struct source_batch_node *elem, *tmp;

    if (lustre->events.username == NULL)
        return;

    pthread_mutex_lock(&lustre->batch_lock);

    rbh_list_foreach_safe(lustre->batch_list, elem, tmp, link) {
        /* Clearing a changelog index also clears every older record: stop
         * at the first record still waiting for an acknowledgement. */
        if (elem->ack_required > 0)
            break;

        clear_batch_node(lustre, elem, backend);
    }

    pthread_mutex_unlock(&lustre->batch_lock);
}
