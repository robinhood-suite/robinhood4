/* This file is part of RobinHood
 * Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
 *                    alternatives
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include <assert.h>
#include <errno.h>
#include <error.h>
#include <fcntl.h>
#include <getopt.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sysexits.h>
#include <unistd.h>
#include <pthread.h>
#include <stdatomic.h>

#include <robinhood/plugins/backend.h>
#include <robinhood/alias.h>
#include <robinhood/config.h>
#include <robinhood/list.h>
#include <robinhood/plugin.h>
#include <robinhood/stats.h>
#include <robinhood/uri.h>
#include <robinhood/utils.h>

#include "deduplicator.h"
#include "enricher.h"
#include "info.h"
#include "stats.h"
#include "source.h"
#include "sink.h"

struct deduplicator_options {
    size_t batch_size;
};

static const size_t DEFAULT_BATCH_SIZE = 100;
static bool verbose = false;

static void
usage(void)
{
    const char *message =
        "usage: %s [OPTIONS] SOURCE DESTINATION\n"
        "\n"
        "Collect changelog records from SOURCE, optionally enrich them with data\n"
        "collected from MOUNTPOINT and send them to DESTINATION.\n"
        "\n"
        "Positional arguments:\n"
        "    SOURCE          can be one of:\n"
        "                        '-' for stdin;\n"
        "                        a Source URI (eg. src:file:/path/to/test, \n"
        "                        src:lustre:lustre-MDT0000).\n"
        "    DESTINATION     can be one of:\n"
        "                        '-' for stdout;\n"
        "                        a RobinHood URI (eg. rbh:mongo:test).\n"
        "\n"
        "Optional arguments:\n"
        "    --alias NAME    specify an alias for the operation.\n"
        "    -b, --batch-size NUMBER\n"
        "                    the number of fsevents to keep in memory for deduplication\n"
        "                    default: %lu\n"
        "    -c, --config PATH\n"
        "                    the path to a configuration file\n"
        "    --dry-run       displays the command after alias management\n"
        "    -d, --dump PATH\n"
        "                    the path to a file where the changelog should be dumped,\n"
        "                    can only be used with a Lustre source. Use '-' for stdout.\n"
        "    -e, --enrich MOUNTPOINT\n"
        "                    enrich changelog records by querying MOUNTPOINT as needed\n"
        "                    MOUNTPOINT is a RobinHood URI (eg. rbh:lustre:/mnt/lustre)\n"
        "    -h, --help      print this message and exit\n"
        "    -i, --index NUMBER\n"
        "                    the changelog index to start reading from instead of\n"
        "                    the one stored in the database\n"
        "    -l, --no-missing-logs\n"
        "                    do not print any logs for missing entries (ESTALE/ENOENT),\n"
        "                    quietly skip/quit instead\n"
        "    --stats-file FILE\n"
        "                    redirect command stats printing to given FILE.\n"
        "                    Is only used if '--stats' is specified.\n"
        "                    If given 'syslog', will output to both the\n"
        "                    system logger and stderr.\n"
        "    -I, --stats-interval INTERVAL\n"
        "                    print stats each INTERVAL seconds, 60 by default,\n"
        "                    0 to only print at the end of the command.\n"
        "                    Is only used if '--stats' is specified.\n"
        "    -m, --max NUMBER\n"
        "                    Set a maximum number of changelog to read\n"
        "    -n, --no-skip   do not skip entries on error, stop instead\n"
        "    -r, --raw       do not enrich changelog records (default)\n"
        "    --stats         print command stats during execution to stderr\n"
        "    -v, --verbose   Set the verbose mode\n"
        "    --version       print RobinHood 4's version\n"
        "    -w, --nb-workers NUMBER\n"
        "                    number of workers to use to enrich and update the destination.\n"
        "\n"
        "Note that uploading raw records to a RobinHood backend will fail, they have to\n"
        "be enriched first.\n"
        "\n"
        "For Lustre sources, changelogs are not acknowledged by default. To\n"
        "enable this feature, you must specify in the Source URI the user\n"
        "with whom the acknowledge should be done, i.e.\n"
        "'src:lustre:lustre-MDT0000?ack-user=cl1'.\n";

    printf(message, program_invocation_short_name, DEFAULT_BATCH_SIZE);
}

static struct source *
source_from_file_uri(struct rbh_fsevents_metadata *fsevents_md,
                     struct source *(*source_from)(FILE *))
{
    FILE *file;

    file = fopen(fsevents_md->source_read, "r");
    if (file != NULL)
        /* SOURCE is a path to a file */
        return source_from(file);

    if (file == NULL && errno != ENOENT)
        /* SOURCE is a path to a file, but there was some sort of error trying
         * to open it.
         */
        error(EXIT_FAILURE, errno, "%s", fsevents_md->source_read);

    error(EX_USAGE, EINVAL, "%s", fsevents_md->source_read);
    __builtin_unreachable();
}

static struct sink **sink;

static struct source *
source_from_plugin(const char *name, const char *query,
                   const struct rbh_value_map *options,
                   struct rbh_fsevents_metadata *fsevents_md,
                   struct rbh_backend *backend)
{
    for (int i = 0; i < ARRAY_SIZE(SOURCE_PLUGINS); i++) {
        const struct rbh_pe_common_operations *ops;
        const struct rbh_backend_plugin *plugin;

        if (strcmp(name, SOURCE_PLUGINS[i].name))
            continue;

        plugin = rbh_backend_plugin_import(SOURCE_PLUGINS[i].plugin);
        if (plugin == NULL)
            error(EXIT_FAILURE, 0, "Unable to load the plugin '%s': %s",
                  SOURCE_PLUGINS[i].plugin, rbh_strerror(errno));

        if (SOURCE_PLUGINS[i].extension) {
            const struct rbh_plugin_extension *ext;

            ext = rbh_plugin_load_extension(&plugin->plugin,
                                            SOURCE_PLUGINS[i].extension);
            if (ext == NULL)
                error(EXIT_FAILURE, 0,
                      "Unable to load %s extension '%s': %s",
                      SOURCE_PLUGINS[i].plugin, SOURCE_PLUGINS[i].extension,
                      rbh_strerror(errno));

            ops = ext->common_ops;
        } else {
            ops = plugin->common_ops;
        }

        return rbh_pe_common_ops_source_new(ops, query, options, fsevents_md,
                                            backend);
    }

    errno = ENOTSUP;
    return NULL;
}

static struct source *
source_from_uri(const char *uri, const struct rbh_value_map *options,
                struct rbh_fsevents_metadata *fsevents_md)
{
    struct source *source = NULL;
    struct rbh_raw_uri *raw_uri;
    char *colon;

    raw_uri = rbh_raw_uri_from_string(uri);
    if (raw_uri == NULL)
        error(EXIT_FAILURE, errno, "cannot parse URI '%s'", uri);

    if (strcmp(raw_uri->scheme, RBH_SOURCE) != 0) {
        error(EX_USAGE, 0, "%s: uri scheme not supported", raw_uri->scheme);
        __builtin_unreachable();
    }

    colon = strrchr(raw_uri->path, ':');
    if (colon) {
        /* colon = backend_type:fsname */
        *colon = '\0';
        fsevents_md->source_read = xstrdup(colon + 1);
    }

    if (strcmp(raw_uri->path, "file") == 0) {
        source = source_from_file_uri(fsevents_md, source_from_file);
    } else {
        source = source_from_plugin(raw_uri->path, raw_uri->query, options,
                                    fsevents_md, sink[0]->backend);
    }

    if (source) {
        free(raw_uri);
        return source;
    }

    if (errno == ENOTSUP)
        error(EX_USAGE, 0, "%s: uri path not supported", raw_uri->path);

    error(EXIT_FAILURE, 0, "failed to create the source '%s': %s", uri,
          rbh_strerror(errno));
    __builtin_unreachable();
}

static struct source *
source_new(const char *arg, const struct rbh_value_map *options,
           struct rbh_fsevents_metadata *fsevents_md)
{
    if (strcmp(arg, "-") == 0) {
        fsevents_md->source_read = xstrdup("stdin");
        /* SOURCE is '-' (stdin) */
        return source_from_file(stdin);
    }

    if (rbh_is_uri(arg))
        return source_from_uri(arg, options, fsevents_md);

    error(EX_USAGE, EINVAL, "%s", arg);
    __builtin_unreachable();
}

static struct source *source;

/* Because the source needs a sink backend, we need to make sure that the
 * source is freed before the sink backends.
 */
static void __attribute__((destructor(102)))
source_exit(void)
{
    if (source)
        rbh_iter_destroy(&source->fsevents);
}

static struct sink *
sink_from_uri(const char *uri)
{
    struct rbh_raw_uri *raw_uri;

    raw_uri = rbh_raw_uri_from_string(uri);
    if (raw_uri == NULL)
        error(EXIT_FAILURE, errno, "cannot parse URI '%s'", uri);

    if (strcmp(raw_uri->scheme, "rbh") == 0) {
        free(raw_uri);
        return (void *) sink_from_backend(rbh_backend_from_uri(uri, false));
    }

    free(raw_uri);
    error(EX_USAGE, 0, "%s: uri scheme not supported", uri);
    __builtin_unreachable();
}

static struct sink *
sink_new(const char *arg)
{
    if (strcmp(arg, "-") == 0)
        /* DESTINATION is '-' (stdout) */
        return sink_from_file(stdout);

    if (rbh_is_uri(arg))
        return sink_from_uri(arg);

    error(EX_USAGE, EINVAL, "%s", arg);
    __builtin_unreachable();
}

static size_t nb_workers = 1;

static void __attribute__((destructor(101)))
sink_exit(void)
{
    if (sink) {
        for (int i = 0; i < nb_workers; i++) {
            if (sink[i])
                sink_destroy(sink[i]);
        }
        free(sink);
    }
}

static struct enrich_iter_builder *
enrich_iter_builder_from_uri(const char *uri, char **backend_source,
                             struct rbh_fsevents_metadata *fsevents_md)
{
    struct enrich_iter_builder *builder;
    struct rbh_backend *uri_backend;
    struct rbh_raw_uri *raw_uri;
    struct rbh_uri *rbh_uri;
    int save_errno;

    raw_uri = rbh_raw_uri_from_string(uri);
    if (raw_uri == NULL)
        error(EXIT_FAILURE, errno, "cannot parse URI '%s'", uri);

    rbh_uri = rbh_uri_from_raw_uri(raw_uri);
    save_errno = errno;
    free(raw_uri);
    errno = save_errno;
    if (rbh_uri == NULL)
        error(EXIT_FAILURE, errno, "cannot parse URI '%s'", uri);

    *backend_source = xstrdup(rbh_uri->backend);

    uri_backend = rbh_backend_from_uri(uri, true);
    builder = enrich_iter_builder_from_backend(rbh_uri->backend, uri_backend,
                                               rbh_uri->fsname, fsevents_md);
    save_errno = errno;
    free(rbh_uri);
    errno = save_errno;

    return builder;
}

static struct enrich_iter_builder *enrich_builder;

static void __attribute__((destructor))
enrich_iter_builder_exit(void)
{
    if (enrich_builder)
        enrich_iter_builder_destroy(enrich_builder);
}

static int mount_fd = -1;

static void __attribute__((destructor))
mount_fd_exit(void)
{
    if (mount_fd != -1)
        /* Ignore errors on close */
        close(mount_fd);
}

static struct rbh_backend *enrich_point;

static void __attribute__((destructor))
destroy_enrich_point(void)
{
    if (enrich_point)
        rbh_backend_destroy(enrich_point);
}

static _Atomic _Bool should_stop;
/* Id of the oldest batch that failed to be produced or processed. The
 * sub-batches of that batch and of the newer ones can never be acknowledged
 * anymore, so the consumers must not process them on shutdown.
 */
static _Atomic uint64_t failed_batch = UINT64_MAX;
static bool done_producing = false;
static bool skip_error = true;
static bool missing_logs = true;

struct rbh_node_iterator {
    uint64_t batch_id;
    struct rbh_iterator *enricher;
    struct rbh_list_node list;
};

/* Add an iterator to enrich to a consumer */
static void
add_iterators_to_consumer(struct rbh_list_node *list,
                          struct rbh_iterator *enricher,
                          uint64_t batch_id)
{
    struct rbh_node_iterator *new_node = xmalloc(sizeof(*new_node));

    new_node->enricher = enricher;
    new_node->batch_id = batch_id;

    rbh_list_add_tail(list, &new_node->list);
}

/* Retrieve an iterator from a consumer's list */
static struct rbh_node_iterator *
consumer_get_iterator(struct rbh_list_node *list)
{
    struct rbh_node_iterator *node;

    node = rbh_list_first(list, struct rbh_node_iterator, list);
    rbh_list_del(&node->list);

    return node;
}

static void
signal_shutdown(pthread_cond_t *signal)
{
    atomic_store(&should_stop, true);
    if (signal)
        pthread_cond_signal(signal);
}

/* Remember the oldest batch that failed to be produced or processed, so the
 * consumers know which sub-batches are still worth draining on shutdown.
 */
static void
record_failed_batch(uint64_t batch_id)
{
    uint64_t oldest = atomic_load(&failed_batch);

    while (batch_id < oldest &&
           !atomic_compare_exchange_weak(&failed_batch, &oldest, batch_id))
        continue;
}

struct consumer_info {
    struct timespec total_enrich;
    struct rbh_list_node *list;
    pthread_mutex_t mutex_list;
    pthread_cond_t signal_list;
    struct sink *sink;
    bool working;
    bool stopped;
    pthread_mutex_t *mutex_available_for_work;
    pthread_cond_t *signal_available_for_work;
    struct rbh_fsevents_metadata *fsevents_md;
    int id;
};

/* Consumer loop */
void *
consumer_thread(void *arg) {
    struct consumer_info *cinfo = (struct consumer_info *) arg;
    struct timespec start, end, delta;
    struct rbh_node_iterator *node;
    int save_errno;
    int rc;

    if (verbose)
        printf("Starting enricher/update thread: %d\n", cinfo->id);

    while (true) {
        cinfo->working = false;
        pthread_cond_signal(cinfo->signal_available_for_work);

        pthread_mutex_lock(&cinfo->mutex_list);
        while (rbh_list_empty(cinfo->list) && !done_producing &&
               !atomic_load(&should_stop))
            pthread_cond_wait(&cinfo->signal_list, &cinfo->mutex_list);

        /* Stop when this consumer's queue is empty: on shutdown, the
         * sub-batches it was already assigned still have to be enriched and
         * acknowledged, or the changelog records of the batches preceding
         * the failing one would never be cleared.
         */
        if (rbh_list_empty(cinfo->list) &&
            (done_producing || atomic_load(&should_stop))) {
            pthread_mutex_unlock(&cinfo->mutex_list);
            errno = ENODATA;
            break;
        }

        /* A source that cannot acknowledge anything has no reason to drain
         * its queue on shutdown: the queued sub-batches are replayed on the
         * next run, so enriching them would only delay the exit of the
         * failed run.
         */
        if (source->ack_batch == NULL && atomic_load(&should_stop)) {
            pthread_mutex_unlock(&cinfo->mutex_list);
            errno = ENODATA;
            break;
        }

        cinfo->working = true;
        node = consumer_get_iterator(cinfo->list);
        pthread_mutex_unlock(&cinfo->mutex_list);

        /* On shutdown, do not drain the sub-batches of the failed batch and
         * of the newer ones: a sub-batch of the failed batch will never be
         * processed, so they can only be replayed on the next run.
         * Enriching them would delay the exit for nothing, and acknowledging
         * them could clear the changelog records of changes that were not
         * all applied.
         */
        if (atomic_load(&should_stop) &&
            node->batch_id >= atomic_load(&failed_batch)) {
            rbh_iter_destroy(node->enricher);
            free(node);
            errno = ENODATA;
            break;
        }

        rc = clock_gettime(CLOCK_REALTIME, &start);
        if (rc) {
            fprintf(stderr,
                    "Enricher/update thread %d failed to get start time\n",
                    cinfo->id);
            record_failed_batch(node->batch_id);
            signal_shutdown(cinfo->signal_available_for_work);
            rbh_iter_destroy(node->enricher);
            free(node);
            break;
        }

        if (sink_process(cinfo->sink, node->enricher)) {
            record_failed_batch(node->batch_id);
            signal_shutdown(cinfo->signal_available_for_work);
            rbh_iter_destroy(node->enricher);
            free(node);
            break;
        }

        rc = clock_gettime(CLOCK_REALTIME, &end);
        if (rc) {
            fprintf(stderr,
                    "Enricher/update thread %d failed to get end time\n",
                    cinfo->id);
            record_failed_batch(node->batch_id);
            signal_shutdown(cinfo->signal_available_for_work);
            rbh_iter_destroy(node->enricher);
            free(node);
            break;
        }

        delta = timespec_sub(end, start);
        rbh_timespec_atomic_accumulate(cinfo->fsevents_md, delta);

        /* Acknowledge only the batches that precede the first failure: a
         * sub-batch at or after it may have been pulled before the failure
         * was signaled, and acknowledging it could clear the changelog
         * records of changes that were not all applied.
         */
        if (source->ack_batch != NULL &&
            node->batch_id < atomic_load(&failed_batch))
            source->ack_batch(source, node->batch_id, cinfo->sink->backend);

        rbh_iter_destroy(node->enricher);
        free(node);
    }

    /* The errno set when the loop exited is the exit status of the thread:
     * destroying the remaining sub-batches may modify it, so restore it
     * once they are freed.
     */
    save_errno = errno;

    /* Destroy the sub-batches that will not be processed: they were either
     * abandoned after a failure, or are not worth draining on shutdown.
     * The consumer is marked as stopped under the same lock, so that the
     * producer does not assign it sub-batches that would never be
     * processed.
     */
    pthread_mutex_lock(&cinfo->mutex_list);
    while (!rbh_list_empty(cinfo->list)) {
        node = consumer_get_iterator(cinfo->list);
        rbh_iter_destroy(node->enricher);
        free(node);
    }
    cinfo->stopped = true;
    pthread_mutex_unlock(&cinfo->mutex_list);
    errno = save_errno;

    if (verbose)
        printf("Ending enricher/update thread: %d\n", cinfo->id);

    if (errno == ENODATA)
        return NULL;

    signal_shutdown(cinfo->signal_available_for_work);

    if (errno == 0)
        fprintf(stderr, "Enricher/update thread %d: unexpected exit status 0\n",
                cinfo->id);
    else if (errno == RBH_BACKEND_ERROR)
        fprintf(stderr, "Enricher/update thread %d: %s\n", cinfo->id,
                rbh_backend_error);

    return NULL;
}

static struct rbh_list_node *
init_consumer_list()
{
    struct rbh_list_node *list;

    list = xmalloc(sizeof(*list));

    rbh_list_init(list);

    return list;
}

static void
setup_producer_consumers(struct rbh_mut_iterator **deduplicator,
                         struct deduplicator_options *dedup_opts,
                         pthread_t **consumers,
                         struct consumer_info **cinfos,
                         pthread_mutex_t *mutex_available_for_work,
                         pthread_cond_t *signal_available_for_work,
                         struct rbh_fsevents_metadata *fsevents_md)
{
    *deduplicator = deduplicator_new(dedup_opts->batch_size, source,
                                     nb_workers, fsevents_md);
    if (deduplicator == NULL)
        error(EXIT_FAILURE, errno, "deduplicator_new");

    *consumers = xmalloc(nb_workers * sizeof(*consumers));
    *cinfos = xmalloc(nb_workers * sizeof(**cinfos));

    atomic_init(&should_stop, false);

    for (int i = 0; i < nb_workers; i++) {
        struct consumer_info *cinfo = &(*cinfos)[i];

        memset(&cinfo->total_enrich, 0, sizeof(cinfo->total_enrich));
        pthread_mutex_init(&cinfo->mutex_list, NULL);
        pthread_cond_init(&cinfo->signal_list, NULL);
        cinfo->sink = sink[i];
        cinfo->working = false;
        cinfo->stopped = false;
        cinfo->mutex_available_for_work = mutex_available_for_work;
        cinfo->signal_available_for_work = signal_available_for_work;
        cinfo->fsevents_md = fsevents_md;
        cinfo->id = i;

        cinfo->list = init_consumer_list();
        if (cinfo->list == NULL)
            error(EXIT_FAILURE, errno, "init_consumer_list");

        if (pthread_create(&(*consumers)[i], NULL, consumer_thread, cinfo) != 0)
            error(EXIT_FAILURE, errno, "Failed to create the thread %d", i);
    }
}

static bool
consumer_available_for_work(struct consumer_info *cinfos)
{
    for (int i = 0; i < nb_workers; ++i)
        if (!cinfos[i].working)
            return true;

    return false;
}

/* Producer loop */
static int
producer_thread(struct rbh_mut_iterator *deduplicator,
                struct enrich_iter_builder *builder, bool allow_partials,
                struct consumer_info *cinfos,
                pthread_mutex_t *mutex_available_for_work,
                pthread_cond_t *signal_available_for_work,
                struct rbh_metadata *metadata,
                bool print_stats)
{
    struct rbh_mut_iterator *batch = NULL;
    struct sub_batch *sub_batch;
    struct timespec start, end;
    uint64_t batch_id = 1;
    int rc = 0;

    while (true) {
        rc = clock_gettime(CLOCK_REALTIME, &start);
        if (rc) {
            fprintf(stderr, "Failed to get start time\n");
            goto end;
        }

        batch = rbh_mut_iter_next(deduplicator);

        rc = clock_gettime(CLOCK_REALTIME, &end);
        if (rc) {
            fprintf(stderr, "Failed to get end time\n");
            rbh_mut_iter_destroy(batch);
            goto end;
        }

        if (batch == NULL)
            break;

        timespec_accumulate(&metadata->fsevents_md.time_spent_read_and_dedup,
                            start, end);

        pthread_mutex_lock(mutex_available_for_work);
        while (!consumer_available_for_work(cinfos) &&
               !atomic_load(&should_stop)) {
            pthread_cond_wait(signal_available_for_work,
                              mutex_available_for_work);
        }
        pthread_mutex_unlock(mutex_available_for_work);

        for (sub_batch = rbh_mut_iter_next(batch); sub_batch != NULL;
             sub_batch = rbh_mut_iter_next(batch)) {

            if (atomic_load(&should_stop))
                goto end;

            if (builder != NULL)
                sub_batch->fsevents = build_enrich_iter(builder,
                                                        sub_batch->fsevents,
                                                        skip_error,
                                                        missing_logs);
            else if (!allow_partials)
                sub_batch->fsevents = iter_no_partial(sub_batch->fsevents);

            if (sub_batch->fsevents == NULL) {
                fprintf(stderr, "Failed to create enricher iterator\n");
                rc = EINVAL;
                rbh_mut_iter_destroy(batch);
                goto end;
            }

            struct consumer_info *cinfo = &cinfos[sub_batch->index];

            pthread_mutex_lock(&cinfo->mutex_list);
            /* The consumer has already stopped: destroy the sub-batch
             * instead of adding it to a queue that will never be
             * processed. */
            if (cinfo->stopped) {
                pthread_mutex_unlock(&cinfo->mutex_list);
                rbh_iter_destroy(sub_batch->fsevents);
                continue;
            }
            add_iterators_to_consumer(cinfo->list, sub_batch->fsevents,
                                      batch_id);
            pthread_cond_signal(&cinfo->signal_list);
            pthread_mutex_unlock(&cinfo->mutex_list);
        }

        rbh_mut_iter_destroy(batch);
        batch_id++;

        if (print_stats && rbh_should_print_stats(metadata))
            rbh_print_stats(metadata, RBH_FSEVENTS_STATS, NULL);
    }

end:
    done_producing = true;

    if (batch == NULL && errno != ENODATA)
        fprintf(stderr, "Could not get the next batch of fsevents\n");

    if (rc || errno != ENODATA) {
        /* The batch that could not be produced, or that was only partially
         * distributed, will never be acknowledged: remember it so the
         * consumers do not drain it nor any newer batch on shutdown.
         */
        record_failed_batch(batch_id);
        signal_shutdown(NULL);
        return -1;
    }

    return 0;
}

static void
cleanup_producer_consumers(struct rbh_mut_iterator *deduplicator,
                           struct consumer_info *cinfos, pthread_t *consumers)
{
    int i;

    /* Wake up the the consumers */
    for (i = 0; i < nb_workers; i++)
        pthread_cond_signal(&cinfos[i].signal_list);

    for (i = 0; i < nb_workers; i++) {
        pthread_join(consumers[i], NULL);
        pthread_cond_destroy(&cinfos[i].signal_list);
        pthread_mutex_destroy(&cinfos[i].mutex_list);
        rbh_list_del(cinfos[i].list);
        free(cinfos[i].list);
    }

    free(cinfos);
    free(consumers);
    rbh_mut_iter_destroy(deduplicator);
}

static int
feed(struct sink **sink, struct source *source,
     struct enrich_iter_builder *builder, bool allow_partials,
     struct deduplicator_options *dedup_opts,
     struct rbh_metadata *metadata, bool print_stats)
{
    struct rbh_mut_iterator *deduplicator = NULL;
    pthread_mutex_t mutex_available_for_work;
    pthread_cond_t signal_available_for_work;
    struct consumer_info *cinfos = NULL;
    pthread_t *consumers = NULL;
    int rc = 0;

    pthread_mutex_init(&mutex_available_for_work, NULL);
    pthread_cond_init(&signal_available_for_work, NULL);

    /* Setup the producer and consumers */
    setup_producer_consumers(&deduplicator, dedup_opts, &consumers, &cinfos,
                             &mutex_available_for_work,
                             &signal_available_for_work,
                             &metadata->fsevents_md);

    /* Launch the producer loop */
    rc = producer_thread(deduplicator, builder, allow_partials, cinfos,
                         &mutex_available_for_work, &signal_available_for_work,
                         metadata, print_stats);

    /* Cleanup the producer and consumers */
    cleanup_producer_consumers(deduplicator, cinfos, consumers);

    /* Every worker is done: no sink is in use anymore, and no new batch
     * will be saved. Let the source do the acknowledgement work that no
     * batch acknowledgement triggered, e.g. clear the changelog records
     * that were still being read. */
    if (source->clear_acked_records != NULL)
        source->clear_acked_records(source, sink[0]->backend);

    pthread_cond_destroy(&signal_available_for_work);
    pthread_mutex_destroy(&mutex_available_for_work);

    /* Check if an error occured in the enricher/update threads */
    if (rc == 0 && atomic_load(&should_stop))
        rc = -1;

    if (print_stats)
        rbh_print_stats(metadata, RBH_FSEVENTS_STATS, NULL);

    return rc;
}

/* A NULL value is not a valid shape for a value map: only add the
 * "dump_file" option when one was given (a missing key means "unset").
 */
static struct source *
source_from_args(const char *source_uri, const char *dump_file,
                 uint64_t max_changelog,
                 struct rbh_fsevents_metadata *fsevents_md)
{
    struct rbh_value_pair opt_pairs[2];
    struct rbh_value_map options = { .pairs = opt_pairs, .count = 0 };
    struct source *source;

    if (dump_file) {
        opt_pairs[options.count].key = "dump_file";
        opt_pairs[options.count].value = rbh_value_string_new(dump_file);
        options.count++;
    }

    opt_pairs[options.count].key = "max_changelog";
    opt_pairs[options.count].value = rbh_value_uint64_new(max_changelog);
    options.count++;

    source = source_new(source_uri, &options, fsevents_md);

    for (size_t i = 0; i < options.count; i++)
        free((void *) opt_pairs[i].value);

    return source;
}

int
main(int argc, char *argv[])
{
    const struct option LONG_OPTIONS[] = {
        {
            .name = "batch-size",
            .has_arg = required_argument,
            .val = 'b',
        },
        {
            .name = "config",
            .has_arg = required_argument,
            .val = 'c',
        },
        {
            .name = "dump",
            .has_arg = required_argument,
            .val = 'd',
        },
        {
            .name = "dry-run",
            .has_arg = no_argument,
            .val = 'x',
        },
        {
            .name = "enrich",
            .has_arg = required_argument,
            .val = 'e',
        },
        {
            .name = "help",
            .val = 'h',
        },
        {
            .name = "index",
            .has_arg = required_argument,
            .val = 'i',
        },
        {
            .name = "no-missing-logs",
            .val = 'l',
        },
        {
            .name = "stats-file",
            .has_arg = required_argument,
            .val = 'L',
        },
        {
            .name = "stats-interval",
            .has_arg = required_argument,
            .val = 'I',
        },
        {
            .name = "max",
            .has_arg = required_argument,
            .val = 'm',
        },
        {
            .name = "no-skip",
            .val = 'n',
        },
        {
            .name = "nb-workers",
            .has_arg = required_argument,
            .val = 'w',
        },
        {
            .name = "raw",
            .val = 'r',
        },
        {
            .name = "stats",
            .val = 's',
        },
        {
            .name = "verbose",
            .has_arg = no_argument,
            .val = 'v',
        },
        {
            .name = "version",
            .has_arg = no_argument,
            .val = 'z',
        },
        {}
    };
    struct deduplicator_options dedup_opts = {
        .batch_size = DEFAULT_BATCH_SIZE,
    };
    struct rbh_metadata metadata = {
        .common_md.command_line = get_command_line(argc, argv),
        .fsevents_md.worker_count = 1,
        .fsevents_md.start_index = -1,
        .last_shown_time = time(NULL),
        .stats_file = stderr,
        .stats_interval = 60,
    };
    uint64_t max_changelog = 0;
    char *cmd_backend = NULL;
    bool print_stats = false;
    char *dump_file = NULL;
    int rc;
    char c;

    rc = rbh_config_from_args(argc - 1, argv + 1);
    if (rc)
        error(EXIT_FAILURE, errno, "failed to load configuration file");

    rbh_apply_aliases(&argc, &argv);

    /* Parse the command line */
    while ((c = getopt_long(argc, argv, "b:c:d:e:hi:lL:m:nrsT:vw:z",
                            LONG_OPTIONS, NULL)) != -1) {
        switch (c) {
        case 'b':
            if (str2uint64_t(optarg, &dedup_opts.batch_size, 10))
                error(EXIT_FAILURE, 0, "'%s' is not an integer", optarg);

            break;
        case 'c':
            /* already parsed */
            break;
        case 'd':
            dump_file = xstrdup(optarg);
            break;
        case 'e':
            enrich_builder = enrich_iter_builder_from_uri(
                optarg, &cmd_backend, &metadata.fsevents_md
            );
            if (enrich_builder == NULL)
                error(EXIT_FAILURE, errno, "invalid enrich URI '%s'", optarg);
            break;
        case 'h':
            usage();
            return 0;
        case 'i':
            if (str2int64_t(optarg, &metadata.fsevents_md.start_index, 10))
                error(EXIT_FAILURE, 0, "'%s' is not an integer", optarg);
            if (metadata.fsevents_md.start_index < 0)
                error(EXIT_FAILURE, 0, "'%s' cannot be a negative integer",
                      optarg);
            break;
        case 'I':
            if (str2int64_t(optarg, &metadata.stats_interval, 10))
                error(EXIT_FAILURE, errno, "Failed to convert '%s' to int64_t",
                      optarg);

            if (metadata.stats_interval < 0)
                error(EXIT_FAILURE, EINVAL,
                      "Log interval '%s' cannot be negative", optarg);

            break;
        case 'l':
            missing_logs = false;
            break;
        case 'L':
            if (strcmp(optarg, "syslog") == 0) {
                start_syslog(&metadata);
            } else {
                metadata.stats_file = fopen(optarg, "w");
                if (metadata.stats_file == NULL)
                    error(EXIT_FAILURE, errno, "Failed to open stats file '%s'",
                          optarg);
            }
            break;
        case 'm':
            if (str2uint64_t(optarg, &max_changelog, 10))
                error(EXIT_FAILURE, 0, "'%s' is not an integer", optarg);
            break;
        case 'n':
            skip_error = false;
            break;
        case 'w':
            if (str2uint64_t(optarg, &nb_workers, 10))
                error(EXIT_FAILURE, 0, "'%s' is not an integer", optarg);

            metadata.fsevents_md.worker_count = nb_workers;
            break;
        case 'r':
            /* Ignore errors on close */
            mount_fd_exit();
            mount_fd = -1;
            break;
        case 's':
            print_stats = true;
            break;
        case 'x':
            rbh_display_resolved_argv(NULL, &argc, &argv);
            return EXIT_SUCCESS;
        case 'v':
            verbose = true;
            break;
        case 'z':
            rbh_print_version();
            return EXIT_SUCCESS;
        case '?':
        default:
            /* getopt_long() prints meaningful error messages itself */
            exit(EX_USAGE);
        }
    }

    if (argc - optind < 2)
        error(EX_USAGE, 0, "not enough arguments");
    if (argc - optind > 2)
        error(EX_USAGE, 0, "too many arguments");

    if (dump_file && strcmp(argv[optind + 1], dump_file) == 0)
        error(EX_USAGE, EINVAL,
              "Cannot output changelogs and fsevents both to stdout");

    char *source_uri = argv[optind++];

    sink = xcalloc(nb_workers, sizeof(*sink));

    for (int i = 0; i < nb_workers; i++)
        sink[i] = sink_new(argv[optind]);

    source = source_from_args(source_uri, dump_file, max_changelog,
                              &metadata.fsevents_md);

    if (enrich_builder) {
        if (insert_backend_source(cmd_backend, enrich_builder, sink[0]) &&
            errno != ENOTSUP)
            error(EX_USAGE, EINVAL,
                  "Failed to insert source backends in destination");

        free(cmd_backend);
        if (insert_mountpoint(enrich_builder, sink[0],
                              &metadata.fsevents_md.enrich_mountpoint) &&
                errno != ENOTSUP)
            error(EX_USAGE, EINVAL,
                  "Failed to insert mountpoint in destination\n");
    }

    metadata.common_md.start_time = time(NULL);
    rc = feed(sink, source, enrich_builder, strcmp(sink[0]->name, "backend"),
              &dedup_opts, &metadata, print_stats);
    metadata.common_md.end_time = time(NULL);

    insert_fsevents_stats(sink[0], &metadata);

    free((char *) metadata.fsevents_md.enrich_mountpoint);
    free((char *) metadata.fsevents_md.source_read);
    free(metadata.common_md.command_line);
    rbh_config_free();

    if (metadata.stats_file != stderr)
        fclose(metadata.stats_file);

    return rc == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
