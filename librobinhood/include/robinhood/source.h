/* This file is part of RobinHood
 * Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
 *                    alternatives
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#ifndef ROBINHOOD_SOURCE_H
#define ROBINHOOD_SOURCE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <robinhood/backend.h>
#include <robinhood/iterator.h>

/** @file
 * Sources of fsevents, eg. a changelog reader.
 *
 * A source is an iterator over the fsevents it reads from a filesystem.
 * It is typically provided by a backend, so tools can get one at runtime
 * by importing it from the backend's library.
 */

/**
 * A source of fsevents
 *
 * Besides the iteration over the fsevents it produces, a source can be
 * notified of the processing of the batches built from them: the consumer
 * of the fsevents calls save_batch() when a batch is built, ack_batch()
 * when it has been fully processed, and clear_acked_records() at the end
 * of the run, so the source can acknowledge what it read (cf. changelogs
 * for Lustre) and persist its position for the next run.
 */
struct source {
    /** An iterator over the fsevents of the source */
    struct rbh_iterator fsevents;
    /** A unique name (mostly for logging and statistics purposes) */
    const char *name;

    /** Callback to save all the information (cf. changelogs for Lustre)
     *  the source has read to create a batch. The information saved will
     *  be used by the ack_batch callback.
     */
    void (*save_batch)(void *source, size_t ack_required, bool dedup);

    /** Callback to acknowledge a batch to the source. It will be used to
     *  free the memory associated with this batch in the source (cf. ack
     *  the changelogs for Lustre).
     *
     *  \p backend is the destination of the fsevents of the batch: it is
     *  used to persist the position of the source in it for the next
     *  run. It may be NULL if the fsevents are not sent to a backend.
     */
    void (*ack_batch)(void *source, uint64_t batch_id,
                      struct rbh_backend *backend);

    /** Callback called at the end of the run, once every worker stopped, to
     *  do the acknowledgement work that no batch acknowledgement triggered
     *  (cf. clear the changelogs of the fully processed records for Lustre).
     *
     *  \p backend is the destination of the fsevents: it is used to persist
     *  the position of the source in it for the next run. It may be NULL if
     *  the fsevents are not sent to a backend.
     */
    void (*clear_acked_records)(void *source, struct rbh_backend *backend);
};

/**
 * The source plugins known to the tools
 *
 * This table defines the types of source provided by the backend plugins
 * and their extensions: it makes each entry's name usable as the path of
 * a Source URI (eg. the "lustre" of src:lustre:lustre-MDT0000). For an
 * entry, the tool imports \p plugin and loads \p extension from it (a
 * NULL \p extension means the source is provided by the plugin itself),
 * then creates the source by calling the source_new() operation of the
 * resulting common operations. A source name missing from this table is
 * not supported (ENOTSUP).
 */
static const struct {
    /** The name of the source, as used in a Source URI */
    const char *name;
    /** The backend plugin to import */
    const char *plugin;
    /** The extension of \p plugin providing the source, NULL if the
     *  plugin itself provides it */
    const char *extension;
} SOURCE_PLUGINS[] = {
    { "lustre", "posix", "lustre" },
};

#endif
