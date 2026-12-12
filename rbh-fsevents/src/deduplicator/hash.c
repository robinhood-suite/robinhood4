/* This file is part of RobinHood
 * Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
 *                    alternatives
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "hash.h"
#include "lu_fid.h"

size_t
hash_id(const struct rbh_id *id)
{
    return rbh_id_hash(id);
}

// Taken from robinhood v3's implementation
// Murmur3 uint64 finalizer from:
// https://github.com/aappleby/smhasher/blob/master/src/MurmurHash3.cpp
static inline size_t
hash64(size_t k)
{
    k ^= k >> 33;
    k *= 0xff51afd7ed558ccdLLU;
    k ^= k >> 33;
    k *= 0xc4ceb9fe1a85ec53LLU;
    k ^= k >> 33;
    return k;
}

size_t
hash_lu_id(const struct rbh_id *id)
{
    const struct lu_fid *fid = rbh_lu_fid_from_id(id);

    return hash64(fid->f_seq ^ fid->f_oid);
}

size_t
hash_lu_id2index(const struct rbh_id *id, size_t size)
{
    return hash_lu_id(id) % size;
}

size_t
hash_id2index(const struct rbh_id *id, size_t size)
{
    return hash_id(id) % size;
}
