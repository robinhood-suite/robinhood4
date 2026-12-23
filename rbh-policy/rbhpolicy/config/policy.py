#!/usr/bin/env python3
# This file is part of RobinHood
# Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
#            alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

import sys
from rbhpolicy.config.conditions import LogicalCondition
from rbhpolicy.config.utils import (
    normalize_action,
    resolve_cmd_action,
    normalize_policy_sort,
    validate_action_parameters,
)
from rbhpolicy.config.triggers.triggers import normalize_trigger

rbh_policies = {}

class Rule:
    """Represents a named rule that may apply within a Policy."""
    def __init__(self, *, name: str, condition: LogicalCondition, action=None,
            parameters=None):
        self.name = name
        self.condition = condition
        action = normalize_action(action) if action is not None else None
        validate_action_parameters(action, parameters,
                                   owner=f"rule '{name}'")
        self.parameters = parameters or {}
        self.action = resolve_cmd_action(action, self.parameters)
        self._filter = None

    def to_filter(self):
        if self._filter is None:
            self._filter = self.condition.to_filter()
        return self._filter

    def __repr__(self):
        action_name = getattr(self.action, '__name__', str(self.action))
        return (f"Rule<{self.name}>("
                f"condition={self.condition}, action={action_name}, "
                f"parameters={self.parameters})")

class Policy:
    """
    A named policy defined by a target condition, action, trigger and
    optional rules.
    """
    def __init__(self, name: str, target: LogicalCondition, action, trigger,
            parameters=None, rules=None, sort=None, stopthreshold=None):
        self.name = name
        self.target = target
        self.trigger = normalize_trigger(trigger)
        self.stopthreshold = (
            normalize_trigger(stopthreshold) if stopthreshold else None
        )
        self.sort = normalize_policy_sort(sort)
        action = normalize_action(action) if action is not None else None
        validate_action_parameters(action, parameters,
                                   owner=f"policy '{name}'")
        self.parameters = parameters or {}
        self.action = resolve_cmd_action(action, self.parameters)
        self.rules = rules or []
        self._filter = None

    def to_filter(self):
        if self._filter is None:
            self._filter = self.target.to_filter()
        return self._filter

    def __repr__(self):
        action_name = getattr(self.action, '__name__', str(self.action))
        rules_names = [r.name for r in self.rules]
        return (f"Policy<{self.name}>("
                f"target={self.target}, action={action_name}, "
                f"trigger={self.trigger}, rules={rules_names}, "
                f"stopthreshold={self.stopthreshold}, "
                f"parameters={self.parameters}, sort={self.sort})")

def declare_policy(*, name: str, target, action, trigger, parameters=None,
                   rules=None, sort=None, stopthreshold=None) -> Policy:
    """
    Declare a new policy and inject it into the caller’s namespace
    so it’s directly available in config files.
    """
    from rbhpolicy.config.config_validator import validate_policy
    validate_policy(name, target, action, trigger, parameters, rules,
                    stopthreshold)

    policy = Policy(name, target, action, trigger, parameters, rules, sort,
                    stopthreshold)
    policy._filter = target.to_filter()
    if policy._filter is None:
        raise ValueError(f"policy '{name}': failed to build a filter "
                         f"from its target {target!r}")

    if isinstance(policy.rules, Rule):
        policy.rules._filter = policy.rules.condition.to_filter()
        if policy.rules._filter is None:
            raise ValueError(f"policy '{name}': rule "
                             f"'{policy.rules.name}' failed to build a "
                             f"filter from its condition "
                             f"{policy.rules.condition!r}")
    elif isinstance(policy.rules, (list, tuple)):
        for rule in policy.rules:
            rule._filter = rule.condition.to_filter()
            if rule._filter is None:
                raise ValueError(f"policy '{name}': rule '{rule.name}' "
                                 f"failed to build a filter from its "
                                 f"condition {rule.condition!r}")

    rbh_policies[name] = policy
    caller_ns = sys._getframe(1).f_globals
    caller_ns[name] = policy

    return policy

