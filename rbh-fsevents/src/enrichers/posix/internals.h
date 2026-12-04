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

struct enricher;

enum enrich_type {
    ET_INVAL, /* don't let 0 be a valid value to avoid 0 initialized struct's
               * to be misinterpreted as statx requests.
               */
    ET_STATX,
    ET_XATTR,
};

struct enrich_request {
    enum enrich_type type;
    union {
        const struct rbh_value_pair *xattr;
        uint64_t statx_mask;
    };
};

typedef int (*enrich_xattr_t)(struct enricher *enricher,
                              const struct enrich_request *req,
                              struct rbh_enrich_context *ctx,
                              const struct rbh_fsevent *original
                              );

struct posix_enricher {
    const char *name;
    enrich_xattr_t enrich_xattr;
};

/* Load the Lustre extension the lustre fsevents enricher depends on, at most
 * once.
 */
void
lustre_fsevents_enricher_init(void);

int
lustre_enrich_fsevent(struct enricher *enricher,
                      const struct enrich_request *req,
                      struct rbh_enrich_context *ctx,
                      const struct rbh_fsevent *original);

int
retention_enrich_fsevent(struct enricher *enricher,
                         const struct enrich_request *req,
                         struct rbh_enrich_context *ctx,
                         const struct rbh_fsevent *original);

int
sparse_enrich_fsevent(struct enricher *enricher,
                      const struct enrich_request *req,
                      struct rbh_enrich_context *ctx,
                      const struct rbh_fsevent *original);

#ifdef HAVE_ACL
int
acl_enrich_fsevent(struct enricher *enricher,
                   const struct enrich_request *req,
                   struct rbh_enrich_context *ctx,
                   const struct rbh_fsevent *original);
#endif

#ifdef HAVE_SELINUX
int
selinux_enrich_fsevent(struct enricher *enricher,
                       const struct enrich_request *req,
                       struct rbh_enrich_context *ctx,
                       const struct rbh_fsevent *original);
#endif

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
    struct posix_enricher *extension_enrichers;
    size_t n_extensions;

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
