/* This file is part of RobinHood 4
 * Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
 *                    alternatives
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include <error.h>
#include <errno.h>
#include <libgen.h>
#include <string.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wordexp.h>
#include <jansson.h>

#include "robinhood/action.h"
#include "robinhood/filters/core.h"
#include "robinhood/plugins/common_ops.h"
#include "robinhood/utils.h"
#include "robinhood/serialization.h"

const char *
action2string(enum rbh_action_type type)
{
    switch (type) {
    case RBH_ACTION_UNSET:
        return "unset";
    case RBH_ACTION_UNKNOWN:
        return "unknown";
    case RBH_ACTION_DELETE:
        return "delete";
    case RBH_ACTION_LOG:
        return "log";
    default:
        return "invalid";
    }
}

/* Parse the whole parameter string with a throw-away parser: the value
 * parser used afterwards (parse_rbh_value_map()) aborts the process on
 * syntax errors (parser_error()), which is not an option for
 * user-provided action parameters.
 */
static bool
yaml_syntax_is_valid(const char *parameters)
{
    yaml_parser_t parser;
    yaml_event_t event;

    if (yaml_parser_initialize(&parser) == 0) {
        errno = ENOMEM;
        return false;
    }

    yaml_parser_set_input_string(&parser, (const unsigned char *)parameters,
                                 strlen(parameters));

    while (true) {
        if (yaml_parser_parse(&parser, &event) == 0) {
            yaml_parser_delete(&parser);
            errno = EINVAL;
            return false;
        }

        if (event.type == YAML_STREAM_END_EVENT) {
            yaml_event_delete(&event);
            break;
        }

        yaml_event_delete(&event);
    }

    yaml_parser_delete(&parser);

    return true;
}

bool
rbh_action_parameters2value_map(const char *parameters,
                                struct rbh_value_map *map)
{
    yaml_parser_t parser;
    yaml_event_t event;
    bool success;

    if (!parameters || !map) {
        errno = EINVAL;
        return false;
    }

    /* catch syntax errors here: parse_rbh_value_map() exits on them,
     * while user mistakes must be reported as EINVAL failures */
    if (!yaml_syntax_is_valid(parameters))
        return false;

    yaml_parser_initialize(&parser);
    yaml_parser_set_input_string(&parser, (const unsigned char *)parameters,
                                 strlen(parameters));

    /* Skip STREAM_START and DOCUMENT_START events */
    for (int i = 0; i < 2; i++) {
        if (!yaml_parser_parse(&parser, &event)) {
            yaml_parser_delete(&parser);
            errno = EINVAL;
            return false;
        }
        yaml_event_delete(&event);
    }

    /* Parse the map directly */
    errno = 0;
    success = parse_rbh_value_map(&parser, map, true);
    yaml_parser_delete(&parser);
    /* the caller reports this failure through errno: clear it above so
     * a stale value cannot leak into the diagnostic, and default to
     * EINVAL on failure paths that do not set it themselves */
    if (!success && errno == 0)
        errno = EINVAL;
    return success;
}

static size_t
count_substitutions(const char *arg)
{
    const char *cursor = arg;
    size_t count = 0;

    while ((cursor = strstr(cursor, "{}"))) {
        count++;
        cursor += 2;
    }

    return count;
}

static ssize_t
substituted_size(const char *arg, const char *substitution)
{
    size_t count;

    count = count_substitutions(arg);
    if (count == 0)
        return -1;

    return strlen(arg) + count * (strlen(substitution) - 2) + 1;
}

static char *
append_range(char *buffer, const char *start, const char *end)
{
    size_t len = end - start;

    memcpy(buffer, start, len);

    return buffer + len;
}

static char *
substitute_path(const char *arg, const char *path, char *buffer)
{
    size_t path_len = strlen(path);
    const char *prev_cursor = arg;
    const char *cursor = arg;
    char *buf_iter;

    buffer[0] = '\0';
    buf_iter = buffer;

    while ((cursor = strstr(cursor, "{}"))) {
        buf_iter = append_range(buf_iter, prev_cursor, cursor);
        buf_iter = append_range(buf_iter, path, path + path_len);

        cursor += 2;
        prev_cursor = cursor;
    }

    strcpy(buf_iter, prev_cursor);

    return buffer;
}

static const char *
rbh_action_resolve_arg(const char *arg, const char *path)
{
    ssize_t size;
    char *buffer;

    size = substituted_size(arg, path);
    if (size == -1)
        /* no "{}" found, return the original argument unchanged */
        return arg;

    buffer = xmalloc((size_t)size);
    substitute_path(arg, path, buffer);

    return buffer;
}

static int
wait_child(pid_t child)
{
    int status;
    int rc;

    rc = waitpid(child, &status, 0);
    if (rc == -1) {
        perror("waitpid");
        return -1;
    }

    if (WIFEXITED(status))
        return WEXITSTATUS(status);

    return -1;
}

int
rbh_action_exec_argv(const char **argv, const char *path)
{
    size_t argc = 0;
    const char **resolved;
    pid_t child;
    int rc;

    /* Count arguments */
    while (argv[argc])
        argc++;

    /* Resolve "{}" placeholders in each token */
    resolved = xcalloc(argc + 1, sizeof(*resolved));
    for (size_t i = 0; i < argc; i++)
        resolved[i] = rbh_action_resolve_arg(argv[i], path);
    resolved[argc] = NULL;

    child = fork();

    switch (child) {
    case -1:
        perror("fork");
        rc = -1;
        break;
    case 0:
        /* Child process */
        execvp(resolved[0], (char *const *)resolved);
        error(EXIT_FAILURE, errno, "failed to execute '%s'", resolved[0]);
        __builtin_unreachable();
    default:
        /* Parent process */
        rc = wait_child(child);
        break;
    }

    /* Free only the resolved arguments that were allocated */
    for (size_t i = 0; i < argc; i++) {
        if (resolved[i] != argv[i])
            free((char *)resolved[i]);
    }
    free(resolved);

    return rc;
}

int
rbh_action_exec_command(const char *cmd_str, const char *path)
{
    wordexp_t we;
    int rc;

    rc = wordexp(cmd_str, &we, WRDE_NOCMD | WRDE_SHOWERR);
    if (rc != 0) {
        fprintf(stderr, "CmdAction | failed to parse command: '%s'\n",
                cmd_str);
        errno = EINVAL;
        return -1;
    }

    rc = rbh_action_exec_argv((const char **)we.we_wordv, path);

    wordfree(&we);

    return rc;
}

static void
rbh_action_print_escape(char *output, size_t *output_length,
                        const char *format_string, size_t *index)
{
    /* For now, consider the escape to be a single character */
    switch (format_string[*index + 1]) {
    case 'b':
        *output = '\b';
        break;
    case 'f':
        *output = '\f';
        break;
    case 'n':
        *output = '\n';
        break;
    case 'r':
        *output = '\r';
        break;
    case 't':
        *output = '\t';
        break;
    case 'v':
        *output = '\v';
        break;
    case '0':
        *output = '\0';
        break;
    case '\\':
        *output = '\\';
        break;
    default:
        error(EXIT_FAILURE, ENOTSUP, "format escape not supported");
    }

    (*output_length)++;
    (*index)++;
}

static void
rbh_action_print_regular_char(char *output, size_t *output_length,
                              int max_length, const char *format_string,
                              size_t *index)
{
    int sublength = 0;

    while (format_string[*index + sublength] != '%' &&
           format_string[*index + sublength] != '\\' &&
           format_string[*index + sublength] != '\0' &&
           sublength < max_length) {
        output[sublength] = format_string[*index + sublength];
        sublength++;
    }

    /* Do not put the index at the character that stopped the loop itself, or
     * it will get skipped.
     */
    *index += sublength - 1;
    *output_length += sublength;
}

static int
write_base64_ID(const struct rbh_fsentry *fsentry, char *output, int max_length)
{
    char buffer[1024]; // More than enough to hold the converted ID

    if (base64_encode(buffer, fsentry->id.data, fsentry->id.size) == 0)
        return -1;

    return snprintf(output, max_length, "%s", buffer);
}

static int
depth_from_path(const char *path)
{
    int count = 0;

    if (path[0] == '/' && path[1] == 0)
        return 0;

    for (int i = 0; path[i]; i++)
        if (path[i] == '/')
            count++;

    return count;
}

static const char *
remove_start_point(const char *path, const char *backend)
{
    size_t branch_len;
    char *branch;

    /* Display the filesystem root as "." (as fsentry_relative_path() does),
     * not as an empty string.
     */
    if (*path == '/' && *(path + 1) == 0)
        return ".";

    // Get the branch point which is after the #
    branch = strchr(backend, '#');

    // If there is no branch, return the path without the '/'
    if (branch == NULL)
        return &path[1];

    // There is a branch for the find
    branch++;
    branch_len = strlen(branch);

    /* If the path after the branch is empty, it corresponds to the branch point
     * so we return "." like the filesystem root.
     */
    if (path[branch_len + 1] == 0)
        return ".";

    // Otherwise return the path after the branch and the '/'
    return &path[branch_len + 2];
}

static enum known_directive
fill_basic_entry_info(const struct rbh_fsentry *fsentry,
                      const char *format_string, size_t *index,
                      char *output, size_t *output_length, size_t max_length,
                      const char *backend)
{
    enum known_directive rc = RBH_DIRECTIVE_KNOWN;
    int tmp_length = 0;
    char *path;

    switch (format_string[*index + 1]) {
    case 'd':
        tmp_length = snprintf(
            output, max_length, "%d",
            depth_from_path(rbh_fsentry_find_ns_xattr(fsentry, "path")->string)
        );
        break;
    case 'f':
        tmp_length = snprintf(output, max_length, "%s", fsentry->name);
        break;
    case 'h':
        path = xstrdup(rbh_fsentry_find_ns_xattr(fsentry, "path")->string);
        tmp_length = snprintf(output, max_length, "%s", dirname(path));
        free(path);
        break;
    case 'H':
        tmp_length = snprintf(output, max_length, "%s", backend);
        break;
    case 'I':
        tmp_length = write_base64_ID(fsentry, output, max_length);
        break;
    case 'p':
        tmp_length = snprintf(output, max_length, "%s",
                              rbh_fsentry_find_ns_xattr(fsentry,
                                                        "path")->string);
        break;
    case 'P':
        tmp_length = snprintf(
            output, max_length, "%s",
            remove_start_point(rbh_fsentry_find_ns_xattr(fsentry,
                                                         "path")->string,
                               backend)
        );
        break;
    case '%':
        tmp_length = snprintf(output, max_length, "%%");
        break;
    default:
        rc = RBH_DIRECTIVE_UNKNOWN;
    }

    if (tmp_length < 0)
        return RBH_DIRECTIVE_ERROR;

    if (rc == RBH_DIRECTIVE_KNOWN) {
        *output_length += tmp_length;
        (*index)++;
    }

    return rc;
}

int
rbh_action_format_fsentry(const char *format_string,
                          const struct filters_context *f_ctx,
                          const struct rbh_fsentry *fsentry,
                          const char *backend,
                          char *output,
                          size_t output_size)
{
    const char *backend_name = backend ? backend : "";
    size_t output_length = 0;
    int max_length;
    size_t length;

    if (!format_string || !f_ctx || !fsentry || !output || output_size == 0) {
        errno = EINVAL;
        return -1;
    }

    output[0] = '\0';
    length = strlen(format_string);
    max_length = (int)output_size;

    for (size_t i = 0; i < length; i++) {
        enum known_directive rc;

        if (i + 1 >= length) {
            output[output_length] = format_string[i];
            goto finish;
        }

        switch (format_string[i]) {
        case '%':
            rc = fill_basic_entry_info(fsentry, format_string, &i,
                                       output + output_length,
                                       &output_length, max_length,
                                       backend_name);
            if (rc == RBH_DIRECTIVE_KNOWN)
                break;
            else if (rc == RBH_DIRECTIVE_ERROR)
                error(EXIT_FAILURE, EINVAL,
                      "Failed to print info corresponding to directive '%c' for entry '%s'",
                      format_string[i], fsentry->name);

            for (size_t j = 0; j < f_ctx->info_pe_count; ++j) {
                rc = rbh_pe_common_ops_fill_entry_info(
                    get_common_operations(&f_ctx->info_pe[j]),
                    fsentry,
                    format_string,
                    &i,
                    output + output_length,
                    &output_length,
                    max_length,
                    backend
                );

                if (rc == RBH_DIRECTIVE_KNOWN)
                    break;
                else if (rc == RBH_DIRECTIVE_ERROR)
                    error(EXIT_FAILURE, EINVAL,
                          "Failed to print info corresponding to directive '%c' for entry '%s'",
                          format_string[i], fsentry->name);
            }

            /**
             * The projection step should have found unknown directives, so here
             * there should always be a plugin or extension that can read the
             * directives.
             */
            assert(rc == RBH_DIRECTIVE_KNOWN);
            break;
        case '\\':
            rbh_action_print_escape(output + output_length, &output_length,
                                    format_string,  &i);
            break;
        default:
            rbh_action_print_regular_char(output + output_length,
                                          &output_length, max_length,
                                          format_string, &i);
            break;
        }

finish:
        max_length = output_size - output_length;
    }

    output[output_length] = '\0';

    return (int)output_length;
}
