/* This file is part of RobinHood
 * Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
 *                    alternatives
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include <aws/core/Aws.h>
#include <aws/core/auth/AWSCredentialsProvider.h>
#include <aws/core/client/DefaultRetryStrategy.h>
#include <aws/s3/model/DeleteObjectRequest.h>
#include <aws/s3/model/GetObjectRequest.h>
#include <aws/s3/model/HeadBucketRequest.h>
#include <aws/s3/model/HeadObjectRequest.h>
#include <aws/s3/model/HeadObjectResult.h>
#include <aws/s3/model/ListObjectsV2Request.h>
#include <aws/s3/model/Object.h>
#include <aws/s3/S3Client.h>

#include <iostream>
#include <fstream>
#include <memory>
#include <string>
#include <chrono>
#include <ctime>

#include "s3_wrapper.h"

#define SIGNING_POLICY Aws::Client::AWSAuthV4Signer::PayloadSigningPolicy
#define S3CLIENT Aws::S3::S3Client

struct metadata {
    Aws::Map<Aws::String, Aws::String> user_meta;
    Aws::Map<Aws::String, Aws::String>::const_iterator user_meta_it;
    size_t user_meta_size;
};

bool s3_user_metadata_enabled = true;
bool s3_api_initialized = false;

struct option_string {
    bool set;
    std::string value;
};

struct conn_param {
    struct option_string address;
    struct option_string crt_path;
    struct option_string password;
    struct option_string user;
    struct option_string region;
    long connect_timeout_ms;
};

std::unique_ptr<conn_param> s3_conn_param_ptr = nullptr;
std::unique_ptr<metadata> s3_metadata_ptr = nullptr;
std::unique_ptr<S3CLIENT> s3_client_ptr = nullptr;
std::unique_ptr<map_entry> entry_ptr = nullptr;
std::shared_ptr<Aws::SDKOptions> options_ptr =
    std::make_shared<Aws::SDKOptions>();

static void
s3_set_conn_param(struct option_string *param, const char *value)
{
    param->set = value != nullptr;
    if (value != nullptr)
        param->value = value;
}

static bool
s3_ensure_client()
{
    const struct conn_param *params = s3_conn_param_ptr.get();
    const char *password;
    const char *user;

    if (s3_client_ptr != nullptr)
        return true;

    if (params == nullptr)
        return false;

    if (!s3_api_initialized) {
        Aws::InitAPI(*options_ptr);
        s3_api_initialized = true;
    }

    Aws::S3::S3ClientConfiguration config;

    if (params->address.set)
        config.endpointOverride = params->address.value.c_str();

    if (params->region.set)
        config.region = params->region.value.c_str();

    if (!params->crt_path.set) {
        config.scheme = Aws::Http::Scheme::HTTP;
    } else {
        config.scheme = Aws::Http::Scheme::HTTPS;
        config.caFile = params->crt_path.value.c_str();
        config.verifySSL = true;
    }
    config.connectTimeoutMs = params->connect_timeout_ms;
    config.retryStrategy = Aws::MakeShared<Aws::Client::DefaultRetryStrategy>(
                           "LimitedRetry", 1);

    user = params->user.set ? params->user.value.c_str() : "";
    password = params->password.set ? params->password.value.c_str() : "";
    Aws::Auth::AWSCredentials credentials(user, password);
    s3_client_ptr = std::unique_ptr<S3CLIENT>(new S3CLIENT(credentials,
                                              config, SIGNING_POLICY::Never,
                                              false));
    return true;
}

/*----------------------------------------------------------------------------*
 |                                      API                                   |
 *----------------------------------------------------------------------------*/

void
s3_init_api(const char *address, const char *username, const char *password,
            const char *crt_path, const char *region, bool fetch_user_metadata,
            long connect_timeout_ms)
{
    /**
     * Creating the AWS SDK client is expensive and many commands on a
     * database synced from S3 never issue a request, so only record the
     * connection parameters here; the client itself is created on the first
     * request by s3_ensure_client().
     */
    s3_client_ptr.reset();

    s3_conn_param_ptr = std::unique_ptr<conn_param>(new conn_param());
    s3_set_conn_param(&s3_conn_param_ptr->address, address);
    s3_set_conn_param(&s3_conn_param_ptr->crt_path, crt_path);
    s3_set_conn_param(&s3_conn_param_ptr->password, password);
    s3_set_conn_param(&s3_conn_param_ptr->user, username);
    s3_set_conn_param(&s3_conn_param_ptr->region, region);
    s3_conn_param_ptr->connect_timeout_ms = connect_timeout_ms;

    s3_metadata_ptr = std::unique_ptr<metadata>(new metadata());
    s3_user_metadata_enabled = fetch_user_metadata;
}

const char *
s3_get_address()
{
    if (s3_conn_param_ptr == nullptr || !s3_conn_param_ptr->address.set)
        return nullptr;
    return s3_conn_param_ptr->address.value.c_str();
}

const char *
s3_get_crt_path()
{
    if (s3_conn_param_ptr == nullptr || !s3_conn_param_ptr->crt_path.set)
        return nullptr;
    return s3_conn_param_ptr->crt_path.value.c_str();
}

const char *
s3_get_password()
{
    if (s3_conn_param_ptr == nullptr || !s3_conn_param_ptr->password.set)
        return nullptr;
    return s3_conn_param_ptr->password.value.c_str();
}

const char *
s3_get_user()
{
    if (s3_conn_param_ptr == nullptr || !s3_conn_param_ptr->user.set)
        return nullptr;
    return s3_conn_param_ptr->user.value.c_str();
}

const char *
s3_get_region()
{
    if (s3_conn_param_ptr == nullptr || !s3_conn_param_ptr->region.set)
        return nullptr;
    return s3_conn_param_ptr->region.value.c_str();
}

void
s3_destroy_api()
{
    /**
     * The globals above are static objects: their destructors run on their
     * own at exit, and this function can be called from the attribute
     * destructors of the rbh commands after that has already happened.
     * Resetting them from here would be a use-after-free.
     */

    /**
     * The attribute destructor in rbh-sync causes this function to segfault
     * Temporarily commented out until a solution is found.
     */
    //Aws::ShutdownAPI(*options_ptr);
}

/*----------------------------------------------------------------------------*
 |                                   Buckets                                  |
 *----------------------------------------------------------------------------*/

void
s3_get_bucket_list(size_t *number_of_buckets, char ***buckets_list)
{
    Aws::Vector<Aws::S3::Model::Bucket> bucket_list;
    char **bucket_name_list;
    size_t num_bucket;

    if (!s3_ensure_client()) {
        *number_of_buckets = -1;
        *buckets_list = NULL;
        return;
    }

    auto outcome = s3_client_ptr->ListBuckets();
    if (outcome.IsSuccess()) {
        bucket_list = outcome.GetResult().GetBuckets();
        num_bucket = bucket_list.size();
        bucket_name_list = new char*[num_bucket];

        for (size_t i = 0; i < num_bucket; ++i) {
            auto bucket_name = bucket_list[i].GetName();

            bucket_name_list[i] = new char[bucket_name.length() + 1];
            std::strcpy(bucket_name_list[i], bucket_name.c_str());
        }
        *number_of_buckets = num_bucket;
        *buckets_list = bucket_name_list;
    } else {
        std::cerr << "Failed to retrieve bucket list: "
                     << outcome.GetError().GetMessage() << std::endl;
        *number_of_buckets = -1;
        *buckets_list = NULL;
    }
}

bool s3_check_bucket(const char *bucket_name) {
    Aws::S3::Model::HeadBucketRequest request;
    request.WithBucket(bucket_name);

    if (!s3_ensure_client())
        return false;

    auto outcome = s3_client_ptr->HeadBucket(request);
    return outcome.IsSuccess();
}

/*----------------------------------------------------------------------------*
 |                                   Objects                                  |
 *----------------------------------------------------------------------------*/

void
s3_get_object_list(const char *bucket_name, size_t *object_list_length,
                   struct s3_object **list_objects)
{
    Aws::S3::Model::ListObjectsV2Request request;
    Aws::Vector<s3_object> objects_vector;
    Aws::String continuationToken;
    s3_object *results;

    if (!s3_ensure_client()) {
        *object_list_length = 0;
        *list_objects = NULL;
        return;
    }

    request.WithBucket(bucket_name);

    do {
        if (!continuationToken.empty())
            request.SetContinuationToken(continuationToken);

        auto outcome = s3_client_ptr->ListObjectsV2(request);

        if (outcome.IsSuccess()) {
            for (const auto& object : outcome.GetResult().GetContents()) {
                s3_object entry;

                entry.key = new char[object.GetKey().length() + 1];
                std::strcpy(entry.key, object.GetKey().c_str());
                entry.size = object.GetSize();
                entry.mtime = std::chrono::duration_cast<
                    std::chrono::seconds>(std::chrono::milliseconds(
                        object.GetLastModified().Millis())).count();

                objects_vector.push_back(entry);
            }

            continuationToken = outcome.GetResult().GetNextContinuationToken();
        }

    } while (!continuationToken.empty());

    *object_list_length = objects_vector.size();

    if (*object_list_length == 0) {
        *list_objects = NULL;
        return;
    }

    results = new s3_object[*object_list_length];
    for (size_t i = 0; i < *object_list_length; i++)
        results[i] = objects_vector[i];
    *list_objects = results;
}

int
s3_delete_object(const char *bucket_name, const char *object_name)
{
    Aws::S3::Model::DeleteObjectRequest request;

    if (!s3_ensure_client())
        return -1;

    request.WithKey(object_name).WithBucket(bucket_name);

    auto outcome = s3_client_ptr->DeleteObject(request);
    if (!outcome.IsSuccess()) {
        auto err = outcome.GetError();
        std::cerr << "Error: deleteObject: " <<
            err.GetExceptionName() << ": " << err.GetMessage() << std::endl;
    }

    return outcome.IsSuccess() ? 0 : -1;
}

/*----------------------------------------------------------------------------*
 |                                   Metadata                                 |
 *----------------------------------------------------------------------------*/

bool
s3_fetch_user_metadata(const char *bucket_name,
                       const char *object_name)
{
    if (!s3_user_metadata_enabled) {
        s3_metadata_ptr->user_meta.clear();
        s3_metadata_ptr->user_meta_it = s3_metadata_ptr->user_meta.begin();
        s3_metadata_ptr->user_meta_size = 0;
        return true;
    }

    if (!s3_ensure_client())
        return false;

    Aws::S3::Model::HeadObjectRequest request;
    request.SetBucket(bucket_name);
    request.SetKey(object_name);

    auto outcome = s3_client_ptr->HeadObject(request);
    if (outcome.IsSuccess()) {
        s3_metadata_ptr->user_meta =
            outcome.GetResultWithOwnership().GetMetadata();
        s3_metadata_ptr->user_meta_it = s3_metadata_ptr->user_meta.begin();
        s3_metadata_ptr->user_meta_size = s3_metadata_ptr->user_meta.size();
    }

    return outcome.IsSuccess();
}

size_t
s3_get_custom_size()
{
    return s3_metadata_ptr->user_meta_size;
}

struct map_entry*
s3_get_user_metadata_entry()
{
    if (s3_metadata_ptr->user_meta_it == s3_metadata_ptr->user_meta.end())
        return NULL;

    entry_ptr = std::unique_ptr<map_entry>(new struct map_entry);
    entry_ptr->key = s3_metadata_ptr->user_meta_it->first.c_str();
    entry_ptr->value = s3_metadata_ptr->user_meta_it->second.c_str();

    ++s3_metadata_ptr->user_meta_it;
    return entry_ptr.get();
}

/*----------------------------------------------------------------------------*
 |                              Memory Management                             |
 *----------------------------------------------------------------------------*/

void
s3_delete_list(size_t list_length, char **list)
{
    if (list != NULL) {
        for (size_t i = 0; i < list_length; i++) {
            if (list[i] != NULL)
                delete[] list[i];
        }
        delete[] list;
    }
}

void
s3_delete_object_list(size_t list_length, struct s3_object *list)
{
    if (list != NULL) {
        for (size_t i = 0; i < list_length; i++) {
            if (list[i].key != NULL)
                delete[] list[i].key;
        }
        delete[] list;
    }
}
