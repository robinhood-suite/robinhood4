/* This file is part of RobinHood
 * Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
 *                    alternatives
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include <errno.h>
#include <error.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <lustre/lustreapi.h>
#include <linux/lustre/lustre_fid.h>

#include <robinhood.h>

#include <robinhood/backend.h>
#include <robinhood/backends/lustre.h>
#include <robinhood/backends/posix.h>
#include <robinhood/backends/posix_extension.h>
#include <robinhood/plugin.h>
#include <robinhood/utils.h>

struct rbh_value *
lustre_fid2path(const char *mount_path, const struct rbh_id *parent_id,
                const char *name, struct rbh_sstack *values)
{
    const struct lu_fid *fid = rbh_lu_fid_from_id(parent_id);
    size_t name_length = strlen(name);
    struct rbh_value *value;
    char fid_str[FID_LEN];
    long long recno = 0;
    size_t path_length;
    int linkno = 0;
    char *path;
    int rc;

    path = RBH_SSTACK_PUSH(values, NULL, PATH_MAX);

    rc = sprintf(fid_str, DFID, PFID(fid));
    if (rc < 0)
        return NULL;

    /* lustre path */
    path[0] = '/';
    rc = llapi_fid2path(mount_path, fid_str, path + 1,
                        PATH_MAX - name_length - 2, &recno, &linkno);
    if (rc) {
        errno = -rc;
        return NULL;
    }

    /* If not called on the root, llapi_fid2path_at will return "path/to",
     * meaning we need to lead the path by a '/' and add one at its end before
     * appending the file name, thus having "/path/to/file".
     * But, if called on the root, it will return "/", thus having "///file" as
     * the file path; we need to truncate the first two slashes before appending
     * the file name.
     */
    if (path[1] == '/' && path[2] == 0)
        path[0] = 0;

    path_length = strlen(path);
    /* remove the extra space left in the sstack */
    rc = rbh_sstack_pop(values, PATH_MAX - (path_length + name_length + 2));
    if (rc)
        return NULL;

    path[path_length] = '/';
    strcpy(&path[path_length + 1], name);

    value = RBH_SSTACK_PUSH(values, NULL, sizeof(*value));

    value->type = RBH_VT_STRING;
    value->string = path;

    return value;
}

static int
enrich_path(const char *mount_path, const struct rbh_id *id, const char *name,
            struct rbh_sstack *xattrs_values, struct rbh_value **_value)
{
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
lustre_enrich_xattr(struct rbh_fsevent_enrich_args *args,
                    const struct rbh_value_pair *xattr,
                    struct rbh_enrich_context *ctx,
                    const struct rbh_fsevent *original)
{
    static const int STATX_FLAGS = AT_STATX_FORCE_SYNC | AT_EMPTY_PATH
                                 | AT_NO_AUTOMOUNT | AT_SYMLINK_NOFOLLOW;
    struct rbh_value_pair *pairs;
    size_t n_xattrs;
    int rc;

    n_xattrs = args->fsevent->xattrs.count;
    pairs = args->pairs;

    if (!strcmp(xattr->key, "lustre")) {
        int count;

        rc = rbh_posix_enrich_open_by_id(ctx, args->mount_fd, &original->id);
        if (rc == -1)
            return rc;

        rc = rbh_posix_enrich_statx(ctx, STATX_FLAGS, RBH_STATX_MODE,
                                    args->statx);
        if (rc == -1)
            return rc;

        count = rbh_backend_get_attribute(args->backend,
                                          RBH_LEF_LUSTRE | RBH_LEF_ALL_NOFID,
                                          ctx, &pairs[n_xattrs],
                                          args->pair_count - n_xattrs);

        rc = convert_xattrs_with_operation(&pairs[n_xattrs], count, "set",
                                           ctx->values);
        if (rc == -1)
            return rc;

        return count;

    } else if (!strcmp(xattr->key, "path")) {
        struct rbh_value *value;
        int size;

        size = enrich_path(args->mount_path, original->link.parent_id,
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
           if(asprintf(&path, "%s%s", args->mount_path, value->string) < 0)
                return -1;

            rc = rbh_lustre_enrich_statx(ctx, STATX_FLAGS, RBH_STATX_MODE,
                                         args->statx, path);

            free(path);
            if (rc == -1)
                return rc;

            if (S_ISDIR(ctx->einfo.statx->stx_mode))
                return 0;
        }

        pairs[args->fsevent->xattrs.count].key = "path";
        pairs[args->fsevent->xattrs.count].value = value;

        return size;
    } else {
        errno = ENOTSUP;
        return -1;
    }
}

int
rbh_lustre_enrich_fsevent(struct rbh_fsevent_enrich_args *args,
                          const struct rbh_enrich_request *req,
                          struct rbh_enrich_context *ctx,
                          const struct rbh_fsevent *original)
{
    switch (req->type) {
    case ET_STATX:
        errno = ENOTSUP;
        return -1;
    case ET_XATTR:
        return lustre_enrich_xattr(args, req->xattr, ctx, original);
    case ET_INVAL:
        errno = ENOTSUP;
        return -1;
    }

    __builtin_unreachable();
}
