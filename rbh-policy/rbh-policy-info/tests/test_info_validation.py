#!/usr/bin/env python3
# This file is part of RobinHood
# Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
#            alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

import os
import unittest

from tests.utils import BaseIntegrationTest, find_rbh_sync

class TestInfoValidation(BaseIntegrationTest):
    """
    Validation tests for rbh-policy-info: a real filesystem is synchronized
    into a real mongo database, and the actual tool is run against it,
    without any mocking.
    """
    BACKEND = "posix"
    ROOT_PATH = "/tmp"

    @classmethod
    def setUpClass(cls):
        super().setUpClass()
        try:
            find_rbh_sync()
        except RuntimeError as error:
            raise unittest.SkipTest(str(error))

    def _create_filesystem_structure(self):
        # 2 MiB: above the '1MB' threshold of the big_files fileclass
        big = 2 * 1024 * 1024
        files = {
            "big_plain.dat": big,
            "big_text.txt": big,
            "small_text.txt": 128,
            "small.dat": 128,
        }
        for name, size in files.items():
            with open(os.path.join(self.test_dir, name), "wb") as f:
                f.write(b"x" * size)

    def entry_path(self, name):
        # rbh-sync records an absolute fsname verbatim as the database's
        # mountpoint: build the paths exactly as the source URI spelled
        # the test directory, so the mountpoint prefix gets stripped.
        return os.path.join(self.test_dir, name)

    def _run_info(self, config_path, paths):
        return self._run_script("rbh-policy-info/rbh-policy-info.py",
                                [config_path] + paths)

    def _default_config(self):
        # two fileclasses over the synchronized test filesystem
        return self._write_config("""
from rbhpolicy.config.core import *

config(
    filesystem = "rbh:posix:{fs}",
    database = "rbh:mongo:{db}",
    evaluation_interval = "5s"
)

declare_fileclass(name = "big_files", target = (Size > "1MB"))
declare_fileclass(name = "text_files", target = (Name == "*.txt"))
""")

    def test_files_report_their_fileclasses(self):
        """
        Verify that rbh-policy-info reports the right fileclasses for
        several files: no fileclass, a single fileclass, and several
        fileclasses.
        """
        config_path = self._default_config()

        paths = [self.entry_path(name) for name in
                 ("big_plain.dat", "big_text.txt", "small_text.txt",
                  "small.dat")]

        result = self._run_info(config_path, paths)

        self.assertEqual(
            result.returncode, 0,
            f"rbh-policy-info failed:\nstdout:\n{result.stdout}\n"
            f"stderr:\n{result.stderr}")

        expected = (
            f"{paths[0]} (big_files)\n"
            f"{paths[1]} (big_files,text_files)\n"
            f"{paths[2]} (text_files)\n"
            f"{paths[3]} ()\n"
        )
        self.assertEqual(
            result.stdout, expected,
            f"unexpected output\nstdout:\n{result.stdout}\n"
            f"stderr:\n{result.stderr}")

    def test_relative_paths_are_resolved_from_the_mountpoint(self):
        """
        Verify that relative paths, including their './' form, are
        interpreted from the mountpoint of the managed filesystem (not
        from the current working directory), and echoed as given.
        """
        config_path = self._default_config()

        result = self._run_info(config_path,
                                ["./big_plain.dat", "big_text.txt"])

        self.assertEqual(
            result.returncode, 0,
            f"rbh-policy-info failed:\nstdout:\n{result.stdout}\n"
            f"stderr:\n{result.stderr}")

        expected = (
            "./big_plain.dat (big_files)\n"
            "big_text.txt (big_files,text_files)\n"
        )
        self.assertEqual(
            result.stdout, expected,
            f"unexpected output\nstdout:\n{result.stdout}\n"
            f"stderr:\n{result.stderr}")

    def test_paths_outside_the_managed_filesystem_are_rejected(self):
        """
        Verify that paths that cannot designate an entry of the managed
        filesystem are rejected: an absolute path outside the mountpoint
        and a relative path escaping it are reported on stderr, the
        other paths are still reported, and the exit status is 1.
        """
        config_path = self._default_config()

        outside = os.path.join(self.ROOT_PATH, "rbh-policy-info-outside")
        result = self._run_info(
            config_path,
            [self.entry_path("big_plain.dat"), outside, "../big_plain.dat"])

        self.assertEqual(
            result.returncode, 1,
            f"rbh-policy-info should have failed:\n"
            f"stdout:\n{result.stdout}\nstderr:\n{result.stderr}")

        # only the entry of the managed filesystem is reported
        self.assertEqual(
            result.stdout,
            f"{self.entry_path('big_plain.dat')} (big_files)\n")

        self.assertIn(f"rbh-policy-info: {outside}:", result.stderr)
        self.assertIn("not under the mountpoint", result.stderr)
        self.assertIn("rbh-policy-info: ../big_plain.dat:", result.stderr)
        self.assertIn("escapes the filesystem root", result.stderr)

if __name__ == "__main__":
    unittest.main(verbosity=2)
