/* This file is part of RobinHood
 * Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
 *                    alternatives
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "robinhood/mpi_rc.h"

#include <pthread.h>

static pthread_mutex_t mpi_lock = PTHREAD_MUTEX_INITIALIZER;
static int mpi_rc;
static void (*mpi_fini_cb)(void);

void
rbh_mpi_inc_ref(void (*init)(void), void (*fini)(void))
{
    pthread_mutex_lock(&mpi_lock);
    mpi_rc++;
    if (mpi_rc == 1) {
        mpi_fini_cb = fini;
        init();
    }

    pthread_mutex_unlock(&mpi_lock);
}

void
rbh_mpi_dec_ref(void)
{
    pthread_mutex_lock(&mpi_lock);
    mpi_rc--;
    if (mpi_rc == 0)
        mpi_fini_cb();

    pthread_mutex_unlock(&mpi_lock);
}
