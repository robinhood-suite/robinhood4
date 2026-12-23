#!/usr/bin/env python3
# This file is part of RobinHood
# Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
#            alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

import unittest
from collections import OrderedDict
from datetime import date, datetime
from enum import Enum, IntEnum
from rbhpolicy.config.utils import (
        parse_unit,
        cmd,
        resolve_cmd_action,
        normalize_action,
        action_verb,
        validate_action_parameters,
)

# Subclasses of the supported parameter types: they pass isinstance
# checks but yaml.safe_dump() cannot represent them, as PyYAML looks
# representers up by exact type.
class Level(IntEnum):
    LOW = 1

class Tag(str, Enum):
    RED = "red"

class StringList(list):
    pass

class TestParseUnit(unittest.TestCase):

    def test_storage_units_valid(self):
        self.assertEqual(parse_unit("10B", filter_key="Size"),
                ("10c", "storage", None))
        self.assertEqual(parse_unit("1KB", filter_key="Size"),
                ("1k", "storage", None))
        self.assertEqual(parse_unit("10MB", filter_key="Size"),
                ("10M", "storage", None))
        self.assertEqual(parse_unit("5GB", filter_key="Size"),
                ("5G", "storage", None))
        self.assertEqual(parse_unit("2TB", filter_key="Size"),
                ("2T", "storage", None))
        self.assertEqual(parse_unit("1PB", filter_key="Size"),
                ("1P", "storage", None))
        self.assertEqual(parse_unit("1EB", filter_key="Size"),
                ("1E", "storage",
                         None))
        self.assertEqual(parse_unit("0MB", filter_key="Size"),
                ("0M", "storage", None))

    def test_storage_units_invalid(self):
        with self.assertRaises(ValueError):
            parse_unit("100MEG", filter_key="Size")
        with self.assertRaises(ValueError):
            parse_unit("MB10", filter_key="Size")
        with self.assertRaises(ValueError):
            parse_unit("10 MB", filter_key="Size")
        with self.assertRaises(ValueError):
            parse_unit("MB", filter_key="Size")

    def test_quantity_units_valid(self):
        self.assertEqual(parse_unit("100k"), ("100000", "quantity", None))
        self.assertEqual(parse_unit("1M"), ("1000000", "quantity", None))
        self.assertEqual(parse_unit("2B"), ("2000000000", "quantity", None))
        self.assertEqual(parse_unit("1T"), ("1000000000000", "quantity", None))

    def test_quantity_units_invalid(self):
        with self.assertRaises(ValueError):
            parse_unit("10ki")
        with self.assertRaises(ValueError):
            parse_unit("B n")

    def test_time_units_valid(self):
        self.assertEqual(parse_unit("30m"), ("30", "time", "m"))
        self.assertEqual(parse_unit("2h"), ("120", "time", "m"))
        self.assertEqual(parse_unit("2d"), ("2", "time", "d"))
        self.assertEqual(parse_unit("1w"), ("7", "time", "d"))
        self.assertEqual(parse_unit("1mo"), ("30", "time", "d"))
        self.assertEqual(parse_unit("1y"), ("365", "time", "d"))
        self.assertEqual(parse_unit("1hour"), ("60", "time", "m"))
        self.assertEqual(parse_unit("2minute"), ("2", "time", "m"))
        self.assertEqual(parse_unit("3day"), ("3", "time", "d"))
        self.assertEqual(parse_unit("2 days"), ("2", "time", "d"))
        self.assertEqual(parse_unit("20 minutes"), ("20", "time", "m"))

    def test_time_units_invalid(self):
        with self.assertRaises(ValueError):
            parse_unit("120min")
        with self.assertRaises(ValueError):
            parse_unit("1mon")

    def test_file_type_valid(self):
        self.assertEqual(parse_unit("file"), ("f", "file_type", None))
        self.assertEqual(parse_unit("dir"), ("d", "file_type", None))
        self.assertEqual(parse_unit("symlink"), ("l", "file_type", None))
        self.assertEqual(parse_unit("block"), ("b", "file_type", None))
        self.assertEqual(parse_unit("char"), ("c", "file_type", None))
        self.assertEqual(parse_unit("fifo"), ("p", "file_type", None))
        self.assertEqual(parse_unit("socket"), ("s", "file_type", None))

    def test_file_type_invalid(self):
        with self.assertRaises(ValueError):
            parse_unit("folder")
        with self.assertRaises(ValueError):
            parse_unit("")

    def test_integer_valid(self):
        self.assertEqual(parse_unit("0"), ("0", "int", None))
        self.assertEqual(parse_unit("42"), ("42", "int", None))

    def test_integer_invalid(self):
        with self.assertRaises(ValueError):
            parse_unit("12.5")
        with self.assertRaises(ValueError):
            parse_unit("Mi")

    def test_date_valid(self):
        self.assertEqual(parse_unit("2024-07-30"),
                         (datetime(2024, 7, 30).isoformat(), "date", None))
        self.assertEqual(parse_unit("30/07/2024"),
                         (datetime(2024, 7, 30).isoformat(), "date", None))
        self.assertEqual(parse_unit("30-07-2024"),
                         (datetime(2024, 7, 30).isoformat(), "date", None))
        self.assertEqual(parse_unit("2024/07/30"),
                         (datetime(2024, 7, 30).isoformat(), "date", None))
        self.assertEqual(parse_unit("2024.07.30"),
                         (datetime(2024, 7, 30).isoformat(), "date", None))
        self.assertEqual(parse_unit("30.07.2024"),
                         (datetime(2024, 7, 30).isoformat(), "date", None))
        self.assertEqual(parse_unit("2024-07-30T13:45:00"),
                         (datetime(2024, 7, 30, 13, 45, 0).isoformat(), "date",
                             None))

    def test_date_invalid(self):
        with self.assertRaises(ValueError):
            parse_unit("2025-03-99")
        with self.assertRaises(ValueError):
            parse_unit("31/31/2025")

    def test_invalid_completely(self):
        with self.assertRaises(ValueError):
            parse_unit("abc")
        with self.assertRaises(ValueError):
            parse_unit("!@#")

class TestActionUtils(unittest.TestCase):

    def test_cmd_valid(self):
        self.assertEqual(cmd("stat {}"), "cmd:stat {}",
            msg="cmd() should prefix command with 'cmd:'")

    def test_cmd_invalid_type(self):
        with self.assertRaises(TypeError) as cm:
            cmd(123)

        self.assertEqual(str(cm.exception), "cmd() expects a string, got int",
            msg="cmd() should reject non-string arguments")

    def test_resolve_cmd_with_named_parameters(self):
        action = "cmd:archive --level {lvl} {}"
        resolved = resolve_cmd_action(action, {"lvl": 3})

        self.assertEqual(resolved, "cmd:archive --level 3 '{}'",
            msg="Should substitute named parameters and protect {}")

    def test_resolve_cmd_without_parameters(self):
        action = "cmd:stat {}"
        resolved = resolve_cmd_action(action, None)

        self.assertEqual(resolved, "cmd:stat '{}'",
            msg="Should protect {} even when no parameters provided")

    def test_resolve_cmd_unresolved_placeholder(self):
        action = "cmd:archive --level {lvl} {}"

        with self.assertRaises(ValueError) as cm:
            resolve_cmd_action(action, {})

        self.assertIn("unresolved placeholders", str(cm.exception),
            msg="Should raise if placeholders remain unresolved")

    def test_resolve_cmd_empty_action(self):
        self.assertIsNone(resolve_cmd_action(None, {}),
                msg="None action should return None")

    def test_normalize_callable(self):
        def my_action():
            pass

        normalized = normalize_action(my_action)

        self.assertEqual(normalized, "py:my_action",
            msg="Callable should normalize to py:<function_name>")

    def test_normalize_lambda_forbidden(self):
        with self.assertRaises(ValueError):
            normalize_action(lambda x: x)

    def test_normalize_string_without_prefix(self):
        self.assertEqual(
            normalize_action("delete"),
            "common:delete",
            msg="String without prefix should become common:<action>"
        )

    def test_normalize_prefixed_string(self):
        action = normalize_action("common:delete")
        self.assertEqual(action, "common:delete")

    def test_normalize_invalid_type(self):
        with self.assertRaises(TypeError):
            normalize_action(42)

    def test_normalize_callable_without_name(self):
        class CallableObj:
            def __call__(self):
                pass

        obj = CallableObj()

        with self.assertRaises(ValueError):
            normalize_action(obj)

    def test_action_verb(self):
        # generic actions are exempted from parameter restrictions, and
        # the exemption lives here: "cmd:delete"/"py:delete" are a
        # command / a Python function named "delete", not the built-in
        self.assertIsNone(action_verb("cmd:rm -rf {}"),
                          msg="cmd: actions must be generic")
        self.assertIsNone(action_verb("cmd:delete"),
                          msg="a command named 'delete' must not be "
                              "classified as the built-in delete")
        self.assertIsNone(action_verb("py:module:func"),
                          msg="py: actions must be generic")
        self.assertIsNone(action_verb("py:delete"),
                          msg="a Python action named 'delete' must not be "
                              "classified as the built-in delete")
        self.assertIsNone(action_verb("py:log"),
                          msg="a Python action named 'log' must not be "
                              "classified as the built-in log")
        self.assertIsNone(action_verb(None),
                          msg="no action means no verb")
        self.assertIsNone(action_verb(""),
                          msg="empty action means no verb")

        self.assertEqual(action_verb("common:delete"), "delete",
                         msg="built-in delete verb must be extracted")
        self.assertEqual(action_verb("lustre:log"), "log",
                         msg="extension built-in verbs must be extracted")
        self.assertEqual(action_verb("common:custom"), "custom",
                         msg="unknown verbs are extracted and left "
                             "unrestricted")

class TestValidateActionParameters(unittest.TestCase):

    def test_delete_supported_parameters(self):
        parameters = {
            "remove_empty_parent": True,
            "remove_parents_below": "/archive",
            "count": 10,
        }

        validate_action_parameters("common:delete", parameters)

    def test_log_supported_parameters(self):
        parameters = {"format": "path=%P", "output": "/tmp/out.log",
                      "count": 4}

        validate_action_parameters("common:log", parameters)

    def test_delete_unsupported_parameter(self):
        with self.assertRaises(ValueError) as cm:
            validate_action_parameters("common:delete",
                                       {"format": "path=%P"})

        self.assertIn("does not support parameter(s): format",
                      str(cm.exception),
                      msg="delete should reject log parameters")
        self.assertIn("common:delete", str(cm.exception),
                      msg="error message should cite the action")

    def test_log_unsupported_parameter(self):
        with self.assertRaises(ValueError) as cm:
            validate_action_parameters("common:log",
                                       {"remove_empty_parent": True})

        self.assertIn("does not support parameter(s): remove_empty_parent",
                      str(cm.exception),
                      msg="log should reject delete parameters")

    def test_extension_builtin_action_validated(self):
        with self.assertRaises(ValueError) as cm:
            validate_action_parameters("lustre:delete", {"output": "/tmp/o"})

        self.assertIn("lustre:delete", str(cm.exception),
                      msg="extension built-in actions should be validated")

    def test_generic_cmd_action_not_restricted(self):
        validate_action_parameters("cmd:archive --level {lvl} {}",
                                   {"lvl": 3, "tag": "archive"})

        # pin the cmd: exemption: "cmd:delete" is a command named
        # "delete", so {"lvl"} must be accepted even though the
        # built-in delete would reject it -- if the exemption broke,
        # this would raise
        validate_action_parameters("cmd:delete", {"lvl": 3})

    def test_generic_py_action_not_restricted(self):
        # "py:delete" is a Python action whose function is named "delete",
        # not the built-in delete: arbitrary parameter names must be
        # accepted (the exemption is about names; values are still
        # checked separately)
        validate_action_parameters("py:delete", {"format": "path=%P"})

    def test_unknown_builtin_not_restricted(self):
        validate_action_parameters("common:custom", {"anything": 1})

    def test_none_action_not_restricted(self):
        validate_action_parameters(None, {"format": "path=%P"})
        validate_action_parameters("", {"format": "path=%P"})

    def test_no_parameters(self):
        validate_action_parameters("common:delete", {})
        validate_action_parameters("common:log", None)

    def test_owner_prefix_in_message(self):
        with self.assertRaises(ValueError) as cm:
            validate_action_parameters("common:delete", {"format": "path=%P"},
                                       owner="policy 'test_policy'")

        self.assertTrue(
            str(cm.exception).startswith("policy 'test_policy':"),
            msg="error message should be prefixed with the owner context"
        )

    def test_multiple_unsupported_parameters_sorted(self):
        with self.assertRaises(ValueError) as cm:
            validate_action_parameters("common:log",
                                       {"zz_last": 1, "aa_first": 2})

        self.assertIn("aa_first, zz_last", str(cm.exception),
                      msg="unsupported parameters should be sorted")

    def test_cmd_placeholder_value_types(self):
        # cmd: parameters are substituted as strings into the command
        # line: every type the engine can parse back is fine
        parameters = {
            "name": "archive",
            "level": 3,
            "ratio": 0.5,
            "dry_run": True,
            "nothing": None,
            "hosts": ["n1", "n2"],
            "order": ("a", "b"),
            "opts": {"deep": [1, "two", None]},
        }

        validate_action_parameters("cmd:archive --level {level} {}",
                                   parameters)

    def test_cmd_bytes_value_rejected(self):
        # bytes serialize as a tagged !!binary block scalar and the
        # cmd: substitution would inline their Python repr (b'...'):
        # reject them, asking for a (decoded) string
        with self.assertRaises(ValueError) as cm:
            validate_action_parameters("cmd:tool {data} {}",
                                       {"data": b"raw"})

        self.assertIn("parameter 'data'", str(cm.exception),
                      msg="error should name the offending parameter")
        self.assertIn("unsupported value type bytes", str(cm.exception),
                      msg="bytes must not be an accepted parameter type")

    def test_subclass_value_types_rejected(self):
        # IntEnum, OrderedDict and other subclasses pass isinstance
        # checks but cannot be dumped: PyYAML looks representers up by
        # exact type and raises "cannot represent an object"
        cases = [
            ("level", Level.LOW, "int"),
            ("opts", OrderedDict([("deep", True)]), "dict"),
            ("hosts", StringList(["n1"]), "list"),
        ]
        for name, value, base in cases:
            with self.assertRaises(ValueError) as cm:
                validate_action_parameters("cmd:tag {}", {name: value})

            self.assertIn(f"parameter '{name}'", str(cm.exception),
                          msg="error should name the offending parameter")
            self.assertIn(f"subclass of {base}", str(cm.exception),
                          msg="error should name the base type")
            self.assertIn(f"convert it to a plain {base}", str(cm.exception),
                          msg="error should tell how to fix the value")

    def test_shared_container_rejected(self):
        # yaml.safe_dump() emits YAML anchors/aliases for containers
        # used more than once, and the engine's parser supports none
        hosts = ["n1", "n2"]

        with self.assertRaises(ValueError) as cm:
            validate_action_parameters("cmd:tag {}",
                                       {"a": hosts, "b": hosts})

        self.assertIn("parameter 'b'", str(cm.exception),
                      msg="error should name the parameter reusing the "
                          "container")
        self.assertIn("used more than once", str(cm.exception),
                      msg="error should say the container is reused")

    def test_cyclic_container_rejected(self):
        # a self-referencing container would loop the validation (and
        # the dump) forever
        hosts = ["n1"]
        hosts.append(hosts)

        with self.assertRaises(ValueError) as cm:
            validate_action_parameters("cmd:tag {}", {"hosts": hosts})

        self.assertIn("parameter 'hosts'", str(cm.exception),
                      msg="error should name the parameter holding the cycle")
        self.assertIn("used more than once", str(cm.exception),
                      msg="error should reject the cycle")

    def test_independent_empty_tuples_accepted(self):
        # CPython shares a single object for all empty tuples, and
        # PyYAML's ignore_aliases() exempts it: two parameters holding
        # () dump as two independent empty sequences, without aliases,
        # so they must not be rejected as a shared container
        validate_action_parameters("cmd:tag {}", {"a": (), "b": ()})

    def test_python_action_string_parameters(self):
        # only strings are delivered to Python actions with their value
        # intact
        validate_action_parameters("py:archive", {
            "name": "archive",
            "path_format": "%p",
            "comment": "",
        })

    def test_python_action_subclass_str_rejected(self):
        # a str subclass is not a deliverable string either: the dump
        # would fail before the action ever runs
        with self.assertRaises(ValueError) as cm:
            validate_action_parameters("py:archive", {"tag": Tag.RED})

        self.assertIn("parameter 'tag'", str(cm.exception),
                      msg="error should name the offending parameter")
        self.assertIn("subclass of str", str(cm.exception),
                      msg="error should name the base type")

    def test_python_action_subclass_non_str_advice(self):
        # for Python actions, converting to the plain base type is not
        # enough (only strings are delivered): the error must advise a
        # string, not the plain base type
        with self.assertRaises(ValueError) as cm:
            validate_action_parameters("py:archive", {"level": Level.LOW})

        self.assertIn("subclass of int", str(cm.exception),
                      msg="error should name the base type")
        self.assertIn("convert it to str", str(cm.exception),
                      msg="the advice must match what Python actions "
                          "receive, not the plain base type")

    def test_python_action_int_parameter_rejected(self):
        # the engine parses ints as plain scalars (RBH_VT_STRING): the
        # callable would receive "365" instead of 365
        with self.assertRaises(ValueError) as cm:
            validate_action_parameters("py:archive",
                                       {"retention_days": 365})

        self.assertIn("parameter 'retention_days'", str(cm.exception),
                      msg="error should name the offending parameter")
        self.assertIn("as their string representation", str(cm.exception),
                      msg="error should explain the degradation")

    def test_python_action_bool_parameter_rejected(self):
        with self.assertRaises(ValueError) as cm:
            validate_action_parameters("py:archive", {"notify": True})

        self.assertIn("receive bool values as their string representation",
                      str(cm.exception),
                      msg="error should explain the degradation")

    def test_python_action_non_string_value_rejected(self):
        # bytes, lists, tuples, dicts and None are not delivered to
        # Python actions at all: the engine skips them at run time
        for value in (b"blob", ["a"], ("a",), {"a": 1}, None):
            with self.assertRaises(ValueError) as cm:
                validate_action_parameters("py:archive", {"opt": value})

            self.assertIn("cannot carry", str(cm.exception),
                          msg="error should say the value is not carried")
            self.assertIn("only strings are delivered", str(cm.exception),
                          msg="error should state what is delivered")

    def test_generic_unsupported_value_type(self):
        # datetime reaches the engine as a !!timestamp YAML tag, which
        # the C parser refuses
        with self.assertRaises(ValueError) as cm:
            validate_action_parameters("py:archive",
                                       {"when": datetime(2026, 1, 1)})

        self.assertIn("parameter 'when'", str(cm.exception),
                      msg="error should name the offending parameter")
        self.assertIn("cannot carry datetime", str(cm.exception),
                      msg="error should say the value type is not carried")

    def test_generic_unsupported_nested_value_type(self):
        with self.assertRaises(ValueError) as cm:
            validate_action_parameters(
                "cmd:tag {when} {}", {"opts": {"when": date(2026, 1, 1)}})

        self.assertIn("parameter 'opts.when'", str(cm.exception),
                      msg="nested parameters should be named by their path")

    def test_generic_set_rejected(self):
        with self.assertRaises(ValueError) as cm:
            validate_action_parameters("cmd:tag {}", {"tags": {"a", "b"}})

        self.assertIn("unsupported value type set", str(cm.exception),
                      msg="sets are dumped with a !!set tag and must be "
                          "rejected")

    def test_generic_non_string_parameter_name(self):
        with self.assertRaises(ValueError) as cm:
            validate_action_parameters("py:archive", {3: "x"})

        self.assertIn("parameter names must be plain strings",
                      str(cm.exception),
                      msg="non-string parameter names must be rejected")

    def test_subclass_parameter_name_rejected(self):
        # a str subclass cannot be dumped as a parameter name either
        with self.assertRaises(ValueError) as cm:
            validate_action_parameters("cmd:tag {}", {Tag.RED: "x"})

        self.assertIn("parameter names must be plain strings, got Tag",
                      str(cm.exception),
                      msg="str subclasses must be rejected as names")

    def test_builtin_non_string_parameter_name(self):
        # the built-in branch sorts and joins parameter names: a
        # non-string name must be rejected before that, with the same
        # error as the generic branch instead of a raw TypeError
        with self.assertRaises(ValueError) as cm:
            validate_action_parameters("common:delete", {3: "x"})

        self.assertIn("parameter names must be plain strings, got int",
                      str(cm.exception),
                      msg="non-string names must be rejected for built-in "
                          "actions too")

        # mixed names must not reach the sort either
        with self.assertRaises(ValueError) as cm:
            validate_action_parameters("common:delete",
                                       {"count": 1, 3: "x"})

        self.assertIn("parameter names must be plain strings",
                      str(cm.exception),
                      msg="mixed names must be rejected before the sort")

    def test_generic_non_string_mapping_key(self):
        with self.assertRaises(ValueError) as cm:
            validate_action_parameters("cmd:tag {opt} {}",
                                       {"opts": {3: "x"}})

        self.assertIn("mapping keys must be plain strings",
                      str(cm.exception),
                      msg="non-string nested mapping keys must be rejected")

    def test_subclass_mapping_key_rejected(self):
        # same exact-type rule for nested mapping keys
        with self.assertRaises(ValueError) as cm:
            validate_action_parameters("cmd:tag {opts} {}",
                                       {"opts": {Tag.RED: "x"}})

        self.assertIn("mapping keys must be plain strings, got Tag",
                      str(cm.exception),
                      msg="str subclasses must be rejected as mapping keys")

    def test_non_dict_parameters_rejected(self):
        with self.assertRaises(TypeError) as cm:
            validate_action_parameters("py:archive", "format=%P")

        self.assertIn("parameters must be a dict, got str",
                      str(cm.exception),
                      msg="non-dict parameters must raise a TypeError")

        # falsy values must not be silently replaced by an empty dict
        for parameters in ([], "", 0, False):
            with self.assertRaises(TypeError) as cm:
                validate_action_parameters("py:archive", parameters)

            self.assertIn(f"got {type(parameters).__name__}",
                          str(cm.exception),
                          msg="falsy non-dict parameters must be rejected")

    def test_non_dict_parameters_owner_prefix(self):
        with self.assertRaises(TypeError) as cm:
            validate_action_parameters("common:delete", [("format", "x")],
                                       owner="policy 'foo'")

        self.assertTrue(str(cm.exception).startswith("policy 'foo':"),
                        msg="the error should be prefixed with the owner "
                            "context")

    def test_subclass_parameters_dict_rejected(self):
        # a dict subclass passes the isinstance check but
        # yaml.safe_dump() cannot represent it: reject it at validation
        # time, instead of failing at conversion time with a raw
        # serialization error
        with self.assertRaises(ValueError) as cm:
            validate_action_parameters("cmd:tag {}",
                                       OrderedDict([("lvl", 3)]))

        self.assertIn("parameters must be a plain dict", str(cm.exception),
                      msg="error should require a plain dict")
        self.assertIn("OrderedDict", str(cm.exception),
                      msg="error should name the actual type")

    def test_subclass_parameters_dict_owner_prefix(self):
        with self.assertRaises(ValueError) as cm:
            validate_action_parameters("cmd:tag {}",
                                       OrderedDict(),
                                       owner="policy 'foo'")

        self.assertTrue(str(cm.exception).startswith("policy 'foo':"),
                        msg="the error should be prefixed with the owner "
                            "context")

if __name__ == "__main__":
    unittest.main(verbosity=2)
