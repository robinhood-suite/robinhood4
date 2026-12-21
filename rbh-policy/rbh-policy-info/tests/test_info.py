#!/usr/bin/env python3
# This file is part of RobinHood
# Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
#            alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

import contextlib
import io
import unittest
from unittest import mock

# Importing the test harness installs the ctypes.CDLL redirect to the
# build's librobinhood.so, which rbhpolicy.config.cpython relies on at
# import time.
import tests.utils

from rbhpolicy.config.cpython import FsentryLookupError
from rbhpolicy.config.fileclass import rbh_fileclasses
from rbhpolicy.execution.info import fs_relative_path, info


class FsRelativePathTests(unittest.TestCase):
    """
    Unit tests of fs_relative_path(), which translates a path given on
    the command line into a path relative to the filesystem's root, as
    stored in the database.
    """

    def test_absolute_path_under_the_mountpoint_is_stripped(self):
        self.assertEqual(
            fs_relative_path("/mnt/fs1/data/foo", "/mnt/fs1"), "/data/foo")
        # a trailing '/' on either side designates the same entry
        self.assertEqual(
            fs_relative_path("/mnt/fs1/data/foo", "/mnt/fs1/"), "/data/foo")
        self.assertEqual(fs_relative_path("/mnt/fs1/", "/mnt/fs1"), "/")
        self.assertEqual(fs_relative_path("/mnt/fs1", "/mnt/fs1"), "/")

    def test_absolute_path_components_are_resolved(self):
        self.assertEqual(
            fs_relative_path("//mnt/fs1/./data//foo", "/mnt/fs1"),
            "/data/foo")
        self.assertEqual(
            fs_relative_path("/mnt/fs1/data/../foo", "/mnt/fs1"), "/foo")

    def test_absolute_path_outside_the_mountpoint_is_rejected(self):
        with self.assertRaises(ValueError):
            fs_relative_path("/mnt/fs2/data/report.txt", "/mnt/fs1")

    def test_absolute_path_matching_the_mountpoint_prefix_is_rejected(self):
        # '/mnt/fs11' does not live under '/mnt/fs1': the mountpoint
        # must match whole components, not a byte prefix
        with self.assertRaises(ValueError):
            fs_relative_path("/mnt/fs11/foo", "/mnt/fs1")

    def test_machine_root_is_rejected_when_a_mountpoint_is_recorded(self):
        with self.assertRaises(ValueError):
            fs_relative_path("/", "/mnt/fs1")

    def test_relative_path_is_interpreted_from_the_mountpoint(self):
        self.assertEqual(fs_relative_path("data/foo", "/mnt/fs1"),
                         "/data/foo")
        self.assertEqual(fs_relative_path("./data/foo", "/mnt/fs1"),
                         "/data/foo")
        self.assertEqual(fs_relative_path("data/../foo", "/mnt/fs1"),
                         "/foo")

    def test_relative_path_designating_the_mountpoint_is_the_root(self):
        self.assertEqual(fs_relative_path(".", "/mnt/fs1"), "/")

    def test_relative_path_escaping_the_mountpoint_is_rejected(self):
        with self.assertRaises(ValueError):
            fs_relative_path("../foo", "/mnt/fs1")
        with self.assertRaises(ValueError):
            fs_relative_path("data/../../foo", "/mnt/fs1")

    def test_empty_path_is_rejected(self):
        with self.assertRaises(ValueError):
            fs_relative_path("", "/mnt/fs1")

    def test_without_mountpoint_paths_are_filesystem_relative(self):
        self.assertEqual(fs_relative_path("/data/foo", None), "/data/foo")
        self.assertEqual(fs_relative_path("/data/foo", "/"), "/data/foo")
        self.assertEqual(fs_relative_path("data/foo", None), "/data/foo")
        self.assertEqual(fs_relative_path("./data/foo", None), "/data/foo")

    def test_without_mountpoint_relative_path_escaping_is_rejected(self):
        with self.assertRaises(ValueError):
            fs_relative_path("../foo", None)


class InfoTests(unittest.TestCase):
    """Tests of info(), with the cpython wrappers mocked out."""

    class FakeFileClass:
        def __init__(self, name):
            self.name = name

        def to_filter(self):
            return f"filter:{self.name}"

    def setUp(self):
        self._saved_fileclasses = dict(rbh_fileclasses)
        rbh_fileclasses.clear()
        rbh_fileclasses["big_files"] = self.FakeFileClass("big_files")
        rbh_fileclasses["empty_class"] = self.FakeFileClass("empty_class")

    def tearDown(self):
        rbh_fileclasses.clear()
        rbh_fileclasses.update(self._saved_fileclasses)

    def run_info(self, paths):
        stdout = io.StringIO()
        stderr = io.StringIO()
        with contextlib.redirect_stdout(stdout), \
                contextlib.redirect_stderr(stderr):
            status = info(paths)
        return status, stdout.getvalue(), stderr.getvalue()

    @mock.patch("rbhpolicy.execution.info.free_backend")
    @mock.patch("rbhpolicy.execution.info.free_fsentry")
    @mock.patch("rbhpolicy.execution.info.filter_matches_fsentry")
    @mock.patch("rbhpolicy.execution.info.fsentry_from_path")
    @mock.patch("rbhpolicy.execution.info.backend_mountpoint")
    @mock.patch("rbhpolicy.execution.info.open_database_backend")
    def test_one_line_per_path(self, open_backend, get_mountpoint, lookup,
                               matches, free_entry, free_backend):
        fsentry_a = mock.sentinel.fsentry_a
        fsentry_b = mock.sentinel.fsentry_b
        entries = {"/a": fsentry_a, "/b": fsentry_b}

        open_backend.return_value = mock.sentinel.backend
        get_mountpoint.return_value = "/mnt/fs"
        lookup.side_effect = lambda backend, path: entries[path]
        matches.side_effect = \
            lambda flt, entry: flt == "filter:big_files" and entry is fsentry_a

        status, stdout, stderr = self.run_info(["/mnt/fs/a", "/mnt/fs/b"])

        self.assertEqual(status, 0)
        self.assertEqual(stdout, "/mnt/fs/a (big_files)\n/mnt/fs/b ()\n")
        self.assertEqual(stderr, "")

        # paths passed to the backend are relative to the filesystem root
        lookup.assert_has_calls([
            mock.call(mock.sentinel.backend, "/a"),
            mock.call(mock.sentinel.backend, "/b"),
        ])
        free_entry.assert_has_calls([
            mock.call(fsentry_a), mock.call(fsentry_b)])
        free_backend.assert_called_once_with(mock.sentinel.backend)

    @mock.patch("rbhpolicy.execution.info.free_backend")
    @mock.patch("rbhpolicy.execution.info.free_fsentry")
    @mock.patch("rbhpolicy.execution.info.filter_matches_fsentry")
    @mock.patch("rbhpolicy.execution.info.fsentry_from_path")
    @mock.patch("rbhpolicy.execution.info.backend_mountpoint")
    @mock.patch("rbhpolicy.execution.info.open_database_backend")
    def test_multiple_fileclasses_are_comma_separated(
            self, open_backend, get_mountpoint, lookup, matches, free_entry,
            free_backend):
        rbh_fileclasses["dirs"] = self.FakeFileClass("dirs")

        fsentry = mock.sentinel.fsentry
        open_backend.return_value = mock.sentinel.backend
        get_mountpoint.return_value = None
        lookup.side_effect = lambda backend, path: fsentry
        # big_files and dirs match, in declaration order
        matches.side_effect = \
            lambda flt, entry: flt in ("filter:big_files", "filter:dirs")

        status, stdout, _ = self.run_info(["/a"])

        self.assertEqual(status, 0)
        self.assertEqual(stdout, "/a (big_files,dirs)\n")

    @mock.patch("rbhpolicy.execution.info.free_backend")
    @mock.patch("rbhpolicy.execution.info.free_fsentry")
    @mock.patch("rbhpolicy.execution.info.filter_matches_fsentry")
    @mock.patch("rbhpolicy.execution.info.fsentry_from_path")
    @mock.patch("rbhpolicy.execution.info.backend_mountpoint")
    @mock.patch("rbhpolicy.execution.info.open_database_backend")
    def test_missing_entry_is_reported_on_stderr(
            self, open_backend, get_mountpoint, lookup, matches, free_entry,
            free_backend):
        fsentry = mock.sentinel.fsentry

        open_backend.return_value = mock.sentinel.backend
        get_mountpoint.return_value = "/mnt/fs"

        def lookup_side_effect(backend, path):
            if path == "/missing":
                raise FsentryLookupError(2)
            return fsentry

        lookup.side_effect = lookup_side_effect
        matches.return_value = False

        status, stdout, stderr = self.run_info(
            ["/mnt/fs/missing", "/mnt/fs/found"])

        self.assertEqual(status, 1)
        # the entry that was found is still reported
        self.assertEqual(stdout, "/mnt/fs/found ()\n")
        self.assertIn("rbh-policy-info: /mnt/fs/missing:", stderr)
        self.assertIn("cannot fetch entry from the database", stderr)
        self.assertIn("(2)", stderr)
        free_backend.assert_called_once_with(mock.sentinel.backend)

    @mock.patch("rbhpolicy.execution.info.free_backend")
    @mock.patch("rbhpolicy.execution.info.free_fsentry")
    @mock.patch("rbhpolicy.execution.info.filter_matches_fsentry")
    @mock.patch("rbhpolicy.execution.info.fsentry_from_path")
    @mock.patch("rbhpolicy.execution.info.backend_mountpoint")
    @mock.patch("rbhpolicy.execution.info.open_database_backend")
    def test_path_outside_the_mountpoint_is_reported_on_stderr(
            self, open_backend, get_mountpoint, lookup, matches, free_entry,
            free_backend):
        fsentry = mock.sentinel.fsentry

        open_backend.return_value = mock.sentinel.backend
        get_mountpoint.return_value = "/mnt/fs"
        lookup.side_effect = lambda backend, path: fsentry
        matches.return_value = False

        status, stdout, stderr = self.run_info(
            ["/mnt/fs/a", "/mnt/other/b"])

        self.assertEqual(status, 1)
        # only the entry living under the mountpoint is reported
        self.assertEqual(stdout, "/mnt/fs/a ()\n")
        self.assertIn("rbh-policy-info: /mnt/other/b:", stderr)
        self.assertIn("not under the mountpoint", stderr)
        # a path outside the mountpoint never reaches the backend
        lookup.assert_called_once_with(mock.sentinel.backend, "/a")

    @mock.patch("rbhpolicy.execution.info.free_backend")
    @mock.patch("rbhpolicy.execution.info.free_fsentry")
    @mock.patch("rbhpolicy.execution.info.filter_matches_fsentry")
    @mock.patch("rbhpolicy.execution.info.fsentry_from_path")
    @mock.patch("rbhpolicy.execution.info.backend_mountpoint")
    @mock.patch("rbhpolicy.execution.info.open_database_backend")
    def test_relative_paths_are_resolved_from_the_mountpoint(
            self, open_backend, get_mountpoint, lookup, matches, free_entry,
            free_backend):
        fsentry = mock.sentinel.fsentry

        open_backend.return_value = mock.sentinel.backend
        get_mountpoint.return_value = "/mnt/fs"
        lookup.side_effect = lambda backend, path: fsentry
        matches.return_value = False

        status, stdout, stderr = self.run_info(["./a", "b/../c"])

        self.assertEqual(status, 0)
        # the output echoes the paths as they were given
        self.assertEqual(stdout, "./a ()\nb/../c ()\n")
        # the paths handed to the backend are resolved from the
        # mountpoint
        lookup.assert_has_calls([
            mock.call(mock.sentinel.backend, "/a"),
            mock.call(mock.sentinel.backend, "/c"),
        ])

    @mock.patch("rbhpolicy.execution.info.free_backend")
    @mock.patch("rbhpolicy.execution.info.free_fsentry")
    @mock.patch("rbhpolicy.execution.info.filter_matches_fsentry")
    @mock.patch("rbhpolicy.execution.info.fsentry_from_path")
    @mock.patch("rbhpolicy.execution.info.backend_mountpoint")
    @mock.patch("rbhpolicy.execution.info.open_database_backend")
    def test_no_fileclass_in_configuration(
            self, open_backend, get_mountpoint, lookup, matches, free_entry,
            free_backend):
        rbh_fileclasses.clear()

        open_backend.return_value = mock.sentinel.backend
        get_mountpoint.return_value = None
        lookup.side_effect = lambda backend, path: mock.sentinel.fsentry
        matches.return_value = True

        status, stdout, stderr = self.run_info(["/a"])

        self.assertEqual(status, 0)
        self.assertEqual(stdout, "/a ()\n")
        self.assertIn("no fileclass found in configuration", stderr)


if __name__ == "__main__":
    unittest.main(verbosity=2)
