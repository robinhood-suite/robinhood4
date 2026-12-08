/* This file is part of RobinHood
 * Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
 *                    alternatives
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#ifndef ROBINHOOD_RETENTION_INTERNALS_H
#define ROBINHOOD_RETENTION_INTERNALS_H

#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include <stddef.h>
#include <stdint.h>

#include <robinhood/action.h>
#include <robinhood/backend.h>
#include <robinhood/config.h>
#include <robinhood/fsentry.h>

struct rbh_entry_info;
struct rbh_value_pair;
struct rbh_sstack;
struct rbh_fsevent_enrich_args;
struct rbh_enrich_request;
struct rbh_enrich_context;
struct rbh_fsevent;

int
rbh_retention_setup(void);

int
rbh_retention_enrich(struct rbh_entry_info *einfo, uint64_t flags,
                     struct rbh_value_pair *pairs,
                     size_t pairs_count,
                     struct rbh_sstack *values);

int
rbh_retention_enrich_fsevent(struct rbh_fsevent_enrich_args *args,
                             const struct rbh_enrich_request *req,
                             struct rbh_enrich_context *ctx,
                             const struct rbh_fsevent *original);

/**
 * The following functions are implementations of the different callbacks of the
 * `rbh_pe_common_operations` structure. Their documentation is the same as the
 * one given for the structure's callbacks.
 */
void
rbh_retention_helper(__attribute__((unused)) const char *backend,
                     __attribute__((unused)) struct rbh_config *config,
                     char **predicate_helper, char **directive_helper);

enum rbh_parser_token
rbh_retention_check_valid_token(const char *token);

struct rbh_filter_field
rbh_retention_sort2field(const char *attribute);

struct rbh_filter *
rbh_retention_build_filter(struct filters_context *context, int *index);

enum known_directive
rbh_retention_fill_entry_info(const struct rbh_fsentry *fsentry,
                              const char *format_string, size_t *index,
                              char *output, size_t *output_length,
                              int max_length,
                              __attribute__((unused)) const char *backend);

enum known_directive
rbh_retention_fill_projection(struct rbh_filter_projection *projection,
                              const char *format_string, size_t *index);

#endif
