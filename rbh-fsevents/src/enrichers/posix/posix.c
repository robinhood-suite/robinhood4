/* This file is part of RobinHood
 * Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
 *                    alternatives
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "value.h"
#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include <errno.h>
#include <error.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <sys/stat.h>
#include <sys/types.h>
#include <sys/xattr.h>

#include <robinhood.h>

#include <robinhood/backends/posix_extension.h>
#include "enricher.h"
#include "internals.h"

#define MIN(X, Y) (((X) < (Y)) ? (X) : (Y))

enum statx_field {
    SF_UNKNOWN,
    SF_TYPE,
    SF_MODE,
    SF_NLINK,
    SF_UID,
    SF_GID,
    SF_ATIME,
    SF_MTIME,
    SF_CTIME,
    SF_INO,
    SF_SIZE,
    SF_BLOCKS,
    SF_BTIME,
    SF_BLKSIZE,
    SF_ATTRIBUTES,
    SF_RDEV,
    SF_DEV,
};

static enum statx_field __attribute__((pure))
str2statx_field(const char *string)
{
    switch (*string++) {
    case 'a': /* atime, attributes */
        if (*string++ != 't')
            break;
        switch (*string++) {
        case 'i': /* atime */
            if (strcmp(string, "me"))
                break;
            return SF_ATIME;
        case 't': /* attributes */
            if (strcmp(string, "ributes"))
                break;
            return SF_ATTRIBUTES;
        }
        break;
    case 'b': /* blksize, blocks, btime */
        switch (*string++) {
        case 'l': /* blksize, blocks */
            switch (*string++) {
            case 'k': /* blksize */
                if (strcmp(string, "size"))
                    break;
                return SF_BLKSIZE;
            case 'o': /* blocks */
                if (strcmp(string, "cks"))
                    break;
                return SF_BLOCKS;
            }
            break;
        case 't': /* btime */
            if (strcmp(string, "ime"))
                break;
            return SF_BTIME;
        }
        break;
    case 'c': /* ctime */
        if (strcmp(string, "time"))
            break;
        return SF_CTIME;
    case 'd': /* dev */
        if (strcmp(string, "ev"))
            break;
        return SF_DEV;
    case 'g': /* gid */
        if (strcmp(string, "id"))
            break;
        return SF_GID;
    case 'i': /* ino */
        if (strcmp(string, "no"))
            break;
        return SF_INO;
    case 'm': /* mode, mtime */
        switch (*string++) {
        case 'o': /* mode */
            if (strcmp(string, "de"))
                break;
            return SF_MODE;
        case 't': /* mtime */
            if (strcmp(string, "ime"))
                break;
            return SF_MTIME;
        }
        break;
    case 'n': /* nlink */
        if (strcmp(string, "link"))
            break;
        return SF_NLINK;
    case 'r': /* rdev */
        if (strcmp(string, "dev"))
            break;
        return SF_RDEV;
    case 's': /* size */
        if (strcmp(string, "ize"))
            break;
        return SF_SIZE;
    case 't': /* type */
        if (strcmp(string, "ype"))
            break;
        return SF_TYPE;
    case 'u': /* uid */
        if (strcmp(string, "id"))
            break;
        return SF_UID;
    }
    return SF_UNKNOWN;
}

static const uint64_t statx_field2flag[] = {
    [SF_TYPE] = RBH_STATX_TYPE,
    [SF_MODE] = RBH_STATX_MODE,
    [SF_NLINK] = RBH_STATX_NLINK,
    [SF_UID] = RBH_STATX_UID,
    [SF_GID] = RBH_STATX_GID,
    [SF_ATIME] = RBH_STATX_ATIME,
    [SF_MTIME] = RBH_STATX_MTIME,
    [SF_CTIME] = RBH_STATX_CTIME,
    [SF_INO] = RBH_STATX_INO,
    [SF_SIZE] = RBH_STATX_SIZE,
    [SF_BLOCKS] = RBH_STATX_BLOCKS,
    [SF_BTIME] = RBH_STATX_BTIME,
    [SF_BLKSIZE] = RBH_STATX_BLKSIZE,
    [SF_ATTRIBUTES] = RBH_STATX_ATTRIBUTES,
    [SF_RDEV] = RBH_STATX_RDEV,
    [SF_DEV] = RBH_STATX_DEV,
};

enum statx_timestamp_field {
    STF_UNKNOWN,
    STF_SEC,
    STF_NSEC,
    _STF_COUNT,
};

static enum statx_timestamp_field __attribute__((pure))
str2statx_timestamp_field(const char *string)
{
    switch (*string++) {
    case 'n': /* nsec */
        if (strcmp(string, "sec"))
            break;
        return STF_NSEC;
    case 's': /* sec */
        if (strcmp(string, "ec"))
            break;
        return STF_SEC;
    }
    return STF_UNKNOWN;
}

static const uint64_t statx_timestamp_field2flag[][_STF_COUNT] = {
    [SF_ATIME] = {
        [STF_SEC] = RBH_STATX_ATIME_SEC,
        [STF_NSEC] = RBH_STATX_ATIME_NSEC,
    },
    [SF_BTIME] = {
        [STF_SEC] = RBH_STATX_BTIME_SEC,
        [STF_NSEC] = RBH_STATX_BTIME_NSEC,
    },
    [SF_CTIME] = {
        [STF_SEC] = RBH_STATX_CTIME_SEC,
        [STF_NSEC] = RBH_STATX_CTIME_NSEC,
    },
    [SF_MTIME] = {
        [STF_SEC] = RBH_STATX_MTIME_SEC,
        [STF_NSEC] = RBH_STATX_MTIME_NSEC,
    },
};

enum statx_device_field {
    SDF_UNKNOWN,
    SDF_MAJOR,
    SDF_MINOR,
    _SDF_COUNT,
};

static enum statx_device_field __attribute__((pure))
str2statx_device_field(const char *string)
{
    if (*string++ != 'm')
        return SDF_UNKNOWN;

    switch (*string++) {
    case 'a': /* major */
        if (strcmp(string, "jor"))
            break;
        return SDF_MAJOR;
    case 'i': /* minor */
        if (strcmp(string, "nor"))
            break;
        return SDF_MINOR;
    }
    return SDF_UNKNOWN;
}

static const uint64_t statx_device_field2flag[][_SDF_COUNT] = {
    [SF_RDEV] = {
        [SDF_MAJOR] = RBH_STATX_RDEV_MAJOR,
        [SDF_MINOR] = RBH_STATX_RDEV_MINOR,
    },
    [SF_DEV] = {
        [SDF_MAJOR] = RBH_STATX_DEV_MAJOR,
        [SDF_MINOR] = RBH_STATX_DEV_MINOR,
    },
};

static int
parse_statx_field(uint64_t *field, const struct rbh_value *value)
{
    const char *key = value->string;

    switch (value->type) {
    case RBH_VT_STRING:
        if (str2statx_field(key) == SF_UNKNOWN) {
            errno = ENOTSUP;
            return -1;
        }
        *field = statx_field2flag[str2statx_field(key)];
        return 0;
    case RBH_VT_MAP:
        if (value->map.count != 1) {
            errno = EINVAL;
            return -1;
        }
        key = value->map.pairs[0].key;
        value = value->map.pairs[0].value;
        if (value->type != RBH_VT_SEQUENCE) {
            errno = EINVAL;
            return -1;
        }

        *field = 0;
        switch (str2statx_field(key)) {
        case SF_UNKNOWN:
            errno = ENOTSUP;
            return -1;
        case SF_ATIME:
        case SF_BTIME:
        case SF_CTIME:
        case SF_MTIME:
            for (size_t i = 0; i < value->sequence.count; i++) {
                const struct rbh_value *subvalue = &value->sequence.values[i];
                const char *subkey;

                if (subvalue->type != RBH_VT_STRING) {
                    errno = EINVAL;
                    return -1;
                }

                subkey = subvalue->string;
                if (str2statx_timestamp_field(subkey) == STF_UNKNOWN) {
                    errno = EINVAL;
                    return -1;
                }
                *field |= statx_timestamp_field2flag[str2statx_field(key)]
                    [str2statx_timestamp_field(subkey)];
            }
            return 0;
        case SF_RDEV:
        case SF_DEV:
            for (size_t i = 0; i < value->sequence.count; i++) {
                const struct rbh_value *subvalue = &value->sequence.values[i];
                const char *subkey;

                if (subvalue->type != RBH_VT_STRING) {
                    errno = EINVAL;
                    return -1;
                }

                subkey = subvalue->string;
                if (str2statx_device_field(subkey) == SDF_UNKNOWN) {
                    errno = EINVAL;
                    return -1;
                }
                *field |= statx_device_field2flag[str2statx_field(key)]
                    [str2statx_device_field(subkey)];
            }
            return 0;
        default:
            errno = EINVAL;
            return -1;
        }
    default:
        errno = ENOTSUP;
        return -1;
    }
}

static int
parse_statx_mask(uint32_t *mask, const struct rbh_value *value)
{
    *mask = 0;

    if (value->type != RBH_VT_SEQUENCE && value->type != RBH_VT_UINT32) {
        errno = EINVAL;
        return -1;
    }

    if (value->type == RBH_VT_SEQUENCE) {
        for (size_t i = 0; i < value->sequence.count; i++) {
            uint64_t field;

            if (parse_statx_field(&field, &value->sequence.values[i]))
                return -1;
            *mask |= field;
        }
    } else {
        *mask |= value->uint32;
    }

    return 0;
}

/* TODO: Partial fields parsing needs to be moved to enricher.c or an internal
 * for both posix and lustre. */
enum partial_field {
    PF_UNKNOWN,
    PF_STATX,
    PF_SYMLINK,
    PF_XATTRS,
};

static enum partial_field __attribute__((pure))
str2partial_field(const char *string)
{
    switch (*string++) {
    case 's': /* statx, symlink */
        switch (*string++) {
        case 't': /* statx */
            if (strcmp(string, "atx")) {
                errno = ENOTSUP;
                return -1;
            }
            return PF_STATX;
        case 'y': /* symlink */
            if (strcmp(string, "mlink")) {
                errno = ENOTSUP;
                return -1;
            }
            return PF_SYMLINK;
        }
        break;
    case 'x': /* xattrs */
        if (strcmp(string, "attrs")) {
            errno = ENOTSUP;
            return -1;
        }
        return PF_XATTRS;
    }

    return PF_UNKNOWN;
}

static int
enrich_statx(struct rbh_statx *dest, const struct rbh_id *id, int mount_fd,
             uint32_t mask, const struct rbh_statx *original,
             struct rbh_enrich_context *ctx)
{
    static const int STATX_FLAGS = AT_STATX_FORCE_SYNC | AT_EMPTY_PATH
                                 | AT_NO_AUTOMOUNT | AT_SYMLINK_NOFOLLOW;
    struct rbh_statx statxbuf;
    int rc;

    rc = rbh_posix_enrich_open_by_id(ctx, mount_fd, id);
    if (rc == -1)
        return rc;

    rc = rbh_posix_enrich_statx(ctx, STATX_FLAGS, mask, &statxbuf);
    if (rc == -1)
        return rc;

    if (original) {
        *dest = *original;
    } else {
        dest->stx_mask = 0;
        dest->stx_mode = 0;
    }

    merge_statx(dest, &statxbuf);
    ctx->einfo.statx = dest;
    return 0;
}

/* The Linux VFS does not allow values of more than 64KiB */
static const size_t XATTR_VALUE_MAX_VFS_SIZE = 1 << 16;

#define MIN_XATTR_VALUES_ALLOC (4 * PATH_MAX)
static __thread struct rbh_sstack *xattrs_values;

static int
posix_extension_enrich(struct enricher *enricher,
                       const struct enrich_request *req,
                       const struct rbh_fsevent *original,
                       struct rbh_enrich_context *ctx)
{
    int n_attrs = 0;

    if (enricher->n_extensions == 0)
        return 0;

    errno = 0;
    for (size_t i = 0; i < enricher->n_extensions; i++) {
        enrich_xattr_t ext_enrich =
            enricher->extension_enrichers[i].enrich_xattr;
        int subcount;

        subcount = ext_enrich(enricher, req, ctx, original);
        if (subcount == -1) {
            if (errno == ENOTSUP)
                continue;

            return -1;
        }

        enricher->fsevent.xattrs.count += subcount;
        n_attrs += subcount;
    }

    /* xattr not supported by any enricher, no enrichment to do */
    return n_attrs;
}

static int
enrich_xattrs(const struct rbh_value *xattrs_to_enrich,
              struct rbh_value_pair **pairs, size_t *pair_count,
              struct rbh_fsevent *enriched,
              const struct rbh_id *id, int mount_fd,
              struct enricher *enricher,
              struct rbh_enrich_context *ctx)
{
    char buffer[XATTR_VALUE_MAX_VFS_SIZE];
    const struct rbh_value *xattrs_seq;
    struct rbh_value *value;
    size_t xattrs_count;
    ssize_t length;
    int rc = 0;
    int fd;

    if (xattrs_to_enrich->type != RBH_VT_SEQUENCE) {
        errno = EINVAL;
        return -1;
    }

    xattrs_seq = xattrs_to_enrich->sequence.values;
    xattrs_count = xattrs_to_enrich->sequence.count;

    rc = rbh_posix_enrich_open_by_id(ctx, mount_fd, id);
    if (rc)
        return rc;

    fd = *ctx->einfo.fd;
    if (enriched->xattrs.count + xattrs_count >= *pair_count) {
        void *tmp;

        tmp = xreallocarray(*pairs, *pair_count + xattrs_count,
                            sizeof(**pairs));

        *pairs = tmp;
        *pair_count = *pair_count + xattrs_count;
    }

    for (size_t i = 0; i < xattrs_count; i++) {
        const char *key = xattrs_seq[i].string;

        length = fgetxattr(fd, key, buffer, sizeof(buffer));
        if (length == -1) {
            value = NULL;
        } else {
            assert(length <= (ssize_t) sizeof(buffer));

            value = create_value_from_xattr(key, buffer, length, xattrs_values);
            if (value == NULL)
                return -1;
        }

        (*pairs)[enriched->xattrs.count].key = xattrs_seq[i].string;
        (*pairs)[enriched->xattrs.count].value = value;
        convert_xattrs_with_operation(&(*pairs)[enriched->xattrs.count], 1,
                                      value == NULL ? "unset" : "set",
                                      xattrs_values);
        enriched->xattrs.count++;
    }

    return 0;
}

static int
enrich_symlink(char symlink[SYMLINK_MAX_SIZE], const struct rbh_id *id,
               int mount_fd, struct rbh_enrich_context *ctx)
{
    ssize_t rc;

    rc = rbh_posix_enrich_open_by_id(ctx, mount_fd, id);
    if (rc)
        return rc;

    rc = readlinkat(*ctx->einfo.fd, "", symlink, SYMLINK_MAX_SIZE - 1);
    if (rc != -1)
        symlink[rc] = 0;

    return rc == -1 ? -1 : 0;
}

int
posix_enrich(struct enricher *enricher,
             const struct rbh_value_pair *partial,
             struct rbh_value_pair **pairs,
             size_t *pair_count,
             struct rbh_fsevent *enriched,
             const struct rbh_fsevent *original,
             struct rbh_enrich_context *ctx)
{
    struct rbh_statx *statxbuf = &enricher->statx;
    int mount_fd = enricher->mount_fd;
    char *symlink = enricher->symlink;
    struct enrich_request req = {0};
    uint32_t statx_mask;

    if (xattrs_values == NULL)
        xattrs_values = rbh_sstack_new(MIN_XATTR_VALUES_ALLOC *
                                       sizeof(struct rbh_value *));

    ctx->values = xattrs_values;

    switch (str2partial_field(partial->key)) {
    case PF_UNKNOWN:
        /* Try enrichers, if they don't know the key, they will return -1
         * with ENOTSUP.
         */
        req.type = ET_XATTR;
        req.xattr = partial;
        break;
    case PF_STATX:
        if (original->type != RBH_FET_UPSERT) {
            errno = EINVAL;
            return -1;
        }

        if (parse_statx_mask(&statx_mask, partial->value))
            return -1;

        if (enrich_statx(statxbuf, &original->id, mount_fd, statx_mask,
                         original->upsert.statx, ctx))
            return -1;

        req.type = ET_STATX;
        req.statx_mask = statx_mask;
        enriched->upsert.statx = statxbuf;
        break;
    case PF_XATTRS:
        if (original->type != RBH_FET_XATTR && original->type != RBH_FET_LINK) {
            errno = EINVAL;
            return -1;
        }

        if (enrich_xattrs(partial->value, pairs, pair_count, enriched,
                          &original->id, mount_fd, enricher, ctx) == -1)
            return -1;

        req.type = ET_XATTR;
        req.xattr = partial;
        break;
    case PF_SYMLINK:
        if (original->type != RBH_FET_UPSERT) {
            errno = EINVAL;
            return -1;
        }

        if (enrich_symlink(symlink, &original->id, mount_fd, ctx))
            return -1;

        enriched->upsert.symlink = symlink;
        break;
    }

    return posix_extension_enrich(enricher, &req, original, ctx);
}

static int
enrich(struct enricher *enricher, const struct rbh_fsevent *original)
{
    struct rbh_fsevent *enriched = &enricher->fsevent;
    struct rbh_value_pair *pairs = enricher->pairs;
    size_t pair_count = enricher->pair_count;
    struct rbh_enrich_context ctx = {0};

    *enriched = *original;
    enriched->xattrs.count = 0;
    ctx.einfo.fd = &enricher->fd;

    for (size_t i = 0; i < original->xattrs.count; i++) {
        const struct rbh_value_pair *pair = &original->xattrs.pairs[i];
        const struct rbh_value_map *partials;

        if (strcmp(pair->key, "rbh-fsevents")) {
            /* XXX: this could be made more efficient by copying ranges of
             *      xattrs (ie. "pairs") after each occurence of "rbh-fsevents".
             */
            if (enriched->xattrs.count + 1 >= pair_count) {
                void *tmp;

                tmp = xreallocarray(pairs, pair_count << 1, sizeof(*pairs));
                enricher->pairs = pairs = tmp;
                enricher->pair_count = pair_count = pair_count << 1;
            }
            pairs[enriched->xattrs.count++] = original->xattrs.pairs[i];
            continue;
        }

        if (pair->value == NULL || pair->value->type != RBH_VT_MAP) {
            errno = EINVAL;
            return -1;
        }
        partials = &pair->value->map;

        for (size_t i = 0; i < partials->count; i++) {
            if (posix_enrich(enricher, &partials->pairs[i],
                             &pairs, &pair_count, enriched,
                             original, &ctx) == -1)
                return -1;
        }

    }
    enriched->xattrs.pairs = pairs;

    return 0;
}


/* Size of the longest possible ID, ie one built from a file handle (cf.
 * rbh_id_from_file_handle()).
 */
#define MAX_ID_SIZE (MAX_HANDLE_SZ + sizeof(short) + sizeof(int))

/* Size of the hexadecimal representation of the longest possible ID, plus
 * its terminating null byte.
 */
#define ID_HEX_SIZE (2 * MAX_ID_SIZE + 1)

/* Convert an fsentry's ID to its hexadecimal representation, written in
 * "buffer", to identify an entry in the logs: an fsevent's name is only
 * meaningful for link events, whereas its ID is always set.
 *
 * Truncate IDs longer than the longest possible one, to not write past
 * "buffer".
 */
static void
id2hex(const struct rbh_id *id, char buffer[ID_HEX_SIZE])
{
    static const char HEXADECIMAL[] = "0123456789abcdef";
    size_t size = MIN(id->size, MAX_ID_SIZE);

    for (size_t i = 0; i < size; i++) {
        unsigned char byte = id->data[i];

        buffer[2 * i] = HEXADECIMAL[byte >> 4];
        buffer[2 * i + 1] = HEXADECIMAL[byte & 0xf];
    }

    buffer[2 * size] = '\0';
}

/* Check whether the parent of a link event is really gone, by opening it
 * by its file handle: llapi_fid2path() failing with ENOENT on the parent
 * only means the record was not found, not that it was deleted.
 */
static bool
link_parent_is_gone(const struct enricher *enricher,
                    const struct rbh_fsevent *fsevent)
{
    struct rbh_enrich_context ctx = {0};
    int fd = 0;
    bool gone;
    int rc;

    ctx.einfo.fd = &fd;

    rc = rbh_posix_enrich_open_by_id(&ctx, enricher->mount_fd,
                                     fsevent->link.parent_id);
    gone = rc == -1 && (errno == ESTALE || errno == ENOENT);

    if (fd > 0)
        close(fd);

    return gone;
}

static __thread struct rbh_id *last_id = NULL;

static const void *
posix_enricher_iter_next(void *iterator)
{
    struct enricher *enricher = iterator;
    const struct rbh_fsevent *fsevent;
    struct rbh_id *id;
    int rc;

skip:
    fsevent = rbh_iter_next(enricher->fsevents);
    if (fsevent == NULL) {
        if (enricher->fd > 0) {
            close(enricher->fd);
            enricher->fd = 0;
        }
        free(last_id);
        last_id = NULL;
        return NULL;
    }

    if (last_id == NULL) {
        last_id = rbh_id_new(fsevent->id.data, fsevent->id.size);
    } else if (!rbh_id_equal(last_id, &fsevent->id)) {
        free(last_id);
        if (enricher->fd > 0) {
            close(enricher->fd);
            enricher->fd = 0;
        }
        id = rbh_id_new(fsevent->id.data, fsevent->id.size);
        last_id = id;
    }

    rc = enrich(enricher, fsevent);
    if (rc) {
        char id_buffer[ID_HEX_SIZE];
        int error = errno;

        if (!enricher->skip_error)
            return NULL;

        /* ESTALE, like ENOENT, means the entry is gone and there is nothing
         * left to enrich: open_by_handle_at() returns it for an unlinked
         * directory whose parent cannot be resolved anymore.  For link
         * events, the error may instead come from llapi_fid2path()
         * resolving the parent of the new name, whose ENOENT only means
         * the record was not found, not that the entry was deleted: skip a
         * link event only if its parent is really gone, not to drop live
         * links.
         */
        if ((error == ESTALE || error == ENOENT) &&
            (fsevent->type != RBH_FET_LINK ||
             link_parent_is_gone(enricher, fsevent))) {
            if (enricher->missing_logs) {
                id2hex(&fsevent->id, id_buffer);
                fprintf(stderr,
                        "Detected stale or deleted entry '%s', skipping it: %s (%d)\n",
                        id_buffer, strerror(error), error);
            }

            enricher->fsevents_md->enrich_skip_count++;
            goto skip;
        }

        id2hex(&fsevent->id, id_buffer);
        fprintf(stderr,
                "Failed to enrich part of entry '%s', may be incomplete in destination: %s (%d)\n",
                id_buffer, strerror(error), error);
    }

    return &enricher->fsevent;
}

void
posix_enricher_iter_destroy(void *iterator)
{
    struct enricher *enricher = iterator;

    rbh_iter_destroy(enricher->fsevents);

    if (xattrs_values) {
        rbh_sstack_destroy(xattrs_values);
        xattrs_values = NULL;
    }

    free(enricher->extension_enrichers);
    free(enricher->symlink);
    free(enricher->pairs);
    free(enricher);
}

static const struct rbh_iterator_operations POSIX_ENRICHER_ITER_OPS = {
    .next = posix_enricher_iter_next,
    .destroy = posix_enricher_iter_destroy,
};

static const struct rbh_iterator POSIX_ENRICHER_ITERATOR = {
    .ops = &POSIX_ENRICHER_ITER_OPS,
};

#define INITIAL_PAIR_COUNT (1 << 7)

static void
setup_enrichers(struct enricher *enricher, const char *type,
                struct rbh_value *enrichers)
{
    /* rbh_config_find should make sure of this */
    assert(enrichers->type == RBH_VT_SEQUENCE);

    enricher->n_extensions = enrichers->sequence.count;
    enricher->extension_enrichers = xmalloc(
        sizeof(*enricher->extension_enrichers) * enricher->n_extensions
        );

    for (size_t i = 0; i < enrichers->sequence.count; i++) {
        const char *name;

        if (enrichers->sequence.values[i].type != RBH_VT_STRING)
            error(EXIT_FAILURE, 0, "%s: invalid enricher type '%s', expected string",
                  type,
                  value_type2str(enrichers->sequence.values[i].type));

        name = enrichers->sequence.values[i].string;

        if (!strcmp(name, "lustre")) {
            enricher->extension_enrichers[i].name = "lustre";
            enricher->extension_enrichers[i].enrich_xattr =
                lustre_enrich_fsevent;
            lustre_fsevents_enricher_init();
            continue;
        } else if (!strcmp(name, "retention")) {
            enricher->extension_enrichers[i].name = "retention";
            enricher->extension_enrichers[i].enrich_xattr =
                retention_enrich_fsevent;
            continue;
        } else if (!strcmp(name, "sparse")) {
            enricher->extension_enrichers[i].name = "sparse";
            enricher->extension_enrichers[i].enrich_xattr =
                sparse_enrich_fsevent;
            continue;
#ifdef HAVE_ACL
        } else if (!strcmp(name, "acl")) {
            enricher->extension_enrichers[i].name = "acl";
            enricher->extension_enrichers[i].enrich_xattr =
                acl_enrich_fsevent;
            continue;
#endif
#ifdef HAVE_SELINUX
        } else if (!strcmp(name, "selinux")) {
            enricher->extension_enrichers[i].name = "selinux";
            enricher->extension_enrichers[i].enrich_xattr =
                selinux_enrich_fsevent;
            continue;
#endif
        } else {
            error(EXIT_FAILURE, 0,  "Unknown enricher '%s'", name);
        }
    }
}

static void
setup_fsevent_enrichers(struct enricher *enricher, const char *type)
{
    struct rbh_value enrichers;
    int rc;

    enricher->extension_enrichers = NULL;
    enricher->n_extensions = 0;

    if (!type)
        return;

    rc = rbh_config_find_backend(type, "enrichers", &enrichers,
                                 RBH_VT_SEQUENCE);
    switch (rc) {
    case KPR_FOUND:
        setup_enrichers(enricher, type, &enrichers);
        break;
    case KPR_NOT_FOUND:
        break;
    case KPR_ERROR:
        error(EXIT_FAILURE, errno, "faild to retrieve 'enrichers' key in configuration");
        break;
    }
}

struct rbh_iterator *
posix_iter_enrich(struct enrich_iter_builder *builder,
                  struct rbh_iterator *fsevents, bool skip_error,
                  bool missing_logs)
{
    struct rbh_value_pair *pairs;
    struct enricher *enricher;
    char *symlink;

    symlink = xmalloc(SYMLINK_MAX_SIZE);

    pairs = xreallocarray(NULL, INITIAL_PAIR_COUNT, sizeof(*pairs));

    enricher = xmalloc(sizeof(*enricher));

    enricher->iterator = POSIX_ENRICHER_ITERATOR;
    enricher->backend = builder->backend;
    enricher->fsevents = fsevents;
    enricher->fd = 0;
    enricher->mount_fd = builder->mount_fd;
    enricher->mount_path = builder->mount_path;
    enricher->pairs = pairs;
    enricher->pair_count = INITIAL_PAIR_COUNT;
    enricher->symlink = symlink;
    enricher->skip_error = skip_error;
    enricher->missing_logs = missing_logs;
    enricher->fsevents_md = builder->fsevents_md;
    setup_fsevent_enrichers(enricher, builder->type);

    return &enricher->iterator;
}

struct no_partial_iterator {
    struct rbh_iterator iterator;
    struct rbh_iterator *fsevents;
};

static const void *
no_partial_iter_next(void *iterator)
{
    struct no_partial_iterator *no_partial = iterator;
    const struct rbh_fsevent *fsevent;

    fsevent = rbh_iter_next(no_partial->fsevents);
    if (fsevent == NULL)
        return fsevent;

    for (size_t i = 0; i < fsevent->xattrs.count; i++) {
        const struct rbh_value_pair *pair = &fsevent->xattrs.pairs[i];

        if (strcmp(pair->key, "rbh-fsevents") == 0) {
            error(0, 0,
                  "cannot update backends with partial fsevents, use '--enrich'");
            /* The reasoning being that partial fsevents are internal to
             * rbh-fsevents and should not leak to backends, where others might
             * be tempted to interpret them.
             */
            errno = EINVAL;
            return NULL;
        }
    }

    return fsevent;
}

static void
no_partial_iter_destroy(void *iterator)
{
    struct no_partial_iterator *no_partial = iterator;

    rbh_iter_destroy(no_partial->fsevents);
    free(no_partial);
}

static const struct rbh_iterator_operations NO_PARTIAL_ITER_OPS = {
    .next = no_partial_iter_next,
    .destroy = no_partial_iter_destroy,
};

static const struct rbh_iterator NO_PARTIAL_ITERATOR = {
    .ops = &NO_PARTIAL_ITER_OPS,
};

struct rbh_iterator *
iter_no_partial(struct rbh_iterator *fsevents)
{
    struct no_partial_iterator *no_partial;

    no_partial = xmalloc(sizeof(*no_partial));

    no_partial->iterator = NO_PARTIAL_ITERATOR;
    no_partial->fsevents = fsevents;
    return &no_partial->iterator;
}

/*----------------------------------------------------------------------------*
 *                            posix_backend_enrich                            *
 *----------------------------------------------------------------------------*/

static struct rbh_iterator *
posix_enrich_iter_builder_build_iter(void *_builder,
                                     struct rbh_iterator *fsevents,
                                     bool skip_error,
                                     bool missing_logs)
{
    struct enrich_iter_builder *builder = _builder;

    return posix_iter_enrich(builder, fsevents, skip_error, missing_logs);
}

#define MIN_VALUES_SSTACK_ALLOC (1 << 6)
struct rbh_sstack *source_backends_sstack;

static void __attribute__((destructor))
destroy_source_backends_sstack(void)
{
    if (source_backends_sstack)
        rbh_sstack_destroy(source_backends_sstack);
}

static struct rbh_value_map *
posix_enrich_iter_builder_get_source_backends(void *_builder)
{
    struct enrich_iter_builder *builder = _builder;
    struct rbh_value *backend_source_sequence;
    struct enricher enricher = { 0 };
    struct rbh_value_map *map_value;
    struct rbh_value_pair *pair;
    struct rbh_value *backends;
    int i;

    setup_fsevent_enrichers(&enricher, builder->type);

    if (source_backends_sstack == NULL)
        source_backends_sstack = rbh_sstack_new(
            MIN_VALUES_SSTACK_ALLOC * (sizeof(struct rbh_value_map *))
        );

    backends = RBH_SSTACK_PUSH(source_backends_sstack, NULL,
                               (enricher.n_extensions + 1) * sizeof(*backends));

    for (i = 0; i < enricher.n_extensions; ++i) {
        const char *name = enricher.extension_enrichers[i].name;

        backends[i].type = RBH_VT_MAP;
        backends[i].map = rbh_posix_get_source_map(false, name,
                                                   source_backends_sstack);
    }

    backends[i].type = RBH_VT_MAP;
    backends[i].map = rbh_posix_get_source_map(true, NULL,
                                               source_backends_sstack);

    backend_source_sequence = RBH_SSTACK_PUSH(source_backends_sstack, NULL,
                                              sizeof(*backend_source_sequence));
    backend_source_sequence->type = RBH_VT_SEQUENCE;
    backend_source_sequence->sequence.values = backends;
    backend_source_sequence->sequence.count = enricher.n_extensions + 1;

    pair = RBH_SSTACK_PUSH(source_backends_sstack, NULL, sizeof(*pair));
    pair->key = "backend_source";
    pair->value = backend_source_sequence;

    map_value = RBH_SSTACK_PUSH(source_backends_sstack, NULL,
                                sizeof(*map_value));
    map_value->pairs = pair;
    map_value->count = 1;

    free(enricher.extension_enrichers);

    return map_value;
}

void
posix_enrich_iter_builder_destroy(void *_builder)
{
    struct enrich_iter_builder *builder = _builder;

    rbh_backend_destroy(builder->backend);
    close(builder->mount_fd);
    free((char *)builder->mount_path);
    free((char *)builder->type);
    free(builder);
}

static const struct enrich_iter_builder_operations
POSIX_ENRICH_ITER_BUILDER_OPS = {
    .build_iter = posix_enrich_iter_builder_build_iter,
    .get_source_backends = posix_enrich_iter_builder_get_source_backends,
    .destroy = posix_enrich_iter_builder_destroy,
};

const struct enrich_iter_builder POSIX_ENRICH_ITER_BUILDER = {
    .name = "posix",
    .ops = &POSIX_ENRICH_ITER_BUILDER_OPS,
};

struct enrich_iter_builder *
posix_enrich_iter_builder(struct rbh_backend *backend, const char *type,
                          const char *mount_path,
                          struct rbh_fsevents_metadata *fsevents_md)
{
    struct enrich_iter_builder *builder;

    builder = xmalloc(sizeof(*builder));

    *builder = POSIX_ENRICH_ITER_BUILDER;

    builder->backend = backend;
    builder->type = xstrdup(type);
    builder->mount_fd = open(mount_path, O_RDONLY | O_CLOEXEC);
    if (builder->mount_fd == -1)
        error(EXIT_FAILURE, errno, "open: %s", mount_path);

    builder->mount_path = xstrdup(mount_path);
    builder->fsevents_md = fsevents_md;

    return builder;
}
