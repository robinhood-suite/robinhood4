/* This file is part of RobinHood
 * Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
 *                    alternatives
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include <assert.h>
#include <ctype.h>
#include <errno.h>
#include <error.h>
#include <stdio.h>
#include <stdlib.h>

#include <lustre/lustreapi.h>
#include <linux/lustre/lustre_fid.h>

#include <robinhood/utils.h>
#include <robinhood/backends/lustre.h>

#include "internals.h"

#include "lustre_utils.h"

static const struct rbh_iterator_operations LUSTRE_CHANGELOG_ITER_OPS = {
    .next = lustre_changelog_iter_next,
    .destroy = lustre_changelog_iter_destroy,
};

static const struct rbh_iterator LUSTRE_CHANGELOG_ITERATOR = {
    .ops = &LUSTRE_CHANGELOG_ITER_OPS,
};

static uint64_t
lustre_changelog_get_start_idx(struct lustre_changelog_iterator *events,
                               const char *mdtname)
{
    const struct rbh_value *mdts, *mdt, *last_read;
    const struct rbh_value_pair *pair;
    struct rbh_value_map *info_map;

    if (events->backend == NULL)
        /* Without a backend as destination, there is no previously stored
         * index to resume from.
         */
        return 0;

    info_map = rbh_backend_get_info(events->backend,
                                    RBH_INFO_FSEVENTS_SOURCE);
    if (info_map == NULL)
        return 0;

    assert(info_map->count == 1);

    pair = &info_map->pairs[0];
    mdts = pair->value;

    assert(mdts->type == RBH_VT_MAP);

    mdt = rbh_map_find(&mdts->map, mdtname);
    if (mdt == NULL)
        return 0;

    last_read = rbh_map_find(&mdt->map, "last_read");
    if (last_read == NULL)
        return 0;

    return last_read->uint64;
}

static void
lustre_changelog_iter_init(struct lustre_changelog_iterator *events,
                           const char *username,
                           const char *dump_file,
                           uint64_t max_changelog,
                           struct rbh_fsevents_metadata *fsevents_md,
                           struct rbh_backend *backend)
{
    const char *mdtname_index;
    int rc;

    events->fsevents_md = fsevents_md;
    events->max_changelog = max_changelog;
    events->fsevents_md->changelog_read = 0;
    events->backend = backend;
    events->empty = false;
    events->curr_batch = NULL;

    fsevents_md->source_md = xcalloc(1, sizeof(struct lustre_source_md));
    fsevents_md->print_source_stats = print_lustre_source_md;
    fsevents_md->convert_source_stats = convert_lustre_source_md;

    if (fsevents_md->start_index < 0) {
        uint64_t db_index = 0;

        db_index = lustre_changelog_get_start_idx(events,
                                                  fsevents_md->source_read);
        events->last_changelog_index = db_index;
        events->last_batch_changelog_index = db_index;
        fsevents_md->start_index = (db_index == 0 ? 0 : db_index + 1);
    } else {
        events->last_changelog_index = fsevents_md->start_index;
        events->last_batch_changelog_index = fsevents_md->start_index;
    }

    rc = llapi_changelog_start(&events->reader,
                               CHANGELOG_FLAG_JOBID |
                               CHANGELOG_FLAG_EXTRA_FLAGS,
                               fsevents_md->source_read,
                               fsevents_md->start_index);
    if (rc < 0)
        error(EXIT_FAILURE, -rc, "llapi_changelog_start");

    rc = llapi_changelog_set_xflags(events->reader,
                                    CHANGELOG_EXTRA_FLAG_UIDGID |
                                    CHANGELOG_EXTRA_FLAG_NID |
                                    CHANGELOG_EXTRA_FLAG_OMODE |
                                    CHANGELOG_EXTRA_FLAG_XATTR);
    if (rc < 0)
        error(EXIT_FAILURE, -rc, "llapi_changelog_set_xflags");

    events->iterator = LUSTRE_CHANGELOG_ITERATOR;
    events->fsevents_iterator = NULL;

    events->username = xstrdup_safe(username);
    events->mdt_name = xstrdup(fsevents_md->source_read);

    for (mdtname_index =
            fsevents_md->source_read + strlen(fsevents_md->source_read) - 1;
         isdigit(*mdtname_index); mdtname_index--);

    rc = str2int64_t(++mdtname_index, (int64_t *) &events->source_mdt_index,
                     16);
    if (rc)
        error(EXIT_FAILURE, errno, "str2int64_t");

    if (dump_file == NULL) {
        events->dump_file = NULL;
    } else if (strcmp(dump_file, "-") == 0) {
        events->dump_file = stdout;
    } else {
        events->dump_file = fopen(dump_file, "a");
        if (events->dump_file == NULL)
            error(EXIT_FAILURE, errno, "Failed to open the dump file");
    }
}

static const void *
source_iter_next(void *iterator)
{
    struct lustre_source *source = iterator;

    return rbh_iter_next(&source->events.iterator);
}

static void
source_iter_destroy(void *iterator)
{
    struct lustre_source *source = iterator;

    rbh_list_del(source->batch_list);
    pthread_mutex_destroy(&source->batch_lock);
    free(source->batch_list);
    rbh_iter_destroy(&source->events.iterator);
    free(source);
}

static const struct rbh_iterator_operations SOURCE_ITER_OPS = {
    .next = source_iter_next,
    .destroy = source_iter_destroy,
};

static const struct source LUSTRE_SOURCE = {
    .name = "lustre",
    .fsevents = {
        .ops = &SOURCE_ITER_OPS,
    },
    .save_batch = lustre_changelog_save_batch,
    .ack_batch = lustre_changelog_ack_batch,
    .clear_acked_records = lustre_changelog_clear_acked_records,
};

static char *
parse_query(const char *query)
{
    const char *key = query;
    char *value;
    char *equal;

    equal = strchr(query, '=');
    if (equal == NULL)
        error(EXIT_FAILURE, EINVAL, "URI's query should be of the form 'key=value', got '%s'",
              query);

    value = equal + 1;
    if (strncmp(key, "ack-user", strlen("ack-user")))
        error(EXIT_FAILURE, EINVAL, "URI's query should only contain the option 'ack-user=<user>', option '%s' unknown",
              query);

    return value;
}

struct source *
rbh_lustre_source_new(const char *query, const struct rbh_value_map *options,
                      struct rbh_fsevents_metadata *fsevents_md,
                      struct rbh_backend *backend)
{
    const struct rbh_value *value;
    struct lustre_source *source;
    uint64_t max_changelog;
    const char *dump_file;
    const char *username;

    source = xmalloc(sizeof(*source));

    username = query ? parse_query(query) : NULL;

    value = rbh_map_find(options, "dump_file");
    dump_file = value ? value->string : NULL;

    value = rbh_map_find(options, "max_changelog");
    max_changelog = value ? value->uint64 : 0;

    lustre_changelog_iter_init(&source->events, username, dump_file,
                               max_changelog, fsevents_md, backend);

    initialize_source_stack(sizeof(struct rbh_value_pair) * (1 << 7));
    source->batch_list = xmalloc(sizeof(*source->batch_list));
    rbh_list_init(source->batch_list);
    source->batch_id = 1;
    pthread_mutex_init(&source->batch_lock, NULL);
    source->source = LUSTRE_SOURCE;

    /* Without a user to acknowledge the changelogs with, the source cannot
     * acknowledge anything: leave the callbacks unset so that rbh-fsevents
     * knows draining its queues on shutdown would be pointless. */
    if (username == NULL) {
        source->source.save_batch = NULL;
        source->source.ack_batch = NULL;
        source->source.clear_acked_records = NULL;
    }

    return &source->source;
}
