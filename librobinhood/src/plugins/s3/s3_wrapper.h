/* This file is part of RobinHood
 * Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
 *                    alternatives
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#ifndef S3_WRAPPER_H_
#define S3_WRAPPER_H_

/**
 * Since the AWS SDK API for s3 has been written in cpp, this wrapper has
 * been made to make it compatible with the rbh backend in c
 */

struct map_entry {
    const char *key;
    const char *value;
};

struct s3_object {
    char *key;
    size_t size;
    time_t mtime;
};

#ifdef __cplusplus
extern "C" {
#endif

    /**
     * Configure the aws client
     *
     * s3_init_api records the parameters used to reach the S3 server and to
     * generate a client with the given credentials. The AWS API and the
     * client itself are only created when a request is actually issued, so
     * that commands which never contact S3 do not initialize the SDK.
     *
     * @param address   the s3 server address (ex: 127.0.0.1:9000)
     * @param username  the s3 username
     * @param password  the s3 password
     * @param crt_path  the path to the crt file
     * @param region    the region code that corresponds to the AWS S3
     *                  service endpoint
     * @param fetch_user_metadata  whether to fetch the objects' user
     *                            metadata during the iteration
     * @param connect_timeout_ms  the timeout in milliseconds to connect to
     *                            the s3 server
     */
    void
    s3_init_api(const char *address, const char *username,
                const char *password, const char *crt_path, const char *region,
                bool fetch_user_metadata, long connect_timeout_ms);

    const char *
    s3_get_address();

    const char *
    s3_get_crt_path();

    const char *
    s3_get_password();

    const char *
    s3_get_user();

    const char *
    s3_get_region();

    /**
     * Shutdown the AWS API
     */
    void
    s3_destroy_api();

    /**
     * Gives an array of the names of the buckets, along with
     * the length of the array
     *
     * @param number_of_buckets     the number of buckets on the server
     * @param buckets_list          the list of the names of the buckets
     */
    void
    s3_get_bucket_list(size_t *number_of_buckets, char ***buckets_list);

    /**
     * Checks whether a bucket with the given name exists
     *
     * @param bucket_name          the name of the bucket
     */
    bool
    s3_check_bucket(const char *bucket_name);

    /**
     * Gives an array of the objects contained in a bucket, along with the
     * length of the array
     *
     * @param bucket_name          the name of the bucket from which the objects
     *                             are being retrieved
     * @param object_list_length   the number of objects in the specified bucket
     * @param list_objects         the list of the objects, with their name,
     *                             size and last modification time
     */
    void
    s3_get_object_list(const char *bucket_name, size_t *object_list_length,
                       struct s3_object **list_objects);

    /**
     * Delete an object.
     *
     * @param bucket_name    the name of the bucket from which to delete the
     *                       object
     * @param object_name    the name of the object to delete
     *
     * @return               0 if successfull, -1 otherwise
     */
    int
    s3_delete_object(const char *bucket_name, const char *object_name);

    /**
     * Free an array declared in c++ (used for bucket lists)
     *
     * @param list_length    the length of the array
     * @param list           the list to delete
     */
    void
    s3_delete_list(size_t list_length, char **list);

    /**
     * Free an object list declared in c++
     *
     * @param list_length    the length of the array
     * @param list           the list to delete
     */
    void
    s3_delete_object_list(size_t list_length, struct s3_object *list);

    /**
     * Fetch the user metadata of a given object and store it for the
     * s3_get_user_metadata_* functions.
     *
     * Does not make any request when the client was initialized with
     * fetch_user_metadata disabled.
     *
     * @param bucket_name   the name of the bucket
     * @param object_name   the name of the object
     *
     * @return              true if the metadata was retrieved or disabled,
     *                      false otherwise
     */
    bool
    s3_fetch_user_metadata(const char *bucket_name,
                           const char *object_name);

    /**
     * Return a single entry of the map containing the user metadata from
     * the metadata struct created previously
     *
     * @return  a map_entry struct containing the key and value, return NULL
     *          when there is no more entry to retrieve
     */
    struct map_entry*
    s3_get_user_metadata_entry();

    /**
     * Return the size of the user metadata map from the metadata
     * struct created previously
     *
     * @return  the number of entries in the user metadata map
     */
    size_t
    s3_get_custom_size();

#ifdef __cplusplus
}
#endif

#endif
