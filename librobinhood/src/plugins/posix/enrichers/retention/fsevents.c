/* This file is part of RobinHood
 * Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
 *                    alternatives
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include <backends/posix_extension.h>
#include <robinhood/backends/retention.h>
#include <robinhood/config.h>
#include <robinhood/statx.h>
#include <robinhood/utils.h>

static __thread const char *retention_attribute = NULL;

static int
retention_enrich_statx(struct rbh_fsevent_enrich_args *args,
                       struct rbh_enrich_context *ctx,
                       const struct rbh_fsevent *original)
{
    struct rbh_value_pair *pairs;
    size_t n_xattrs;
    int count;
    int rc;

    n_xattrs = args->fsevent->xattrs.count;
    pairs = args->pairs;

    count = rbh_backend_get_attribute(args->backend,
                                      RBH_REF_RETENTION | RBH_REF_ALL,
                                      ctx, &pairs[n_xattrs],
                                      args->pair_count - n_xattrs);

    rc = convert_xattrs_with_operation(&pairs[n_xattrs], count, "set",
                                       ctx->values);
    if (rc)
        return rc;

    return count;
}

static int
retention_enrich_xattr(struct rbh_fsevent_enrich_args *args,
                       const struct rbh_value_pair *xattr,
                       struct rbh_enrich_context *ctx,
                       const struct rbh_fsevent *original)
{
    struct rbh_value_pair *pairs;
    size_t n_xattrs;
    int count;
    int rc;

    if (strcmp(xattr->key, retention_attribute)) {
        errno = ENOTSUP;
        return -1;
    }

    /* Decrement xattr count to replace the binary value of the xattr. This is
     * necessary since the key of the retention attribute is the same as the
     * name of the extended attribute. Not replacing the old value would result
     * in a duplicate key in the DB request that isn't allowed.
     */
    assert(args->fsevent->xattrs.count > 0);
    args->fsevent->xattrs.count--;
    n_xattrs = args->fsevent->xattrs.count;
    pairs = args->pairs;

    count = rbh_backend_get_attribute(args->backend,
                                      RBH_REF_RETENTION | RBH_REF_ALL,
                                      ctx, &pairs[n_xattrs],
                                      args->pair_count - n_xattrs + 1);

    rc = convert_xattrs_with_operation(&pairs[n_xattrs], count, "set",
                                       ctx->values);
    if (rc)
        return rc;

    return count;
}

int
rbh_retention_enrich_fsevent(struct rbh_fsevent_enrich_args *args,
                             const struct rbh_enrich_request *req,
                             struct rbh_enrich_context *ctx,
                             const struct rbh_fsevent *original)
{
    if (!retention_attribute)
        retention_attribute = rbh_config_get_string(XATTR_EXPIRES_KEY,
                                                    "user.expires");

    if (!retention_attribute) {
        errno = ENOTSUP;
        return -1;
    }

    switch (req->type) {
    case ET_STATX:
        if (req->statx_mask &
            (RBH_STATX_ATIME | RBH_STATX_MTIME | RBH_STATX_CTIME))
            return retention_enrich_statx(args, ctx, original);

        errno = ENOTSUP;
        return -1;
    case ET_XATTR:
        return retention_enrich_xattr(args, req->xattr, ctx, original);
    case ET_INVAL:
        errno = ENOTSUP;
        return -1;
    }

    __builtin_unreachable();
}
