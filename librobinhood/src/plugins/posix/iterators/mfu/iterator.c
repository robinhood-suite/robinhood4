/* This file is part of RobinHood
 * Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
 *                    alternatives
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include <assert.h>
#include <mfu.h>
#include <sys/xattr.h>
#include <libgen.h>

#include "mfu_internals.h"

#include <robinhood/backends/mfu.h>
#include <robinhood/backends/posix_extension.h>
#include <robinhood/mpi_rc.h>
#include <robinhood/statx.h>
#include <robinhood/utils.h>

static __thread struct rbh_id *current_parent_id = NULL;
static __thread bool seen_first_time = true;
static __thread char *current_parent = NULL;
static __thread struct rbh_sstack *sstack;
static __thread int current_children = 0;

static struct rbh_id ROOT_PARENT_ID = {
    .data = NULL,
    .size = 0,
};

__attribute__((destructor))
static void
free_sstack(void)
{
    if (sstack)
        rbh_sstack_destroy(sstack);
}

static struct rbh_fsentry *
mfu_iter_handle_end(struct mfu_iterator *iter)
{
    struct rbh_fsentry *fsentry;

    if (current_parent_id == NULL) {
        errno = ENODATA;
        /* the flist belongs to the backend, do not free it */
        iter->files = NULL;
        return NULL;
    }

    /* Generate a fsevent for the last directory we have explored to update
     * its children counter.
     */
    fsentry = build_fsentry_nb_children(current_parent_id, current_children,
                                        iter->posix.start_time, true, sstack);

    free(current_parent_id);
    rbh_sstack_clear(sstack);

    current_parent = NULL;
    current_parent_id = NULL;

    return fsentry;
}

static void
mfu_iter_setup_current_parent(struct mfu_iterator *iter, const char *path,
                              const char *parent, size_t parent_len)
{
    current_parent = RBH_SSTACK_PUSH(sstack, parent, parent_len);
    current_parent_id = mfu_build_parent_id(path, iter->posix.prefix_len,
                                            iter->is_mpifile);
}

static struct rbh_fsentry *
mfu_iter_handle_new_parent(struct mfu_iterator *iter, const char *path,
                           const char *parent, size_t parent_len)
{
    struct rbh_fsentry *fsentry = NULL;
    struct rbh_id *prev_parent_id;
    int prev_children;

    prev_parent_id = current_parent_id;
    prev_children = current_children;

    current_children = 0;
    rbh_sstack_clear(sstack);
    mfu_iter_setup_current_parent(iter, path, parent, parent_len);

    /* If we are dealing with the root, don't update the parent nb_children
     * because the parent doesn't really exist.
     */
    if (prev_parent_id && !rbh_id_equal(prev_parent_id, &ROOT_PARENT_ID))
        fsentry = build_fsentry_nb_children(prev_parent_id, prev_children,
                                            iter->posix.start_time, true,
                                            sstack);
    free(prev_parent_id);

    return fsentry;
}

static bool
mfu_iter_skip_or_fail(struct mfu_iterator *iter, bool skip_error,
                      const char *path)
{
    if (!skip_error) {
        /* the flist belongs to the backend, do not free it */
        iter->files = NULL;
        return false;
    }

    iter->posix.metadata->sync_md.skipped_entries++;
    fprintf(stderr, "Synchronization of '%s' skipped\n", path);
    iter->current++;
    current_children--;
    return true;
}

static struct rbh_fsentry *
mfu_iter_handle_new_directory(struct mfu_iterator *iter, const char *path)
{
    struct rbh_id *id;

    seen_first_time = false;
    id = mfu_build_id(path, iter->posix.prefix_len, iter->is_mpifile);
    if (id == NULL)
        return NULL;

    return build_fsentry_nb_children(id, 0, iter->posix.start_time,
                                     false, sstack);
}

static void *
mfu_iter_next(void *_iter)
{
    struct rbh_metadata_posix *posix_md = NULL;
    struct mfu_iterator *iter = _iter;
    struct rbh_fsentry *fsentry = NULL;
    struct file_info fi;
    mfu_filetype type;
    size_t parent_len;
    bool skip_error;
    size_t path_len;
    char *path_dup;
    char *parent;
    int rank;

    skip_error = iter->posix.skip_error;
    if (iter->posix.metadata)
        posix_md = iter->posix.metadata->plugin_md;

    if (sstack == NULL)
        sstack = rbh_sstack_new(1 << 16);

    while (true) {
        if (iter->current == iter->total)
            return mfu_iter_handle_end(iter);

        fi.path = mfu_flist_file_get_name(iter->files, iter->current);
        type = mfu_flist_file_get_type(iter->files, iter->current);
        path_len = strlen(fi.path) + 1;

        /**
         * If it's a directory, return an fsentry to setup its nb_children to 0
         * The 'seen_first_time' is just here to keep in memory that we already
         * have set the nb_children for this directory.
         */
        if (type == MFU_TYPE_DIR && seen_first_time) {
            fsentry = mfu_iter_handle_new_directory(iter, fi.path);
            if (fsentry == NULL) {
                fprintf(stderr,
                        "Failed to initialize the number of children of '%s'\n",
                        fi.path);
                if (!skip_error) {
                    /* the flist belongs to the backend, do not free it */
                    iter->files = NULL;
                    return NULL;
                }
                continue;
            }
            return fsentry;
        }

        path_dup = RBH_SSTACK_PUSH(sstack, fi.path, path_len);
        parent = dirname(path_dup);
        if (strcmp(fi.path, parent) == 0) {
            parent = "";
            parent_len = 1;
        } else {
            parent_len = strlen(parent) + 1;
        }

        /* Initial setup of current_parent path/ID */
        if (current_parent == NULL)
            mfu_iter_setup_current_parent(iter, fi.path, parent, parent_len);

        /* FIXME: Depending on the order in which entries are processed
         * (depth-first or breadth-first), a directory might not have the
         * correct nb_children value.
         *
         * If we see '/dir', '/dir/fileB', and '/fileA'; '/' will not have the
         * correct value, as MFU will think it is a completely new directory
         * when encountering '/fileA'.
         */

        /* If parent is different of current_parent, it means that we are iterating
         * entries of a new directory. We need to get the new parent path/ID and
         * generate an fsevent to update the children counter of the directory we are
         * exiting.
         */
        if (strcmp(current_parent, parent) == 0) {
            current_children++;
        } else {
            fsentry = mfu_iter_handle_new_parent(iter, fi.path, parent,
                                                 parent_len);
            if (fsentry)
                return fsentry;

            current_children++;
        }

        /* Modify the root's name and parent ID to match RobinHood's
         * conventions, only if we are not synchronizing a branch.
         */
        MPI_Comm_rank(MPI_COMM_WORLD, &rank);
        if (rank == 0 && iter->current == 0 && !iter->is_branch) {
            free(current_parent_id);
            current_parent_id = rbh_id_new(NULL, 0);
            fi.parent_id = current_parent_id;
            fi.name = "\0";
        } else {
            path_dup = RBH_SSTACK_PUSH(sstack, fi.path, path_len);
            fi.name = basename(path_dup);
            fi.parent_id = current_parent_id;
        }

        if (fi.parent_id == NULL) {
            fprintf(stderr, "Failed to get parent id of '%s'\n", fi.path);
            if (!mfu_iter_skip_or_fail(iter, skip_error, fi.path))
                return NULL;
            continue;
        }

        fsentry = iter->fsentry_new(&fi, &iter->posix);

        if (fsentry && fsentry->statx && posix_md) {
            if (S_ISREG(fsentry->statx->stx_mode))
                posix_md->file_count++;
            else if (S_ISDIR(fsentry->statx->stx_mode))
                posix_md->dir_count++;
            else if (S_ISLNK(fsentry->statx->stx_mode))
                posix_md->symlink_count++;
            else
                posix_md->other_count++;
        }

        if (fsentry == NULL && (errno == ENOENT || errno == ESTALE)) {
            /* The entry moved from under our feet */
            if (!mfu_iter_skip_or_fail(iter, skip_error, fi.path))
                return NULL;
            continue;
        }

        iter->current++;
        seen_first_time = true;

        if (iter->posix.metadata)
            iter->posix.metadata->sync_md.converted_entries++;

        return fsentry;
    }
}

/* MPI lifecycle callbacks for rbh_mpi_inc_ref()/rbh_mpi_dec_ref(): set MFU
 * up after MPI starts, and tear it down before MPI stops. The teardown is
 * the one registered by the first MPI user, so MFU is finalized even if
 * another plugin releases the last MPI reference.
 */
static void
mfu_mpi_init(void)
{
    int initialized;

    MPI_Initialized(&initialized);
    if (!initialized)
        MPI_Init(NULL, NULL);

    mfu_init();
}

static void
mfu_mpi_fini(void)
{
    int initialized;
    int finalized;

    /* Prevents finalizing twice MPI if we use two backends with MPI */
    MPI_Initialized(&initialized);
    MPI_Finalized(&finalized);

    if (initialized && !finalized) {
        mfu_finalize();
        MPI_Finalize();
    }
}

static void
mfu_iter_destroy(void *iterator)
{
    struct mfu_iterator *iter = iterator;

    if (iter->files)
        mfu_flist_free(&iter->files);

    free(iter);
    rbh_mpi_dec_ref();
}

static const struct rbh_mut_iterator_operations MFU_ITER_OPS = {
    .next    = mfu_iter_next,
    .destroy = mfu_iter_destroy,
};

static const struct rbh_mut_iterator MFU_ITER = {
    .ops = &MFU_ITER_OPS,
};

static struct rbh_mut_iterator *
mfu_iter_new(struct rbh_metadata *metadata, const char *root, const char *entry,
             int statx_sync_type, size_t prefix_len, mfu_flist flist,
             bool skip_error, short backend_id)
{
    struct mfu_iterator *mfu;
    int save_errno;
    char *path;
    int rank;
    int rc;

    rbh_mpi_inc_ref(mfu_mpi_init, mfu_mpi_fini);

    mfu = xmalloc(sizeof(*mfu));

    if (flist) {
        mfu->posix.prefix_len = prefix_len;
        mfu->files = flist;
        mfu->is_mpifile = true;
        /* Will be setup by caller in mpi-file backend */
        mfu->fsentry_new = NULL;
    } else {
        path = realpath(root, NULL);
        if (path == NULL)
            goto free_iter;

        rc = posix_iterator_setup(&mfu->posix, path, entry, statx_sync_type);
        if (rc == -1)
            goto free_iter;

        mfu->files = walk_path(mfu->posix.path);
        mfu->is_mpifile = false;
        mfu->fsentry_new = fsentry_from_fi;

        free(path);
        free(mfu->posix.path);
    }

    /* Setup the start time for all the processes */
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    if (rank == 0)
        mfu->posix.start_time = time(NULL);
    MPI_Bcast(&mfu->posix.start_time, 1, MPI_INT64_T, 0, MPI_COMM_WORLD);

    mfu->posix.metadata = metadata;
    if (metadata)
        mfu->posix.metadata->plugin_md =
            xcalloc(1, sizeof(struct rbh_metadata_posix));

    mfu->posix.iterator = MFU_ITER;
    mfu->posix.skip_error = skip_error;
    mfu->backend_id = backend_id;
    mfu->total = mfu_flist_size(mfu->files);
    mfu->current = 0;
    mfu->is_branch = (entry != NULL);

    return (struct rbh_mut_iterator *)mfu;

free_iter:
    save_errno = errno;
    free(mfu);
    errno = save_errno;

    return NULL;
}

struct rbh_mut_iterator *
rbh_posix_mfu_iter_new(struct rbh_metadata *metadata,
                       const char *root,
                       const char *entry,
                       int statx_sync_type,
                       __attribute__((unused)) bool one,
                       bool skip_error,
                       __attribute__((unused)) bool in_branch)
{
    return mfu_iter_new(metadata, root, entry, statx_sync_type, 0, NULL,
                        skip_error, RBH_BI_POSIX);
}

struct rbh_mut_iterator *
rbh_mpi_file_mfu_iter_new(struct rbh_metadata *metadata,
                          mfu_flist flist, size_t prefix_len)
{
    return mfu_iter_new(metadata, NULL, NULL, 0, prefix_len, flist,
                        false, RBH_BI_MPI_FILE);
}
