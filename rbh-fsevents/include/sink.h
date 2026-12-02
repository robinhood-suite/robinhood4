/* This file is part of RobinHood
 * Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
 *                    alternatives
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#ifndef RBH_FSEVENTS_SINK_H
#define RBH_FSEVENTS_SINK_H

#include <stdio.h>

#include <robinhood/backend.h>
#include <robinhood/iterator.h>

struct sink;

struct sink_operations {
    int (*process)(void *sink, struct rbh_iterator *fsevents);
    int (*insert_info)(void *sink, const struct rbh_value_map *value);
    int (*insert_stats)(void *sink, const struct rbh_value_map *value);
    struct rbh_value_map *(*get_info)(void *sink, int flags);
    void (*destroy)(void *sink);
};

struct sink {
    const char *name;
    const struct sink_operations *ops;
    /* The backend this sink sends the fsevents to, NULL if the sink is
     * not backed by a backend.
     */
    struct rbh_backend *backend;
};

static inline int
sink_process(struct sink *sink, struct rbh_iterator *fsevents)
{
    return sink->ops->process(sink, fsevents);
}

static inline struct rbh_value_map *
sink_get_info(struct sink *sink, int flags)
{
    if (sink->ops->get_info)
        return sink->ops->get_info(sink, flags);

    errno = ENOTSUP;
    return NULL;
}

static inline int
sink_insert_info(struct sink *sink, const struct rbh_value_map *value)
{
    if (sink->ops->insert_info)
        return sink->ops->insert_info(sink, value);

    errno = ENOTSUP;
    return -1;
}

static inline int
sink_insert_stats(struct sink *sink, const struct rbh_value_map *value)
{
    if (sink->ops->insert_stats)
        return sink->ops->insert_stats(sink, value);

    errno = ENOTSUP;
    return -1;
}

static inline void
sink_destroy(struct sink *sink)
{
    return sink->ops->destroy(sink);
}

struct sink *
sink_from_backend(struct rbh_backend *rbh_backend);

struct sink *
sink_from_file(FILE *file);

#endif
