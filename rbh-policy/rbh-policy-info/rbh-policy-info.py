#!/usr/bin/env python3
# This file is part of RobinHood
# Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
#            alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

import argparse
import sys

from rbhpolicy.config.config_loader import load_config
from rbhpolicy.execution.info import info

if __name__ == "__main__":
    parser = argparse.ArgumentParser(
        description="Show the fileclasses entries belong to, according to "
                    "a RobinHood4 policy configuration")
    parser.add_argument("fs_name",
                        help="Path to the configuration file or filesystem "
                             "name")
    parser.add_argument("paths", nargs="+", metavar="path",
                        help="Path of an entry to look up in the database")

    args = parser.parse_args()

    try:
        load_config(args.fs_name)
    except (OSError, ValueError) as error:
        sys.exit(f"rbh-policy-info: {error}")

    try:
        status = info(args.paths)
    except RuntimeError as error:
        sys.exit(f"rbh-policy-info: {error}")

    sys.exit(status)
