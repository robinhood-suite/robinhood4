/* This file is part of RobinHood
 * Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
 *                    alternatives
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#ifndef ENRICHER_INTERNALS_H
#define ENRICHER_INTERNALS_H

#include <robinhood.h>
#include <robinhood/backends/posix_extension.h>
#include <robinhood/stats.h>

#include "enricher.h"

struct enricher {
    struct rbh_iterator iterator;
    struct rbh_backend *backend;

    struct rbh_iterator *fsevents;
    int mount_fd;
    const char *mount_path;

    int fd;

    struct rbh_value_pair *pairs;
    size_t pair_count;

    struct rbh_fsevent fsevent;
    struct rbh_statx statx;
    char *symlink;

    bool skip_error;
    bool missing_logs;

    struct rbh_fsevents_metadata *fsevents_md;
};

/*----------------------------------------------------------------------------*
 *                              posix internals                               *
 *----------------------------------------------------------------------------*/

/* The Linux VFS doesn't allow for symlinks of more than 64KiB */
#define SYMLINK_MAX_SIZE (1 << 16)

int posix_enrich(struct enricher *enricher,
                 const struct rbh_value_pair *partial,
                 struct rbh_value_pair **pairs,
                 size_t *pair_count,
                 struct rbh_fsevent *enriched,
                 const struct rbh_fsevent *original,
                 struct rbh_enrich_context *ctx);

struct rbh_iterator *
posix_iter_enrich(struct enrich_iter_builder *builder,
                  struct rbh_iterator *fsevents, bool skip_error,
                  bool missing_logs);

void
posix_enricher_iter_destroy(void *iterator);

void
posix_enrich_iter_builder_destroy(void *_enrich);

/*----------------------------------------------------------------------------*
 *                       enrich iter builder interfaces                       *
 *----------------------------------------------------------------------------*/

struct enrich_iter_builder *
posix_enrich_iter_builder(struct rbh_backend *backend, const char *type,
                          const char *mount_path,
                          struct rbh_fsevents_metadata *fsevents_md);

#endif
