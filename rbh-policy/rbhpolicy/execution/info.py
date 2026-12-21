#!/usr/bin/env python3
# This file is part of RobinHood
# Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
#            alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

import sys

from rbhpolicy.config.cpython import (
    FsentryLookupError,
    backend_mountpoint,
    filter_matches_fsentry,
    free_backend,
    free_fsentry,
    fsentry_from_path,
    open_database_backend,
)
from rbhpolicy.config.fileclass import rbh_fileclasses


def _path_components(path):
    """
    Split a path into its significant components: empty components
    (separating or redundant '/') and '.' are skipped.
    """
    return (component for component in path.split("/")
            if component not in ("", "."))


def fs_relative_path(path, mountpoint):
    """
    Convert a user-supplied path into a path relative to the filesystem
    root, as stored in the database.

    An absolute path must live under the mountpoint recorded in the
    database (the mountpoint itself designates the root of the
    filesystem). A relative path is interpreted from the mountpoint, or
    from the filesystem root if the backend records no mountpoint. '.'
    and '..' components are resolved lexically, and a path whose
    resolution escapes the managed filesystem designates no entry of
    the database.

    @param path        a path as given on the command line
    @param mountpoint  the mountpoint of the managed filesystem, as
                       recorded in the database, or None if it records
                       none
    @return            the path relative to the filesystem root,
                       leading '/' included, to hand to the backend
    @raise ValueError  if `path` cannot designate an entry of the
                       managed filesystem
    """
    if not path:
        raise ValueError("empty path")

    # Lexically resolve the mountpoint into the machine path of the
    # filesystem's root
    root_components = []
    for component in _path_components(mountpoint or ""):
        if component == "..":
            if root_components:
                root_components.pop()
        else:
            root_components.append(component)
    root = "/" + "/".join(root_components)

    if path.startswith("/"):
        # An absolute path designates a machine path, resolved like the
        # kernel does when walking it ('..' stops at the machine's root)
        machine_components = []
        for component in _path_components(path):
            if component == "..":
                if machine_components:
                    machine_components.pop()
            else:
                machine_components.append(component)
        full = "/" + "/".join(machine_components)
    else:
        # A relative path is resolved from the filesystem's root, whose
        # components '..' may not pop
        full_components = list(root_components)
        for component in _path_components(path):
            if component == "..":
                if len(full_components) == len(root_components):
                    raise ValueError(
                        f"path escapes the filesystem root {root}")
                full_components.pop()
            else:
                full_components.append(component)
        full = "/" + "/".join(full_components)

    if root == "/":
        # The filesystem is rooted at the machine's root (or the backend
        # records no mountpoint): the resolved path is already relative
        # to the filesystem's root
        return full

    if full == root:
        return "/"

    if full.startswith(root + "/"):
        return full[len(root):]

    raise ValueError(f"path is not under the mountpoint {root}")


def matching_fileclasses(fsentry):
    """Return the names of the fileclasses whose condition matches fsentry."""
    return [name for name, fileclass in rbh_fileclasses.items()
            if filter_matches_fsentry(fileclass.to_filter(), fsentry)]


def info(paths):
    """
    Print the fileclasses each path belongs to, one line per path, in the
    form "path (fileclass1,fileclass2)".

    Each entry is looked up in the metadata database set by the
    configuration, and the condition of every declared fileclass is
    evaluated against it. Paths that cannot designate an entry of the
    managed filesystem are reported on the standard error stream, like
    entries missing from the database.

    @return  0 if every path was resolved to an entry of the database,
             1 otherwise
    """
    if not rbh_fileclasses:
        print("Warning: no fileclass found in configuration",
              file=sys.stderr)

    backend = open_database_backend()
    try:
        mountpoint = backend_mountpoint(backend)
        status = 0

        for path in paths:
            try:
                fsentry = fsentry_from_path(
                    backend, fs_relative_path(path, mountpoint))
            except (ValueError, FsentryLookupError) as error:
                print(f"rbh-policy-info: {path}: {error}", file=sys.stderr)
                status = 1
                continue

            fileclasses = matching_fileclasses(fsentry)
            free_fsentry(fsentry)

            print(f"{path} ({','.join(fileclasses)})")
    finally:
        free_backend(backend)

    return status
