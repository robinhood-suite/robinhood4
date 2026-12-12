/* This file is part of RobinHood
 * Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
 *                    alternatives
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include <error.h>
#include <getopt.h>
#include <sysexits.h>

#include "rbh_update_path.h"
#include "utils.h"

#include <robinhood.h>

static struct rbh_backend *backend;

static void __attribute__((destructor))
destroy_backend(void)
{
    const char *name;

    if (backend) {
        name = backend->name;
        rbh_backend_destroy(backend);
        rbh_backend_plugin_destroy(name);
    }
}

static struct rbh_mut_iterator *
get_entry_without_path()
{
    const struct rbh_filter_field *field = str2filter_field("ns-xattrs.path");
    struct rbh_filter *filter_path;
    struct rbh_filter *filter;

    filter_path = rbh_filter_exists_new(field);
    if (filter_path == NULL)
        error(EXIT_FAILURE, errno, "failed to create path filter");

    filter = rbh_filter_not(filter_path);

    return get_entries(backend, filter);
}

static bool
update_path()
{
    struct rbh_update_context ctx = {0};
    struct rbh_mut_iterator *batch;
    struct rbh_list_node batches;
    struct rbh_fsentry *entry;
    bool empty = true;
    int rc;

    /* Directories whose children still need their path updated, in
     * discovery order.
     */
    rbh_list_init(&batches);

    /* The initial batch is made of all the entries without a path from
     * the mirror backend; the next ones are the children of the
     * directories queued during processing, fetched when their turn
     * comes.
     */
    for (batch = get_entry_without_path(); batch != NULL;
         batch = get_next_batch(backend, &batches)) {
        struct rbh_list_node *fsevents = xmalloc(sizeof(*fsevents));
        rbh_list_init(fsevents);

        for (entry = rbh_mut_iter_next(batch); entry != NULL;
             entry = rbh_mut_iter_next(batch)) {
            struct rbh_fsevent *fsevent;
            bool queued = false;

            /* Mark that we've processed at least one entry. This indicates
             * update_path() should be called again until there is no more
             * entry without a path.
             */
            if (empty)
                empty = false;

            /* If it's not a directory, no need to update it's children */
            if (S_ISDIR(entry->statx->stx_mode)) {
                if (remove_children_path(backend, entry, &batches))
                    error(EXIT_FAILURE, errno,
                          "failed to remove children path");
                /* The directory is queued: it will be freed once its
                 * children have been processed.
                 */
                queued = true;
            }

            fsevent = get_entry_path(backend, entry, &ctx);
            /* Means that entry doesn't have a parent yet or its parent doesn't
             * have yet a path
             */
            if (fsevent == NULL && errno == ENODATA) {
                if (!queued)
                    free(entry);
                continue;
            }

            add_data_list(fsevents, fsevent);

            /* Queued directories are freed by get_next_batch(), the other
             * entries here.
             */
            if (!queued)
                free(entry);
        }

        switch (errno) {
        case ENODATA:
            break;
        case RBH_BACKEND_ERROR:
            error(EXIT_FAILURE, 0, "%s", rbh_backend_error);
        default:
            error(EXIT_FAILURE, errno, "failed to retrieve entry");
        }

        if (!rbh_list_empty(fsevents)) {
            struct rbh_iterator *iter = _rbh_iter_list(fsevents);
            rc = chunkify_update(iter, backend);
            if (rc)
                error(EXIT_FAILURE, errno, "failed to update path");
        } else {
            free(fsevents);
        }

        rbh_mut_iter_destroy(batch);
        rbh_update_context_clear(&ctx);
    }

    return empty;
}

static int
usage(void)
{
    const char *message =
        "Usage: %s [OPTIONS] SOURCE\n"
        "\n"
        "Update all directories without a path in SOURCE after renames.\n"
        "\n"
        "Positional arguments:\n"
        "    SOURCE                 a robinhood URI\n"
        "\n"
        "Optional arguments:\n"
        "   -c, --config PATH       the configuration file to use.\n"
        "   -h, --help              show this message and exit\n"
        "    --version              print RobinHood 4's version\n"
        "\n"
        "A robinhood URI is built as follows:\n"
        "    "RBH_SCHEME":BACKEND:FSNAME[#{PATH|ID}]\n";

        return printf(message, program_invocation_short_name);
}

int
main(int argc, char *argv[])
{
    const struct option LONG_OPTIONS[] = {
        {
            .name = "config",
            .has_arg = required_argument,
            .val = 'c',
        },
        {
            .name = "help",
            .val = 'h',
        },
        {
            .name = "version",
            .has_arg = no_argument,
            .val = 'z',
        },
        {}
    };
    int rc;
    char c;

    rc = rbh_config_from_args(argc - 1, argv + 1);
    if (rc)
        error(EXIT_FAILURE, errno, "failed to open configuration file");

    while ((c = getopt_long(argc, argv, "c:hz", LONG_OPTIONS, NULL)) != -1) {
        switch (c) {
        case 'c':
            /* already parsed */
            break;
        case 'h':
            usage();
            return 0;
        case 'z':
            rbh_print_version();
            return EXIT_SUCCESS;
        case '?':
        default:
            /* getopt_long() prints meaningful error messages itself */
            exit(EX_USAGE);
        }
    }

    argc -= optind;
    argv += optind;

    if (argc < 1)
        error(EX_USAGE, 0, "not enough arguments");
    if (argc > 1)
        error(EX_USAGE, 0, "unexpected argument: %s", argv[1]);

    backend = rbh_backend_from_uri(argv[0], false);

    while (!update_path());

    return EXIT_SUCCESS;
}
