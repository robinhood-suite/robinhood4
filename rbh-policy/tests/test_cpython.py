# This file is part of RobinHood
# Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
#            alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

import unittest
from unittest import mock
import ctypes
import os
import yaml
from datetime import datetime
from enum import IntEnum

build_lib_path = os.environ.get("BUILD_LIB_PATH")
if not build_lib_path:
    raise RuntimeError("[FATAL] BUILD_LIB_PATH not found in the environment")

librobinhood_so = os.path.join(build_lib_path, "librobinhood.so")

if not os.path.exists(librobinhood_so):
    raise RuntimeError(f"[FATAL] librobinhood.so not found in {build_lib_path}")

_original_cdll = ctypes.CDLL

def _patched_cdll(name, *args, **kwargs):
    if name == "librobinhood.so":
        return _original_cdll(librobinhood_so, *args, **kwargs)
    return _original_cdll(name, *args, **kwargs)

ctypes.CDLL = _patched_cdll

from rbhpolicy.config.cpython import (
    build_filter,
    rbh_filter_and,
    rbh_filter_or,
    rbh_filter_not,
    rbh_filter_validate,
    rbh_filter_free,
    set_backend,
    set_config_override,
    config,
    make_c_policy,
    make_c_parameters,
    RbhDeleteParams,
    RbhLogParams,
)
from rbhpolicy.config.policy import Policy, Rule
from rbhpolicy.config.utils import builtin_action_parameters
import rbhpolicy.config.entities as entities
from rbhpolicy.config.config_validator import validate_config

set_backend("rbh:posix:test")

class TestFilter(unittest.TestCase):
    def test_string_field_filter(self):
        """Test filter on a string field: Type == 'file'"""
        print("[TEST] Creating filter: Type == 'file'")
        f = build_filter(["-type", "f"])
        self.assertIsNotNone(f,
                "[ERROR] build_filter returned NULL for Type == 'file'")
        self.assertEqual(rbh_filter_validate(f), 0)
        print("[OK] Filter created successfully for Type == 'file'")
        rbh_filter_free(f)

    def test_logical_and_different_fields(self):
        """Test combining filters: UID == 1000 AND GID == 1000"""
        print("[TEST] Combining filters: UID == 1000 & GID == 1000")
        f1 = build_filter(["-uid", "1000"])
        f2 = build_filter(["-gid", "1000"])
        combined = rbh_filter_and(f1, f2)
        self.assertIsNotNone(combined,
                "[ERROR] rbh_filter_and returned NULL for UID & GID")
        self.assertEqual(rbh_filter_validate(combined), 0)
        print("[OK] Combined filter created successfully for UID & GID")
        rbh_filter_free(combined)

    def test_logical_or_different_fields(self):
        """Test combining filters: Type == 'file' OR Type == 'dir'"""
        print("[TEST] Combining filters: Type == 'file' | Type == 'dir'")
        f1 = build_filter(["-type", "f"])
        f2 = build_filter(["-type", "d"])
        combined = rbh_filter_or(f1, f2)
        self.assertIsNotNone(combined,
                "[ERROR] rbh_filter_or returned NULL for Type OR Type")
        self.assertEqual(rbh_filter_validate(combined), 0)
        print("[OK] Combined filter created successfully for Type == file | dir")
        rbh_filter_free(combined)

    def test_negate_filter_on_uid(self):
        """Test negating a filter: ~(UID == 0)"""
        print("[TEST] Negating filter: ~(UID == 0)")
        f = build_filter(["-uid", "0"])
        negated = rbh_filter_not(f)
        self.assertIsNotNone(negated, "[ERROR] rbh_filter_not returned NULL")
        self.assertEqual(rbh_filter_validate(negated), 0)
        print("[OK] Negated filter created successfully")
        rbh_filter_free(negated)

class TestConfigDSL(unittest.TestCase):
    def test_config_ok(self):
        """Test config with all named parameters (normal usage)"""
        fs = "rbh:posix:fs1"
        db = "rbh:sqlite:db1"
        interval = "60s"
        config(filesystem=fs, database=db, evaluation_interval=interval)
        from rbhpolicy.config import cpython
        self.assertEqual(cpython.backend, fs)
        self.assertEqual(cpython.database, db)
        self.assertEqual(cpython.evaluation_interval, interval)

    def test_config_without_keywords(self):
        """Test config without keywords (should raise TypeError)"""
        with self.assertRaises(TypeError):
            config("fs", "db", 10)

    def test_config_missing_param(self):
        """Test config with a missing parameter (should raise TypeError)"""
        with self.assertRaises(TypeError):
            config(filesystem="rbh:posix:fs1", database="rbh:sqlite:db1")
        with self.assertRaises(TypeError):
            config(database="rbh:sqlite:db1", evaluation_interval="1s")

    def test_valid_config(self):
        """Validate a correct configuration (all fields valid)."""
        validate_config("rbh:fs:1", "rbh:db:2", "5s")

    def test_invalid_filesystem(self):
        """Should raise if filesystem is not a valid rbh:X:X URI."""
        with self.assertRaises(TypeError):
            validate_config("lustre:fs:1", "rbh:db:2", "30")
        with self.assertRaises(TypeError):
            validate_config("rbh:fs", "rbh:db:2", "30")
        with self.assertRaises(TypeError):
            validate_config(123, "rbh:db:2", "30")

    def test_invalid_database(self):
        """Should raise if database is not a valid rbh:X:X URI."""
        with self.assertRaises(TypeError):
            validate_config("rbh:fs:1", "sqlite:///tmp", "30")
        with self.assertRaises(TypeError):
            validate_config("rbh:fs:1", "rbh:db", "30")
        with self.assertRaises(TypeError):
            validate_config("rbh:fs:1", 42, "30")

    def test_invalid_evaluation_interval(self):
        """Should raise if evaluation_interval is not a string."""
        with self.assertRaises(TypeError):
            validate_config("rbh:fs:1", "rbh:db:2", 30)
        with self.assertRaises(TypeError):
            validate_config("rbh:fs:1", "rbh:db:2", None)

    def test_config_override(self):
        """Test CLI backend and database overrides."""
        set_config_override("rbh:posix:override", "rbh:mongo:override")

        config(filesystem="rbh:posix:dft",
               database="rbh:mongo:dft",
               evaluation_interval="60s")

        from rbhpolicy.config import cpython
        self.assertEqual(cpython.backend, "rbh:posix:override")
        self.assertEqual(cpython.database, "rbh:mongo:override")

class TestMakeCPolicy(unittest.TestCase):
    def test_unbuildable_policy_target(self):
        # second line of defense for the conversion layer: a policy
        # built outside declare_policy (which already guards) must not
        # hand a NULL filter to the C engine, where it matches every
        # entry
        condition = entities.Size > "100MB"
        policy = Policy("FaultyPolicy", condition,
                        action="common:log", trigger=None)
        with mock.patch.object(condition, "to_filter",
                               return_value=None):
            with self.assertRaises(ValueError) as ctx:
                make_c_policy(policy)

        self.assertIn("FaultyPolicy", str(ctx.exception))
        self.assertIn("target", str(ctx.exception))

    def test_unbuildable_rule_condition(self):
        # the rule's own condition is the one that fails to build,
        # whichever order make_c_rules processes the rules in
        condition = entities.Size > "100MB"
        rule = Rule(name="faulty_rule", condition=condition)
        policy = Policy("FaultyPolicy", entities.User == "root",
                        action="common:log", trigger=None,
                        rules=[rule])
        with mock.patch.object(condition, "to_filter",
                               return_value=None):
            with self.assertRaises(ValueError) as ctx:
                make_c_policy(policy)

        self.assertIn("faulty_rule", str(ctx.exception))

    def test_incompatible_parameters(self):
        # second line of defense for the conversion layer: parameters
        # incompatible with the action must be rejected by make_c_policy
        # itself, even if they were injected after the Policy guard
        # (e.g. by mutating the object)
        policy = Policy("FaultyParamsPolicy", entities.User == "root",
                        action="common:log", trigger=None,
                        parameters={"format": "path=%P"})
        policy.parameters = {"remove_empty_parent": True}

        with self.assertRaises(ValueError) as ctx:
            make_c_policy(policy)

        self.assertIn("policy 'FaultyParamsPolicy'", str(ctx.exception),
                      msg="conversion errors should name the policy")
        self.assertIn("common:log", str(ctx.exception))
        self.assertIn("does not support parameter(s): remove_empty_parent",
                      str(ctx.exception))

    def test_incompatible_rule_parameters_owner(self):
        # same as above for a rule: the error must name the faulty rule,
        # like the sibling filter-building conversion errors do
        condition = entities.Size > "100MB"
        rule = Rule(name="faulty_params_rule", condition=condition,
                    action="common:delete",
                    parameters={"remove_empty_parent": False})
        rule.parameters = {"format": "path=%P"}
        policy = Policy("FaultyPolicy", entities.User == "root",
                        action="common:log", trigger=None, rules=[rule])

        with self.assertRaises(ValueError) as ctx:
            make_c_policy(policy)

        self.assertIn("rule 'faulty_params_rule'", str(ctx.exception),
                      msg="conversion errors should name the rule")
        self.assertIn("does not support parameter(s): format",
                      str(ctx.exception))

    def test_invalid_count_value_owner(self):
        # invalid parameter values (e.g. a non-integer count) are only
        # detected at conversion time: they must carry the rule context
        rule = Rule(name="bad_count_rule",
                    condition=entities.User == "root",
                    action="common:log",
                    parameters={"count": "many"})
        policy = Policy("FaultyCountPolicy", entities.User == "root",
                        action="common:log", trigger=None, rules=[rule])

        with self.assertRaises(ValueError) as ctx:
            make_c_policy(policy)

        self.assertIn("rule 'bad_count_rule'", str(ctx.exception),
                      msg="conversion errors should name the rule")
        self.assertIn("count parameter must be an integer",
                      str(ctx.exception))

    def test_untransportable_parameters(self):
        # same second line of defense for values the C engine cannot
        # parse back (e.g. datetime): reject them at conversion time
        def archive(path, **kwargs):
            return 0

        policy = Policy("FaultyTypePolicy", entities.User == "root",
                        action=archive, trigger=None,
                        parameters={"tag": "ok"})
        policy.parameters = {"when": datetime(2026, 1, 1)}

        with self.assertRaises(ValueError) as ctx:
            make_c_policy(policy)

        self.assertIn("policy 'FaultyTypePolicy'", str(ctx.exception),
                      msg="conversion errors should name the policy")
        self.assertIn("cannot carry datetime", str(ctx.exception),
                      msg="error should say the value type is not carried")

    def test_subclass_parameters(self):
        # subclasses (IntEnum, ...) pass isinstance checks but cannot
        # be dumped: if they reach the conversion anyway (parameters
        # mutated after the policy was built), the error must surface
        # as a ValueError carrying the policy context, not escape as a
        # raw yaml RepresenterError
        class Level(IntEnum):
            LOW = 1

        def archive(path, **kwargs):
            return 0

        policy = Policy("FaultySubclassPolicy", entities.User == "root",
                        action=archive, trigger=None,
                        parameters={"tag": "ok"})
        policy.parameters = {"level": Level.LOW}

        with self.assertRaises(ValueError) as ctx:
            make_c_policy(policy)

        self.assertIn("policy 'FaultySubclassPolicy'", str(ctx.exception),
                      msg="conversion errors should name the policy")
        self.assertIn("subclass of int", str(ctx.exception),
                      msg="error should name the base type")

    def test_cmd_py_prefix_wins_over_builtin_verb(self):
        # "cmd:delete" and "py:log" are a command and a Python
        # function, not the built-in verbs: the conversion must
        # produce generic parameters, not the delete/log structs
        kind, _ = make_c_parameters("cmd:delete -f {}", {"count": 3})
        self.assertEqual(kind, "generic",
                         msg="cmd:delete is a command, not the built-in")

        kind, _ = make_c_parameters("py:log", {"format": "%p"})
        self.assertEqual(kind, "generic",
                         msg="py:log is a Python function, not the built-in")

        kind, _ = make_c_parameters("common:delete", {"count": 3})
        self.assertEqual(kind, "delete",
                         msg="common:delete must use the delete params")

        kind, _ = make_c_parameters("lustre:log", {"format": "%p"})
        self.assertEqual(kind, "log",
                         msg="lustre:log must use the log params")

    def test_builtin_non_string_parameter_values(self):
        # non-string values of typed built-in parameters must raise a
        # ValueError carrying the policy/rule context, not a raw
        # AttributeError from str methods
        policy = Policy("BadBuiltinValuePolicy", entities.User == "root",
                        action="common:delete", trigger=None,
                        parameters={"count": 3})
        policy.parameters = {"remove_parents_below": 42}

        with self.assertRaises(ValueError) as ctx:
            make_c_policy(policy)

        self.assertIn("policy 'BadBuiltinValuePolicy'", str(ctx.exception),
                      msg="conversion errors should name the policy")
        self.assertIn("remove_parents_below parameter must be a string",
                      str(ctx.exception),
                      msg="error should name the parameter and its type")

        rule = Rule(name="bad_log_rule", condition=entities.User == "root",
                    action="lustre:log", parameters={"format": 3})
        policy = Policy("BadLogPolicy", entities.User == "root",
                        action=None, trigger=None, rules=[rule])

        with self.assertRaises(ValueError) as ctx:
            make_c_policy(policy)

        self.assertIn("rule 'bad_log_rule'", str(ctx.exception),
                      msg="conversion errors should name the rule")
        self.assertIn("format parameter must be a string",
                      str(ctx.exception),
                      msg="error should name the parameter and its type")

        rule = Rule(name="bad_output_rule", condition=entities.User == "root",
                    action="common:log", parameters={"output": 3})
        policy = Policy("BadLogOutputPolicy", entities.User == "root",
                        action=None, trigger=None, rules=[rule])

        with self.assertRaises(ValueError) as ctx:
            make_c_policy(policy)

        self.assertIn("rule 'bad_output_rule'", str(ctx.exception),
                      msg="conversion errors should name the rule")
        self.assertIn("output parameter must be a string",
                      str(ctx.exception),
                      msg="error should name the parameter and its type")

    def test_yaml_dump_failure_wrapped(self):
        # defense in depth: if yaml.safe_dump() raises despite the
        # upstream validation (e.g. an exotic unrepresentable value),
        # the raw YAMLError must be wrapped in the ValueError the
        # callers catch, not escape them
        with mock.patch("yaml.safe_dump",
                        side_effect=yaml.representer.RepresenterError(
                                "cannot represent an object")):
            with self.assertRaises(ValueError) as ctx:
                make_c_parameters("py:archive", {"tag": "ok"})

        self.assertIn("cannot serialize action parameters",
                      str(ctx.exception),
                      msg="dump failures should be reported as a "
                          "configuration error")

class TestParameterSync(unittest.TestCase):

    def test_builtin_action_parameters_match_struct_fields(self):
        """
        builtin_action_parameters (utils.py) and the ctypes parameter
        structs (cpython.py) must describe the same parameters.

        They live in different modules because parameter validation must
        not depend on ctypes/librobinhood.so, so their synchronization is
        guarded here rather than derived: adding a field to a struct
        without extending the table (or the other way around) must fail,
        and so must reordering the fields, as the ctypes layout has to
        match struct rbh_delete_params/rbh_log_params in
        robinhood/action.h.
        """
        self.assertEqual(
            builtin_action_parameters["delete"],
            [name for name, _ in RbhDeleteParams._fields_],
            msg="the delete parameter table and RbhDeleteParams diverged")
        self.assertEqual(
            builtin_action_parameters["log"],
            [name for name, _ in RbhLogParams._fields_],
            msg="the log parameter table and RbhLogParams diverged")

if __name__ == "__main__":
    unittest.main(verbosity=2)
