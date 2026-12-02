#!/usr/bin/env python3
# This file is part of RobinHood
# Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
#            alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

from abc import ABC, abstractmethod
from typing import TypeVar
from rbhpolicy.config import cpython as rbh
from rbhpolicy.config.utils import translate_condition

T = TypeVar("T", bound="Condition")

class ConditionBuilder:
    """
    Enables expressions like (Size > 100) by returning SimpleCondition
    instances
    """
    def __init__(self, key: str):
        self.key = key

    def __eq__(self, value):
        return SimpleCondition(self.key, "eq", value)

    def __ne__(self, value):
        return SimpleCondition(self.key, "ne", value)

    def __lt__(self, value):
        return SimpleCondition(self.key, "lt", value)

    def __le__(self, value):
        return SimpleCondition(self.key, "le", value)

    def __gt__(self, value):
        return SimpleCondition(self.key, "gt", value)

    def __ge__(self, value):
        return SimpleCondition(self.key, "ge", value)

class LogicalCondition(ABC):
    """Abstract base for all conditions."""
    @abstractmethod
    def to_filter(self):
        pass

    def __and__(self: T, other: T) -> T:
        return AndCondition(self, other)

    def __or__(self: T, other: T) -> T:
        return OrCondition(self, other)

    def __invert__(self: T) -> T:
        return NotCondition(self)

    def __repr__(self) -> str:
        return self.__class__.__name__

class SimpleCondition(LogicalCondition):
    """Compare a data key against a value with a binary operator."""
    def __init__(self, key: str, operator_name, value):
        self.key = key
        self.operator_name = operator_name
        self.value = value

    def to_filter(self):
        param = translate_condition(self.key, self.operator_name,
                str(self.value))
        if self.operator_name == "ne":
            eq_filter = rbh.build_filter(param)
            if eq_filter is None:
                return None
            return rbh.rbh_filter_not(eq_filter)

        return rbh.build_filter(param)

    def __repr__(self):
        op_symbol = {
            "eq": "==",
            "ne": "!=",
            "lt": "<",
            "le": "<=",
            "gt": ">",
            "ge": ">="
        }
        op = op_symbol.get(self.operator_name, self.operator_name)
        return f"{self.key} {op} {self.value}"

class AndCondition(LogicalCondition):
    """Logical AND of two conditions."""
    def __init__(self, left: LogicalCondition, right: LogicalCondition):
        self.left = left
        self.right = right

    def to_filter(self):
        left = self.left.to_filter()
        if left is None:
            return None
        right = self.right.to_filter()
        if right is None:
            return None
        return rbh.rbh_filter_and(left, right)

    def __repr__(self):
        return f"({self.left!r} & {self.right!r})"

class OrCondition(LogicalCondition):
    """Logical OR of two conditions."""
    def __init__(self, left: LogicalCondition, right: LogicalCondition):
        self.left = left
        self.right = right

    def to_filter(self):
        left = self.left.to_filter()
        if left is None:
            return None
        right = self.right.to_filter()
        if right is None:
            return None
        return rbh.rbh_filter_or(left, right)

    def __repr__(self):
        return f"({self.left!r} | {self.right!r})"


class NotCondition(LogicalCondition):
    """Logical NOT of a condition."""
    def __init__(self, cond: LogicalCondition):
        self.cond = cond

    def to_filter(self):
        cond = self.cond.to_filter()
        if cond is None:
            return None
        return rbh.rbh_filter_not(cond)

    def __repr__(self):
        return f"(~({self.cond!r}))"
