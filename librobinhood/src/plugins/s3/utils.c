/* This file is part of RobinHood
 * Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
 *                    alternatives
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include <error.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>

#include "robinhood/config.h"
#include "robinhood/sstack.h"
#include "robinhood/statx.h"
#include "robinhood/utils.h"

#include "s3_wrapper.h"
#include "s3_internals.h"

struct s3_object *
get_next_object(struct s3_iterator *s3_iter)
{
    int64_t *curr_bkt_id = &s3_iter->bkt_data.current_id;
    int64_t *curr_obj_id = &s3_iter->obj_data.current_id;

    if (s3_iter->bkt_data.length == 0) {
        errno = ENODATA;
        return NULL;
    }

    if (*curr_obj_id == s3_iter->obj_data.length - 1 ||
        s3_iter->obj_data.length == 0) {
        do {
            (*curr_bkt_id)++;
            if (*curr_bkt_id >= s3_iter->bkt_data.length) {
                errno = ENODATA;
                return NULL;
            }

            s3_delete_object_list(s3_iter->obj_data.length,
                                  s3_iter->obj_data.list);
            s3_get_object_list(s3_iter->bkt_data.list[*curr_bkt_id],
                               &s3_iter->obj_data.length,
                               &s3_iter->obj_data.list);
        } while (s3_iter->obj_data.length == 0);
        *curr_obj_id = 0;
    } else {
        (*curr_obj_id)++;
    }
    return &s3_iter->obj_data.list[*curr_obj_id];
}

static int
fill_path(char *path, struct rbh_value_pair **_pairs, struct rbh_sstack *values)
{
    struct rbh_value *path_value;
    struct rbh_value_pair *pair;

    path_value = RBH_SSTACK_PUSH(values, NULL, sizeof(*path_value));
    path_value->type = RBH_VT_STRING;
    path_value->string = path;

    pair = RBH_SSTACK_PUSH(values, NULL, sizeof(*pair));
    pair->key = "path";
    pair->value = path_value;

    *_pairs = pair;

    return 0;
}

static int
fill_user_metadata(struct rbh_value_pair *pairs, int *count,
                   struct rbh_sstack *values)
{
    size_t custom_size = s3_get_custom_size();
    char *key = "user_metadata";
    size_t len_key;

    len_key = strlen(key);

    for (size_t i = 0; i < custom_size; ++i) {
        struct rbh_value *attr_value;
        struct map_entry *entry;
        char *md_key;
        size_t len;

        entry = s3_get_user_metadata_entry();

        attr_value = RBH_SSTACK_PUSH(values, NULL, sizeof(*attr_value));

        attr_value->type = RBH_VT_STRING;
        attr_value->string = RBH_SSTACK_PUSH(values, entry->value,
                                             strlen(entry->value) + 1);

        len = len_key + strlen(entry->key) + 2;
        md_key = RBH_SSTACK_PUSH(values, NULL, len);
        if (sprintf(md_key, "%s.%s", key, entry->key) <= 0)
            return -1;

        pairs[*count].key = md_key;
        pairs[*count].value = attr_value;
        (*count)++;
    }

    return 0;
}

void *
s3_iter_next(void *iterator)
{
    struct s3_iterator *s3_iter = iterator;
    struct rbh_fsentry *fsentry = NULL;
    struct rbh_value_pair *inode_pairs;
    struct rbh_value_map inode_xattrs;
    struct rbh_value_pair *ns_pairs;
    struct rbh_value_map ns_xattrs;
    struct rbh_value *bucket_value;
    struct rbh_statx statx = {0};
    struct rbh_id parent_id;
    char *current_bucket;
    struct s3_object *current_object;
    struct rbh_id id;
    char *full_path;
    size_t md_size;
    int count = 1;
    size_t length;
    int rc;

    current_object = get_next_object(s3_iter);
    if (current_object == NULL)
        return NULL;

    current_bucket = s3_iter->bkt_data.list[s3_iter->bkt_data.current_id];

    if (!s3_fetch_user_metadata(current_bucket, current_object->key))
        return NULL;

    length = strlen(current_bucket) + strlen(current_object->key) + 2;
    full_path = xmalloc(length);

    rc = snprintf(full_path, length, "%s/%s", current_bucket,
                  current_object->key);
    if (rc == -1)
        goto err;

    id.data = RBH_SSTACK_PUSH(s3_iter->values, full_path,
                              strlen(full_path) + 1);
    id.size = strlen(full_path);

    parent_id.size = 0;

    statx.stx_mask = RBH_STATX_SIZE | RBH_STATX_MTIME;
    statx.stx_size = current_object->size;
    statx.stx_mtime.tv_sec = current_object->mtime;
    statx.stx_mtime.tv_nsec = 0;

    rc = fill_path(full_path, &ns_pairs, s3_iter->values);
    if (rc)
        goto err;

    ns_xattrs.pairs = ns_pairs;
    ns_xattrs.count = 1;

    md_size = s3_get_custom_size();
    inode_pairs = RBH_SSTACK_PUSH(s3_iter->values, NULL,
                                  sizeof(*inode_pairs) * (1 + md_size));

    /* Add the bucket name in the inode xattrs */
    bucket_value = RBH_SSTACK_PUSH(s3_iter->values, NULL,
                                   sizeof(*bucket_value));
    bucket_value->type = RBH_VT_STRING;
    bucket_value->string = RBH_SSTACK_PUSH(s3_iter->values, current_bucket,
                                           strlen(current_bucket) + 1);
    inode_pairs[0].key = "bucket";
    inode_pairs[0].value = bucket_value;

    if (md_size > 0)
        if (fill_user_metadata(inode_pairs, &count, s3_iter->values))
            return NULL;

    inode_xattrs.pairs = inode_pairs;
    inode_xattrs.count = count;

    fsentry = rbh_fsentry_new(&id, &parent_id, current_object->key, &statx,
                              &ns_xattrs, &inode_xattrs, NULL);

err:
    free(full_path);
    return fsentry;
}
