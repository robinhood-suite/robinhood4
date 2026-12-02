/* This file is part of RobinHood
 * Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
 *                    alternatives
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include <errno.h>
#include <error.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <robinhood.h>

#include "enricher.h"
#include "internals.h"

#include <robinhood/backend.h>
#include <robinhood/backends/lustre.h>
#include <robinhood/backends/posix.h>
#include <robinhood/backends/posix_extension.h>
#include <robinhood/plugin.h>
#include <robinhood/utils.h>

static struct rbh_value *(*lustre_fid2path)(const char *mount_path,
                                            const struct rbh_id *parent_id,
                                            const char *name,
                                            struct rbh_sstack *values);

static pthread_once_t lustre_fid2path_once = PTHREAD_ONCE_INIT;

static void
lustre_fid2path_init(void)
{
    char *extension;
    int save_errno;

    /* The fid to path resolution is provided by the Lustre extension of the
     * POSIX backend, which is loaded at runtime like any other backend so
     * that rbh-fsevents itself does not need to be built with Lustre
     * support.
     */
    if (asprintf(&extension, "%s-%s-ext", RBH_POSIX_BACKEND_NAME,
                 RBH_LUSTRE_BACKEND_NAME) < 0)
        error(EXIT_FAILURE, ENOMEM, "asprintf");

    lustre_fid2path = rbh_plugin_import(extension, "rbh_lustre_fid2path");
    save_errno = errno;
    free(extension);
    errno = save_errno;

    if (lustre_fid2path == NULL) {
        if (errno == RBH_BACKEND_ERROR)
            error(EXIT_FAILURE, 0, "Unable to load the Lustre backend: %s",
                  rbh_backend_error);
        error(EXIT_FAILURE, errno, "Unable to load the Lustre backend");
    }
}

void
lustre_fsevents_enricher_init(void)
{
    pthread_once(&lustre_fid2path_once, lustre_fid2path_init);
}

static int
enrich_path(const char *mount_path, const struct rbh_id *id, const char *name,
            struct rbh_sstack *xattrs_values, struct rbh_value **_value)
{
    pthread_once(&lustre_fid2path_once, lustre_fid2path_init);

    *_value = lustre_fid2path(mount_path, id, name, xattrs_values);
    if (*_value == NULL)
        return -1;

    return 1;
}

static int
rbh_lustre_enrich_statx(struct rbh_enrich_context *ctx, int flags,
                        unsigned int mask, struct rbh_statx *restrict statxbuf,
                        const char *path)
{
    int rc;

    if (ctx->einfo.statx)
        return 0;

    rc = rbh_statx(0, path, flags, mask | RBH_STATX_MODE, statxbuf);

    ctx->einfo.statx = statxbuf;

    return rc;
}


static int
lustre_enrich_xattr(struct enricher *enricher,
                    const struct rbh_value_pair *xattr,
                    struct rbh_enrich_context *ctx,
                    const struct rbh_fsevent *original)
{
    static const int STATX_FLAGS = AT_STATX_FORCE_SYNC | AT_EMPTY_PATH
                                 | AT_NO_AUTOMOUNT | AT_SYMLINK_NOFOLLOW;
    struct rbh_value_pair *pairs;
    size_t n_xattrs;
    int rc;

    n_xattrs = enricher->fsevent.xattrs.count;
    pairs = enricher->pairs;

    if (!strcmp(xattr->key, "lustre")) {
        int count;

        rc = rbh_posix_enrich_open_by_id(ctx, enricher->mount_fd,
                                         &original->id);
        if (rc == -1)
            return rc;

        rc = rbh_posix_enrich_statx(ctx, STATX_FLAGS, RBH_STATX_MODE,
                                    &enricher->statx);
        if (rc == -1)
            return rc;

        count = rbh_backend_get_attribute(enricher->backend,
                                          RBH_LEF_LUSTRE | RBH_LEF_ALL_NOFID,
                                          ctx, &pairs[n_xattrs],
                                          enricher->pair_count - n_xattrs);

        rc = convert_xattrs_with_operation(&pairs[n_xattrs], count, "set",
                                           ctx->values);
        if (rc == -1)
            return rc;

        return count;

    } else if (!strcmp(xattr->key, "path")) {
        struct rbh_value *value;
        int size;

        size = enrich_path(enricher->mount_path, original->link.parent_id,
                           original->link.name, ctx->values, &value);
        if (size == -1)
            return -1;

        /* If from a rename and the entry is a directory, don't set the path.
         * It will be update later by rbh-update.
         */
        if (original->type == RBH_FET_LINK && original->link.rename) {
           char *path;
            /* We need to compute the asbolute path because we can't use
             * open_by_handle_at with mknod and socket entry
             *
             * XXX: Maybe we should have a fallback when we can't use
             * open_by_handle_at() and use open() with the path ?
             * */
           if(asprintf(&path, "%s%s", enricher->mount_path, value->string) < 0)
                return -1;

            rc = rbh_lustre_enrich_statx(ctx, STATX_FLAGS, RBH_STATX_MODE,
                                         &enricher->statx, path);

            free(path);
            if (rc == -1)
                return rc;

            if (S_ISDIR(ctx->einfo.statx->stx_mode))
                return 0;
        }

        pairs[enricher->fsevent.xattrs.count].key = "path";
        pairs[enricher->fsevent.xattrs.count].value = value;

        return size;
    } else {
        errno = ENOTSUP;
        return -1;
    }
}

int
lustre_enrich_fsevent(struct enricher *enricher,
                      const struct enrich_request *req,
                      struct rbh_enrich_context *ctx,
                      const struct rbh_fsevent *original)
{
    switch (req->type) {
    case ET_STATX:
        errno = ENOTSUP;
        return -1;
    case ET_XATTR:
        return lustre_enrich_xattr(enricher, req->xattr, ctx, original);
    case ET_INVAL:
        errno = ENOTSUP;
        return -1;
    }

    __builtin_unreachable();
}
