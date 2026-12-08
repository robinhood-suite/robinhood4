/* This file is part of RobinHood
 * Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
 *                    alternatives
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#ifndef ROBINHOOD_BACKEND_COMMON_OPS_H
#define ROBINHOOD_BACKEND_COMMON_OPS_H

#include "robinhood/action.h"
#include "robinhood/config.h"
#include "robinhood/backend.h"

/**
 * Define a list of operations common to both plugins and extensions.
 */
struct rbh_pe_common_operations {
    /**
     * Show the plugin or extension's helper, detailling specific predicates and
     * directives.
     *
     * @param backend            the backend specified by user, which may be
     *                           present in \p config, which this plugin or
     *                           extension may use to fetch additionnal helper
     * @param config             the config to use to determine which other
     *                           plugins or extensions' helpers should be
     *                           fetched
     * @param predicate_helper   the output helper for predicates, should be
     *                           freed by the caller with free()
     * @param directive_helper   the output helper for directives, should be
     *                           freed by the caller with free()
     */
    void (*helper)(const char *backend, struct rbh_config *config,
                   char **predicate_helper, char **directive_helper);

    /**
     * Check the given token corresponds to a predicate or action.
     *
     * @param plugin    the plugin to check the token with
     * @param token     a string corresponding to the token to identify
     *
     * @return          RBH_TOKEN_PREDICATE if the token is a predicate
     *                  RBH_TOKEN_ACTION if the token is an action
     *                  RBH_TOKEN_UNKNOWN if the token is not valid
     *                  RBH_TOKEN_ERROR if an error occurs
     */
    enum rbh_parser_token (*check_valid_token)(const char *token);

    /**
     * Convert a sort field \p str to a rbh_filter_field.
     *
     * @param string         the -sort argument to convert
     *
     * @return               a rbh_filter_field corresponding to the sort field
     */
    struct rbh_filter_field (*sort2field)(const char *string);

    /**
     * Create a filter from the command line argument in \p context
     *
     * @param context        the context of the command, containing the list of
     *                       arguments given to it
     * @param index          the argument currently being parsed, should be
     *                       updated if necessary to skip optionnal values
     *
     * @return               a pointer to newly allocated struct rbh_filter on
     *                       success, NULL on error and errno is set
     *                       appropriately
     */
    struct rbh_filter *(*build_filter)(struct filters_context *context,
                                       int *index);

    /**
     * Fill information about an entry according to a given directive into a
     * buffer
     *
     * @param fsentry          fsentry whose info should be filled
     * @param format_string    the string from which to get the information to
     *                         fill in \p output
     * @param index            where to start reading in \p format_string. The
     *                         implementation is responsible for modifying the
     *                         index with the amount of characters read by
     *                         itself, NOT including the initial '%'.
     * @param output           an array in which the information can be printed
     *                         according to \p directive.
     * @param output_length    the current length of \p directive. The
     *                         implementation is responsible for modifying the
     *                         output_length with the amount of characters
     *                         written by itself.
     * @param max_length       available size which can be written in \p output
     * @param backend          the backend from which the \p fsentry originates
     *
     * @return                 RBH_DIRECTIVE_KNOWN if the function knows about
     *                         the directive at \p format_string[\p index],
     *                         RBH_DIRECTIVE_UNKNOWN if it doesn't know about
     *                         it,
     *                         RBH_DIRECTIVE_ERROR otherwise
     */
    enum known_directive (*fill_entry_info)(const struct rbh_fsentry *fsentry,
                                            const char *format_string,
                                            size_t *index,
                                            char *output,
                                            size_t *output_length,
                                            int max_length,
                                            const char *backend);

    /**
     * Delete an entry from the filesystem or object store.
     *
     * This function performs the backend‑specific deletion of an entry.
     *
     * @param mi_backend   the mirror backend
     * @param fsentry      the entry to delete
     * @param params       parsed action parameters, or NULL
     *
     * @return             0 on success
     *                     -1 on error and errno is set appropriately
     *                     ENOTSUP if the backend does not support deletion
     */
    int (*delete_entry)(struct rbh_backend *mi_backend,
                        struct rbh_fsentry *fsentry,
                        const struct rbh_delete_params *params);

    /**
     * Fill the projection to retrieve only the information needed
     *
     * @param projection       the projection to fill
     * @param format_string    the string from which to get the information to
     *                         ask for retrieval
     * @param index            where to start reading in \p format_string. The
     *                         implementation is responsible for modifying the
     *                         index with the amount of characters read by
     *                         itself, NOT including the initial '%'.
     *
     * @return                 RBH_DIRECTIVE_KNOWN if the function knows about
     *                         the directive at \p format_string[\p index],
     *                         RBH_DIRECTIVE_UNKNOWN if it doesn't know about
     *                         it,
     *                         RBH_DIRECTIVE_ERROR otherwise
     */
    enum known_directive (*fill_projection)(
        struct rbh_filter_projection *projection,
        const char *format_string, size_t *index
    );

    /**
     * Undelete an entry from a given backend
     *
     * @param backend       a pointer to the backend where the metadata of the
     *                      entry will be retrieved
     * @param path          path to the entry to undelete
     * @param fsentry       fsentry containing essential metadata needed to
     *                      'undelete' a given entry
     *
     * @return              the newly undeleted fsentry, NULL on error
     */
    struct rbh_fsentry *(*undelete)(void *backend, const char *path,
                                    struct rbh_fsentry *fsentry);

    /**
     * Print plugin-specific stats information to a buffer
     *
     * @param plugin_md     the plugin information to print to \p buffer
     * @param buffer        the buffer to print information to
     * @param buffer_size   the size of the buffer available
     *
     * @return              the amount of data written to \p buffer,
     *                      negative value on error
     */
    int (*print_stats)(void *plugin_md, char *buffer, size_t buffer_size);

    /**
     *  Create an events source
     *
     *  @param query    parameters from the uri
     *  @param options  source-specific options (max_changelog, dump_file, ...)
     *  @param md       rbh-fsevents metadata
     *  @param backend  mirror backend
     *
     *  @return         the newly created source, NULL on error
     */
    struct source *(*source_new)(const char *query,
                                 const struct rbh_value_map *options,
                                 struct rbh_fsevents_metadata *md,
                                 struct rbh_backend *backend);
};

/**
 * The following functions are wrappers around the functions defined in the
 * common_ops structure defined above. They will check the function requested
 * is defined and call them if needed, or return an error otherwise.
 *
 * They all use the same arguments as the common_ops functions, though they
 * add on argument, which is the common_ops structure to call.
 *
 * For each of their documentation, check the documentation of the common_ops
 * functions.
 */
static inline void
rbh_pe_common_ops_helper(
    const struct rbh_pe_common_operations *common_ops, const char *backend,
    struct rbh_config *config, char **predicate_helper, char **directive_helper
)
{
    if (common_ops && common_ops->helper) {
        common_ops->helper(backend, config, predicate_helper, directive_helper);
        return;
    }

    errno = ENOTSUP;
    *predicate_helper = NULL;
    *directive_helper = NULL;
}

static inline enum rbh_parser_token
rbh_pe_common_ops_check_valid_token(
    const struct rbh_pe_common_operations *common_ops,
    const char *token
)
{
    if (common_ops && common_ops->check_valid_token)
        return common_ops->check_valid_token(token);

    errno = ENOTSUP;
    return RBH_TOKEN_ERROR;
}

static inline struct rbh_filter_field
rbh_pe_common_ops_sort2field(
    const struct rbh_pe_common_operations *common_ops, const char *string)
{
    struct rbh_filter_field field = { 0 };

    if (common_ops && common_ops->sort2field)
        return common_ops->sort2field(string);

    errno = ENOTSUP;
    return field;
}

static inline struct rbh_filter *
rbh_pe_common_ops_build_filter(
    const struct rbh_pe_common_operations *common_ops,
    struct filters_context *ctx, int *index
)
{
    if (common_ops && common_ops->build_filter)
        return common_ops->build_filter(ctx, index);

    errno = ENOTSUP;
    return NULL;
}

static inline enum known_directive
rbh_pe_common_ops_fill_entry_info(
    const struct rbh_pe_common_operations *common_ops,
    const struct rbh_fsentry *fsentry, const char *format_string, size_t *index,
    char *output, size_t *output_length, int max_length, const char *backend
)
{
    if (common_ops && common_ops->fill_entry_info)
        return common_ops->fill_entry_info(fsentry, format_string, index,
                                           output, output_length, max_length,
                                           backend);

    errno = ENOTSUP;
    return -1;
}

static inline int
rbh_pe_common_ops_delete_entry(const struct rbh_pe_common_operations *ops,
                               struct rbh_backend *mi_backend,
                               struct rbh_fsentry *entry,
                               const struct rbh_delete_params *params)
{
    if (ops && ops->delete_entry)
        return ops->delete_entry(mi_backend, entry, params);

    errno = ENOTSUP;
    return -1;
}

static inline enum known_directive
rbh_pe_common_ops_fill_projection(
    const struct rbh_pe_common_operations *common_ops,
    struct rbh_filter_projection *projection, const char *format_string,
    size_t *index)
{
    if (common_ops && common_ops->fill_projection)
        return common_ops->fill_projection(projection, format_string, index);

    errno = ENOTSUP;
    return -1;
}

static inline struct rbh_fsentry *
rbh_pe_common_ops_undelete(
    const struct rbh_pe_common_operations *common_ops, void *backend,
    const char *path, struct rbh_fsentry *fsentry)
{
    if (common_ops && common_ops->undelete)
        return common_ops->undelete(backend, path, fsentry);

    errno = ENOTSUP;
    return NULL;
}

static inline int
rbh_pe_common_ops_print_stats(
    const struct rbh_pe_common_operations *common_ops, void *plugin_md,
    char *buffer, size_t buffer_size)
{
    if (common_ops && common_ops->print_stats)
        return common_ops->print_stats(plugin_md, buffer, buffer_size);

    errno = ENOTSUP;
    return -1;
}

static inline struct source *
rbh_pe_common_ops_source_new(
    const struct rbh_pe_common_operations *common_ops,
    const char *query, const struct rbh_value_map *options,
    struct rbh_fsevents_metadata *md, struct rbh_backend *backend)
{
    if (common_ops && common_ops->source_new)
        return common_ops->source_new(query, options, md, backend);

    errno = ENOTSUP;
    return NULL;
}

#endif
