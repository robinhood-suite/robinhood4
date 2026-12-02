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
#include <errno.h>
#include <stdlib.h>

#include "robinhood/backend.h"
#include "robinhood/sstack.h"
#include "robinhood/utils.h"
#include "robinhood/value.h"

#include "sink.h"

static int
backend_sink_process(void *_sink, struct rbh_iterator *fsevents)
{
    struct sink *sink = _sink;

    return rbh_backend_update(sink->backend, fsevents) >= 0 ? 0 : -1;
}

static struct rbh_value_map *
backend_sink_get_info(void *_sink, int flags)
{
    struct sink *sink = _sink;

    return rbh_backend_get_info(sink->backend, flags);
}

static int
backend_sink_insert_info(void *_sink, const struct rbh_value_map *value)
{
    struct sink *sink = _sink;

    return rbh_backend_insert_info(sink->backend, value);
}

static int
backend_sink_insert_stats(void *_sink, const struct rbh_value_map *value)
{
    struct sink *sink = _sink;

    return rbh_backend_insert_stats(sink->backend, "fsevents", value);
}

static void
backend_sink_destroy(void *_sink)
{
    struct sink *sink = _sink;

    rbh_backend_destroy(sink->backend);
    free(sink);
}

static const struct sink_operations BACKEND_SINK_OPS = {
    .process = backend_sink_process,
    .get_info = backend_sink_get_info,
    .insert_info = backend_sink_insert_info,
    .insert_stats = backend_sink_insert_stats,
    .destroy = backend_sink_destroy,
};

static const struct sink BACKEND_SINK = {
    .name = "backend",
    .ops = &BACKEND_SINK_OPS,
};

struct sink *
sink_from_backend(struct rbh_backend *backend)
{
    struct sink *sink;

    sink = xmalloc(sizeof(*sink));

    *sink = BACKEND_SINK;
    sink->backend = backend;
    return sink;
}
