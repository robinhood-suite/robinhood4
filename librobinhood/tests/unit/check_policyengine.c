/* This file is part of the RobinHood Library
 * Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
 *                    alternatives
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include "check-compat.h"
#include "check_macros.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "robinhood/backend.h"
#include "robinhood/utils.h"
#include "robinhood/policyengine/core.h"
#include "robinhood/policyengine/actions.h"

/*
 * Test: rbh_collect_fsentries_test
 * Scenario: The filter is NULL (matches all). Verifies that an iterator is
 * returned and that next() yields NULL when the backend is empty.
 */
START_TEST(rbh_collect_fsentries_test)
{
    const char *uri = "rbh:mongo:test";
    struct rbh_backend *backend;
    struct rbh_mut_iterator *it;
    void *elem;

    backend = rbh_backend_from_uri(uri, true);
    ck_assert_ptr_nonnull(backend);

    errno = 0;
    it = rbh_collect_fsentries(backend, NULL, NULL);
    ck_assert_ptr_nonnull(it);

    errno = 0;
    elem = rbh_mut_iter_next(it);
    ck_assert_ptr_null(elem);
    ck_assert_int_eq(errno, ENODATA);

    rbh_mut_iter_destroy(it);
    rbh_backend_destroy(backend);
}
END_TEST

/*
 * Test: rbh_pe_execute_empty_iter_test
 * Scenario: Verifies that rbh_pe_execute returns 0 when called with an empty
 * iterator (mirror iterator is empty).
 */
START_TEST(rbh_pe_execute_empty_iter_test)
{
    const char *mirror_uri = "rbh:mongo:test";
    const char *fs_uri = "rbh:posix:/tmp";
    struct rbh_mut_iterator *mirror_iter;
    struct rbh_backend *mirror_backend;
    struct rbh_policy policy;
    int result;

    /* Create a simple policy */
    policy = (struct rbh_policy) {
        .name = "test_policy",
        .filter = NULL,
        .action = "test_action",
        .parameters.generic = NULL,
        .rules = NULL,
        .rule_count = 0,
    };

    mirror_backend = rbh_backend_from_uri(mirror_uri, true);
    ck_assert_ptr_nonnull(mirror_backend);

    mirror_iter = rbh_collect_fsentries(mirror_backend, NULL, NULL);
    ck_assert_ptr_nonnull(mirror_iter);

    result = rbh_pe_execute(mirror_iter, mirror_backend, fs_uri, &policy);
    ck_assert_int_eq(result, 0);
}
END_TEST

/*
 * Test: rbh_pe_select_action_bad_params_test
 * Scenario: the default action is a generic (cmd:) action whose parameter
 * string is not parsable (a sequence instead of a mapping). The engine
 * must not exit, and the selected action must be marked unsupported
 * instead of running stripped of its parameters.
 */
START_TEST(rbh_pe_select_action_bad_params_test)
{
    struct rbh_policy policy = {
        .name = "bad_params_policy",
        .filter = NULL,
        .action = "cmd:do_something {}",
        .parameters.generic = "[1, 2]", /* not a mapping */
        .rules = NULL,
        .rule_count = 0,
    };
    struct rbh_action_cache cache;
    struct rbh_action action;

    /* poison the cache: rbh_pe_actions_init() must initialize every
     * field, even when the policy has no rule, so that the cache is
     * immediately destroyable */
    memset(&cache, 0xAA, sizeof(cache));
    rbh_pe_actions_init(&policy, &cache);

    ck_assert_ptr_null(cache.rule_actions);

    action = rbh_pe_select_action(&policy, &cache, false, 0);
    ck_assert_int_eq(action.type, RBH_ACTION_UNKNOWN);

    /* the cached result is stable: no re-parse, same verdict */
    action = rbh_pe_select_action(&policy, &cache, false, 0);
    ck_assert_int_eq(action.type, RBH_ACTION_UNKNOWN);

    rbh_pe_actions_destroy(&cache);
}
END_TEST

/*
 * Test: rbh_action_params_errno_test
 * Scenario: rbh_action_parameters2value_map() reports every failure
 * through errno = EINVAL, even when errno holds a stale non-zero value
 * on entry: the policy engine diagnoses failures with
 * rbh_strerror(errno) and must not report an unrelated error.
 */
START_TEST(rbh_action_params_errno_test)
{
    struct rbh_value_map map;

    errno = ENOENT; /* stale value: it must not leak into the report */
    ck_assert_int_eq(rbh_action_parameters2value_map(NULL, &map), false);
    ck_assert_int_eq(errno, EINVAL);

    errno = ENOENT;
    ck_assert_int_eq(rbh_action_parameters2value_map("lvl: 3", NULL), false);
    ck_assert_int_eq(errno, EINVAL);

    /* a sequence is not a parameter mapping */
    errno = ENOENT;
    ck_assert_int_eq(rbh_action_parameters2value_map("[1, 2]", &map), false);
    ck_assert_int_eq(errno, EINVAL);

    /* a syntax error must be reported, not abort the process */
    errno = ENOENT;
    ck_assert_int_eq(rbh_action_parameters2value_map("lvl: [1", &map), false);
    ck_assert_int_eq(errno, EINVAL);
}
END_TEST

/* Return true if the file at path contains needle (searched line by
 * line, so needle must not span lines).
 */
static bool
file_contains(const char *path, const char *needle)
{
    char line[1024];
    FILE *file;

    file = fopen(path, "r");
    if (file == NULL)
        return false;

    while (fgets(line, sizeof(line), file)) {
        if (strstr(line, needle)) {
            fclose(file);
            return true;
        }
    }

    fclose(file);
    return false;
}

/*
 * Test: rbh_pe_execute_bad_params_test
 * Scenario: runs a policy whose generic action parameters cannot be
 * parsed, on a real entry. The engine must not exit, must report the
 * action as unsupported and keep going: rbh_pe_execute() returns 0, a
 * diagnostic names the faulty parameters, and the action never ran
 * (the marker file does not exist).
 */
START_TEST(rbh_pe_execute_bad_params_test)
{
    char tmpdir[] = "/tmp/rbh_pe_bad_params_XXXXXX";
    struct rbh_mut_iterator *mirror_iter;
    struct rbh_backend *mirror_backend;
    char marker_path[PATH_MAX];
    char stderr_path[PATH_MAX];
    char entry_path[PATH_MAX];
    char action_str[PATH_MAX];
    struct rbh_policy policy;
    char fs_uri[PATH_MAX];
    int saved_stderr;
    FILE *file;
    int rc;

    ck_assert_ptr_nonnull(mkdtemp(tmpdir));

    rc = snprintf(entry_path, sizeof(entry_path), "%s/entry.txt", tmpdir);
    ck_assert_int_gt(rc, 0);
    file = fopen(entry_path, "w");
    ck_assert_ptr_nonnull(file);
    fclose(file);

    rc = snprintf(marker_path, sizeof(marker_path), "%s/marker", tmpdir);
    ck_assert_int_gt(rc, 0);
    rc = snprintf(action_str, sizeof(action_str), "cmd:touch %s",
                  marker_path);
    ck_assert_int_gt(rc, 0);
    rc = snprintf(fs_uri, sizeof(fs_uri), "rbh:posix:%s", tmpdir);
    ck_assert_int_gt(rc, 0);
    rc = snprintf(stderr_path, sizeof(stderr_path), "%s/stderr", tmpdir);
    ck_assert_int_gt(rc, 0);

    policy = (struct rbh_policy) {
        .name = "bad_params_policy",
        .filter = NULL,
        .action = action_str,
        .parameters.generic = "[1, 2]", /* not a mapping */
        .rules = NULL,
        .rule_count = 0,
    };

    mirror_backend = rbh_backend_from_uri(fs_uri, true);
    ck_assert_ptr_nonnull(mirror_backend);

    mirror_iter = rbh_collect_fsentries(mirror_backend, NULL, NULL);
    ck_assert_ptr_nonnull(mirror_iter);

    /* capture stderr: the diagnostic proves the entry was actually
     * fetched and the action actually selected, so the test cannot
     * pass vacuously if the engine skips the entry (e.g. it could not
     * get fresh metadata) */
    fflush(stderr);
    saved_stderr = dup(STDERR_FILENO);
    ck_assert_int_ge(saved_stderr, 0);
    ck_assert_ptr_nonnull(freopen(stderr_path, "w", stderr));

    /* must not exit on the unparsable parameters */
    rc = rbh_pe_execute(mirror_iter, mirror_backend, fs_uri, &policy);

    fflush(stderr);
    dup2(saved_stderr, STDERR_FILENO);
    close(saved_stderr);

    ck_assert_int_eq(rc, 0);

    /* the engine must have selected the action and refused it */
    ck_assert_msg(file_contains(stderr_path,
                                "failed to parse action parameters"),
                  "the engine did not reach the action: the entry was "
                  "not fetched or the action was never selected");

    /* the action must not have run stripped of its parameters */
    ck_assert_int_eq(access(marker_path, F_OK), -1);

    unlink(marker_path); /* defensive: keep /tmp clean on regression */
    unlink(entry_path);
    unlink(stderr_path);
    rmdir(tmpdir);
}
END_TEST

static Suite *
unit_suite(void)
{
    Suite *suite = suite_create("policyengine");
    TCase *tc;

    tc = tcase_create("collect_fsentries");
    tcase_add_test(tc, rbh_collect_fsentries_test);
    suite_add_tcase(suite, tc);

    tc = tcase_create("select_action");
    tcase_add_test(tc, rbh_pe_select_action_bad_params_test);
    suite_add_tcase(suite, tc);

    tc = tcase_create("action_params");
    tcase_add_test(tc, rbh_action_params_errno_test);
    suite_add_tcase(suite, tc);

    tc = tcase_create("pe_execute");
    tcase_add_test(tc, rbh_pe_execute_empty_iter_test);
    tcase_add_test(tc, rbh_pe_execute_bad_params_test);
    suite_add_tcase(suite, tc);

    return suite;
}

int
main(void)
{
    int number_failed;
    Suite *suite = unit_suite();
    SRunner *runner = srunner_create(suite);

    srunner_run_all(runner, CK_NORMAL);
    number_failed = srunner_ntests_failed(runner);
    srunner_free(runner);
    return (number_failed == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}
