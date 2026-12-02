#!/usr/bin/env python3
# This file is part of RobinHood
# Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
#            alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

from rbhpolicy.config.conditions import LogicalCondition
from rbhpolicy.config.config_validator import validate_fileclass
import sys

rbh_fileclasses = {}

class FileClass(LogicalCondition):
    """A named file‐class defined by a Condition."""
    def __init__(self, name: str, condition: LogicalCondition):
        self.name = name
        self.condition = condition
        self._filter = None

    def to_filter(self):
        if self._filter is None:
            self._filter = self.condition.to_filter()
        return self._filter

    def __repr__(self) -> str:
        return f"FileClass({self.name})"


def declare_fileclass(*, name: str, target: LogicalCondition) -> FileClass:
    """
    Declare a new file‐class in the global registry and inject it
    into the caller’s namespace so it’s directly available in config files.
    """

    validate_fileclass(name, target)

    fc = FileClass(name, target)
    fc._filter = target.to_filter()
    if fc._filter is None:
        raise ValueError(f"fileclass '{name}': failed to build a filter "
                         f"from its condition {target!r}")
    rbh_fileclasses[name] = fc

    return fc
