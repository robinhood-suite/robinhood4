/* This file is part of RobinHood
 * Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
 *                    alternatives
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#ifndef RBH_LUSTRE_INTERNALS_H
#define RBH_LUSTRE_INTERNALS_H

#include <unistd.h>
#include <stdint.h>

#include <robinhood/action.h>
#include <robinhood/filter.h>

struct rbh_entry_info;
struct rbh_config;
struct rbh_filter_projection;
struct rbh_value_pair;
struct rbh_sstack;
struct rbh_fsevents_metadata;
struct rbh_fsevent_enrich_args;
struct rbh_fsevent;
struct rbh_enrich_context;
struct rbh_enrich_request;

int
rbh_lustre_enrich(struct rbh_entry_info *einfo, uint64_t flags,
                  struct rbh_value_pair *pairs,
                  size_t pairs_count,
                  struct rbh_sstack *values);

struct source *
rbh_lustre_source_new(const char *query,
                      const struct rbh_value_map *options,
                      struct rbh_fsevents_metadata *fsevents_md,
                      struct rbh_backend *backend);


int
rbh_lustre_enrich_fsevent(struct rbh_fsevent_enrich_args *args,
                          const struct rbh_enrich_request *req,
                          struct rbh_enrich_context *ctx,
                          const struct rbh_fsevent *original);

/**
 * The following functions are implementations of the different callbacks of the
 * `rbh_pe_common_operations` structure. Their documentation is the same as the
 * one given for the structure's callbacks.
 */
void
rbh_lustre_helper(__attribute__((unused)) const char *backend,
                  __attribute__((unused)) struct rbh_config *config,
                  char **predicate_helper, char **directive_helper);

enum rbh_parser_token
rbh_lustre_check_valid_token(const char *token);

struct rbh_filter *
rbh_lustre_build_filter(struct filters_context *context, int *index);

struct rbh_fsentry *
rbh_lustre_undelete(void *backend, const char *path,
                    struct rbh_fsentry *fsentry);

enum known_directive
rbh_lustre_fill_entry_info(const struct rbh_fsentry *fsentry,
                           const char *format_string, size_t *index,
                           char *output, size_t *output_length, int max_length,
                           __attribute__((unused)) const char *backend);

enum known_directive
rbh_lustre_fill_projection(struct rbh_filter_projection *projection,
                           const char *format_string, size_t *index);

#endif
