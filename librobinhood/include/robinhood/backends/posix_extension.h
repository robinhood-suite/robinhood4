/* This file is part of RobinHood
 * Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
 *                    alternatives
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#ifndef ROBINHOOD_POSIX_EXTENSION_H
#define ROBINHOOD_POSIX_EXTENSION_H

/**
 * @file
 *
 * External header which defines the structures and functions usable by posix
 * extensions. Access to these function require linking to the posix backend's
 * library.
 */

#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include <robinhood/plugin.h>
#include <robinhood/plugins/backend.h>

#include <robinhood/backend.h>
#include <robinhood/iterator.h>
#include <robinhood/sstack.h>

struct rbh_value_pair;
struct rbh_statx;
struct rbh_entry_info;
struct rbh_sstack;

struct rbh_metadata_posix {
    size_t file_count;
    size_t dir_count;
    size_t symlink_count;
    size_t other_count;
};

typedef int (*enricher_t)(struct rbh_entry_info *einfo,
                          uint64_t flags,
                          struct rbh_value_pair *pairs,
                          size_t pairs_count,
                          struct rbh_sstack *values);

typedef struct rbh_mut_iterator *(*iter_new_t)(struct rbh_metadata *,
                                               const char *, const char *, int,
                                               bool, bool, bool);

enum rbh_enrich_type {
    ET_INVAL,
    ET_STATX,
    ET_XATTR,
};

struct rbh_enrich_request {
    enum rbh_enrich_type type;

    union {
        const struct rbh_value_pair *xattr;
        uint64_t statx_mask;
    };
};

struct rbh_fsevent_enrich_args {
    struct rbh_backend *backend;
    int mount_fd;
    const char *mount_path;

    struct rbh_value_pair *pairs;
    size_t pair_count;

    struct rbh_fsevent *fsevent;
    struct rbh_statx *statx;
};

typedef int (*fsevent_enricher_t)(
    struct rbh_fsevent_enrich_args *args,
    const struct rbh_enrich_request *req,
    struct rbh_enrich_context *ctx,
    const struct rbh_fsevent *original
);

struct posix_iterator {
    struct rbh_mut_iterator iterator;
    const struct rbh_posix_extension **enrichers;
    int statx_sync_type;
    size_t prefix_len;
    bool skip_error;
    char *path;
    int64_t start_time;
    struct rbh_metadata *metadata;
};

/**
 * Structure containing the result of fsentry_from_any
 */
struct fsentry_id_pair {
    /**
     * rbh_id of the rbh_fsentry,
     * used by the POSIX backend, corresponds to the fsentry's parent
     */
    struct rbh_id *id;
    struct rbh_fsentry *fsentry;
};

struct rbh_posix_extension {
    struct rbh_plugin_extension extension;
    iter_new_t iter_new;
    enricher_t enrich;
    int (*setup_enricher)(void);
    fsevent_enricher_t enrich_fsevent;
};

int
rbh_posix_enrich_open_by_id(struct rbh_enrich_context *ctx,
                            int parent_fd,
                            const struct rbh_id *id);

int
rbh_posix_enrich_statx(struct rbh_enrich_context *ctx, int flags,
                       unsigned int mask, struct rbh_statx *restrict statxbuf);

struct posix_backend {
    struct rbh_backend backend;
    iter_new_t iter_new;
    char *root;
    int statx_sync_type;
    const struct rbh_posix_extension **enrichers;
};

static inline const struct rbh_posix_extension *const *
rbh_posix_get_enrichers(const struct rbh_backend *backend)
{
    const struct posix_backend *posix;

    assert(backend->id == RBH_BI_POSIX);

    posix = (const struct posix_backend *)backend;

    return posix->enrichers;
}

struct posix_branch_backend {
    struct posix_backend posix;
    struct rbh_id id;
    char *path;
};

static inline const struct rbh_posix_extension *
rbh_posix_load_extension(const struct rbh_plugin *plugin, const char *name)
{
    return (const struct rbh_posix_extension *)
        rbh_plugin_load_extension(plugin, name);
}

int
posix_iterator_setup(struct posix_iterator *iter,
                     const char *root,
                     const char *entry,
                     int statx_sync_type);

struct rbh_value_map
rbh_posix_get_source_map(bool is_plugin, const char *extension_name,
                         struct rbh_sstack *sstack);

int
rbh_posix_enrichers_list(struct rbh_config *config, const char *type,
                         struct rbh_value *enrichers);

struct rbh_id *
id_from_fd(int fd, short backend_id);

char *
freadlink(int fd, const char *path, size_t *size_);

void
build_pair_nb_children(struct rbh_value_pair *pair, int nb_children,
                       int64_t timestamp, bool final, struct rbh_sstack *sstack);

struct rbh_fsentry *
build_fsentry_nb_children(struct rbh_id *id, int nb_children, int64_t timestamp,
                          bool final, struct rbh_sstack *sstack);

bool
fsentry_from_any(struct fsentry_id_pair *fip, const struct rbh_value *path,
                 char *accpath, struct rbh_id *entry_id,
                 struct rbh_id *parent_id, char *name, int statx_sync_type,
                 const struct rbh_posix_extension **enrichers);

char *
id2path(const char *root, const struct rbh_id *id);

int
set_xattrs_types_map();

struct rbh_value *
create_value_from_xattr(const char *name, const char *buffer, ssize_t length,
                        struct rbh_sstack *xattrs);

#endif
