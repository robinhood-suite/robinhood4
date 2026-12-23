#!/usr/bin/env python3
# This file is part of RobinHood
# Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
#            alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

import os
import tempfile
import shutil
from datetime import datetime
from pathlib import Path
import unittest
from unittest import mock

from rbhpolicy.config.config_loader import load_config, \
        CONFIG_DIR as ORIGINAL_CONFIG_DIR
from rbhpolicy.config.fileclass import declare_fileclass
from rbhpolicy.config.policy import Policy, Rule, declare_policy, \
        rbh_policies
from rbhpolicy.config.triggers.triggers import MirrorUserFileCount
import rbhpolicy.config.entities as entities
from importlib import import_module

class ConfigLoaderTests(unittest.TestCase):
    def setUp(self):
        self.temp_dir = tempfile.mkdtemp()
        self.test_config_dir = os.path.join(self.temp_dir, "robinhood4.d")
        os.makedirs(self.test_config_dir)

        self.config_loader = import_module('rbhpolicy.config.config_loader')
        self.config_loader.CONFIG_DIR = self.test_config_dir

    def tearDown(self):
        shutil.rmtree(self.temp_dir)
        self.config_loader.CONFIG_DIR = ORIGINAL_CONFIG_DIR

    def create_file(self, path, content):
        Path(path).parent.mkdir(parents=True, exist_ok=True)
        with open(path, "w") as f:
            f.write(content)

    def test_file_config(self):
        self.create_file(
            os.path.join(self.test_config_dir, "fs_file.py"),
            'VAR = "rbh"\n'
            'def hello():\n    return "Hello file"\n'
        )
        mod = self.config_loader.load_config("fs_file")
        self.assertEqual(mod.VAR, "rbh", msg="VAR should be 'rbh' after loading "
                         "fs_file.py")
        self.assertEqual(mod.hello(), "Hello file", msg="hello() should return "
                         "'Hello file' after loading fs_file.py")

    def test_file_config_missing(self):
        with self.assertRaises(FileNotFoundError, msg="Expected "
                "FileNotFoundError when loading non-existent config 'fs_missing'"
                ):
            self.config_loader.load_config("fs_missing")

    def test_absolute_path(self):
        abs_path = os.path.join(self.temp_dir, "fs2")
        self.create_file(abs_path + ".py",
                'X = 42\ndef hello(): return "hello"\n')
        mod = self.config_loader.load_config(abs_path)
        self.assertEqual(mod.X, 42, msg="X should be 42 after loading fs2.py "
                "via absolute path")
        self.assertEqual(mod.hello(), "hello", msg="hello() should return "
                "'hello' after loading fs2.py via absolute path")

    def test_absolute_path_missing(self):
        abs_path = os.path.join(self.temp_dir, "fs_missing")
        with self.assertRaises(FileNotFoundError, msg="Expected "
                "FileNotFoundError when loading missing absolute path config"):
            self.config_loader.load_config(abs_path)

    def test_relative_path_rejected(self):
        with self.assertRaises(ValueError, msg="Expected ValueError when "
                "loading config with relative path 'tmp/fs3'"):
            self.config_loader.load_config("tmp/fs3")

    def test_import_from_subdirectory(self):
        sub_path = os.path.join(self.test_config_dir, "fs_sub", "submodule.py")
        self.create_file(sub_path,
                'SUBVAR = "subvalue"\ndef subhello(): return "subhello"\n')

        main_path = os.path.join(self.test_config_dir, "fs_import.py")
        self.create_file(main_path, 'from fs_sub import submodule\n'
                                    'VAR = submodule.SUBVAR\n'
                                    'def hello(): return submodule.subhello()\n')

        mod = self.config_loader.load_config("fs_import")
        self.assertEqual(mod.VAR, "subvalue",
                msg="VAR should reflect submodule.SUBVAR")
        self.assertEqual(mod.hello(), "subhello",
                msg="hello() should return submodule.subhello()")

    def test_import_from_sibling_module(self):
        shared_path = os.path.join(self.test_config_dir, "shared.py")
        self.create_file(shared_path,
                         'SHARED = 123\ndef shared_func(): return "shared ok"\n')

        fs_path = os.path.join(self.test_config_dir, "fs1.py")
        self.create_file(fs_path, 'import shared\n'
                                  'VAR = shared.SHARED\n'
                                  'def hello(): return shared.shared_func()\n')

        mod = self.config_loader.load_config("fs1")
        self.assertEqual(mod.VAR, 123, msg="VAR should reflect shared.SHARED")
        self.assertEqual(mod.hello(), "shared ok",
                msg="hello() should return shared.shared_func()")

    def test_deep_cascading_imports(self):
        fileclass2_path = os.path.join(self.test_config_dir, "subdir2",
                                       "fileclass2.py")
        self.create_file(fileclass2_path,
                         'VAL2 = "deep"\n'
                         'def func2(): return "from fileclass2"\n')

        fileclass_path = os.path.join(self.test_config_dir, "subdir",
                                      "fileclass.py")
        self.create_file(fileclass_path,
                         'from subdir2 import fileclass2\n'
                         'VAL1 = fileclass2.VAL2\n'
                         'def func1(): return fileclass2.func2()\n')

        fs3_path = os.path.join(self.test_config_dir, "fs3.py")
        self.create_file(fs3_path,
                         'from subdir import fileclass\n'
                         'VAR = fileclass.VAL1\n'
                         'def hello(): return fileclass.func1()\n')

        mod = self.config_loader.load_config("fs3")
        self.assertEqual(mod.VAR, "deep",
                         msg="VAR should reflect fileclass2.VAL2")
        self.assertEqual(mod.hello(), "from fileclass2",
                         msg="hello() should return fileclass2.func2()")

    def test_invalid_fileclass_name(self):
        with self.assertRaisesRegex(TypeError,
                "FileClass name must be a string") as cm:
            declare_fileclass(name=123, target=None)
        self.assertEqual(str(cm.exception), "FileClass name must be a string, "
                "got int", msg="Should raise exact error for invalid FileClass "
                "name type")

    def test_invalid_fileclass_condition(self):
        with self.assertRaisesRegex(TypeError,
                "FileClass condition must be a LogicalCondition instance") as cm:
            declare_fileclass(name="Invalid", target="not_a_condition")
        self.assertEqual(str(cm.exception), "FileClass condition must be a "
                "LogicalCondition instance, got str",
                msg="Should raise exact error for invalid FileClass condition "
                "type")


    def test_invalid_policy_name(self):
        with self.assertRaisesRegex(TypeError,
                "Policy name must be a string") as cm:
            declare_policy(name=123, target=None, action=None, trigger=None)
        self.assertEqual(str(cm.exception),
                "Policy name must be a string, got int",
                msg="Should raise exact error for invalid Policy name type")

    def test_invalid_policy_target(self):
        with self.assertRaisesRegex(TypeError,
                "Policy target must be a LogicalCondition instance") as cm:
            declare_policy(name="InvalidPolicy", target="not_a_condition",
                    action=None, trigger=None)
        self.assertEqual(str(cm.exception),
            "Policy target must be a LogicalCondition instance, got str",
            msg="Should raise exact error for invalid Policy target type")

    def test_incompatible_policy_parameters(self):
        # Parameters that do not match the action are a configuration
        # error: the policy engine must reject them instead of silently
        # dropping them.
        with self.assertRaises(ValueError) as ctx:
            declare_policy(
                name="InvalidParamsPolicy",
                target=entities.User == "root",
                action="common:delete",
                trigger=None,
                parameters={"format": "path=%P"})

        self.assertIn("policy 'InvalidParamsPolicy'", str(ctx.exception),
                      msg="error should cite the policy name")
        self.assertIn("does not support parameter(s): format",
                      str(ctx.exception),
                      msg="error should cite the unsupported parameter")
        self.assertNotIn("InvalidParamsPolicy", rbh_policies)

    def test_incompatible_rule_parameters(self):
        with self.assertRaises(ValueError) as ctx:
            Rule(name="invalid_params_rule",
                 condition=entities.User == "root",
                 action="common:delete",
                 parameters={"format": "path=%P"})

        self.assertIn("rule 'invalid_params_rule'", str(ctx.exception),
                      msg="error should cite the rule name")
        self.assertIn("does not support parameter(s): format",
                      str(ctx.exception),
                      msg="error should cite the unsupported parameter")

    def test_compatible_parameters_accepted(self):
        # Building a policy with parameters matching its action must not
        # raise (no filter is built here, hence no backend call)
        policy = Policy("ValidParamsPolicy", entities.User == "root",
                        action="common:delete", trigger=None,
                        parameters={"remove_empty_parent": True,
                                    "remove_parents_below": "/archive",
                                    "count": 10})

        self.assertEqual(policy.parameters["remove_empty_parent"], True)

        rule = Rule(name="valid_params_rule",
                    condition=entities.User == "root",
                    action="common:log",
                    parameters={"format": "path=%P", "count": 4})

        self.assertEqual(rule.parameters["format"], "path=%P")

    def test_generic_action_arbitrary_parameters(self):
        # cmd: and py: actions take arbitrary parameters (placeholders,
        # keyword arguments): none of them should be rejected
        policy = Policy("CmdParamsPolicy", entities.User == "root",
                        action="cmd:archive --level {lvl} {}",
                        trigger=None,
                        parameters={"lvl": 3, "tag": "archive"})

        self.assertEqual(policy.parameters["lvl"], 3)

    def test_untransportable_generic_parameter(self):
        # a parameter value the C engine cannot parse back (e.g. datetime,
        # dumped with a !!timestamp tag) must be rejected when the
        # configuration is loaded, not reach the engine at run time
        def archive(path, **kwargs):
            return 0

        with self.assertRaises(ValueError) as ctx:
            Policy("FaultyTypePolicy", entities.User == "root",
                   action=archive, trigger=None,
                   parameters={"when": datetime(2026, 1, 1)})

        self.assertIn("policy 'FaultyTypePolicy'", str(ctx.exception),
                      msg="error should cite the policy name")
        self.assertIn("cannot carry datetime", str(ctx.exception),
                      msg="error should say the value type is not carried")

    def test_python_action_numeric_parameter(self):
        # Python actions receive int/float/bool parameters as their
        # string representation: reject them at load time so the
        # callable never sees a degraded value
        def archive(path, **kwargs):
            return 0

        with self.assertRaises(ValueError) as ctx:
            Policy("NumericParamPolicy", entities.User == "root",
                   action=archive, trigger=None,
                   parameters={"retention_days": 365})

        self.assertIn("policy 'NumericParamPolicy'", str(ctx.exception),
                      msg="error should cite the policy name")
        self.assertIn("as their string representation", str(ctx.exception),
                      msg="error should explain the degradation")

    def test_non_dict_policy_parameters(self):
        # parameters must be a dict before anything iterates it
        with self.assertRaises(TypeError) as ctx:
            Policy("BadParamsPolicy", entities.User == "root",
                   action="common:log", trigger=None,
                   parameters="format=%P")

        self.assertIn("policy 'BadParamsPolicy'", str(ctx.exception),
                      msg="error should cite the policy name")
        self.assertIn("parameters must be a dict, got str",
                      str(ctx.exception),
                      msg="error should name the offending type")

    def test_non_dict_rule_parameters(self):
        with self.assertRaises(TypeError) as ctx:
            Rule(name="bad_params_rule",
                 condition=entities.User == "root",
                 action="common:log",
                 parameters=["format"])

        self.assertIn("rule 'bad_params_rule'", str(ctx.exception),
                      msg="error should cite the rule name")
        self.assertIn("parameters must be a dict, got list",
                      str(ctx.exception),
                      msg="error should name the offending type")

    def test_non_dict_cmd_action_parameters(self):
        # validation must run before cmd: placeholder resolution: the
        # substitution iterates parameters and used to crash with a
        # raw AttributeError on non-dict values
        with self.assertRaises(TypeError) as ctx:
            Policy("BadCmdParamsPolicy", entities.User == "root",
                   action="cmd:stat {lvl} {}", trigger=None,
                   parameters="lvl=3")

        self.assertIn("policy 'BadCmdParamsPolicy'", str(ctx.exception),
                      msg="error should cite the policy name")
        self.assertIn("parameters must be a dict, got str",
                      str(ctx.exception),
                      msg="error should name the offending type")

        # falsy non-dict values must be rejected too, not silently
        # emptied
        with self.assertRaises(TypeError) as ctx:
            Rule(name="bad_cmd_params_rule",
                 condition=entities.User == "root",
                 action="cmd:stat {lvl} {}",
                 parameters=[])

        self.assertIn("rule 'bad_cmd_params_rule'", str(ctx.exception),
                      msg="error should cite the rule name")
        self.assertIn("parameters must be a dict, got list",
                      str(ctx.exception),
                      msg="error should name the offending type")

    def test_unbuildable_policy_target(self):
        # A filter that fails to build (NULL) would match every entry,
        # so declare_policy must refuse to register the policy.
        with mock.patch("rbhpolicy.config.cpython.build_filter",
                        return_value=None):
            with self.assertRaises(ValueError) as ctx:
                declare_policy(
                    name="FaultyPolicy",
                    target=entities.Size > "100MB",
                    action="common:log",
                    trigger=None)

        self.assertIn("FaultyPolicy", str(ctx.exception))
        self.assertNotIn("FaultyPolicy", rbh_policies)

    def test_unbuildable_rule_condition(self):
        condition = entities.Size > "100MB"
        rule = Rule(name="faulty_rule", condition=condition)
        # the rule's own condition is the one that fails to build,
        # whichever order declare_policy builds the filters in
        with mock.patch("rbhpolicy.config.cpython.build_filter",
                        return_value=mock.sentinel.filter), \
                mock.patch.object(condition, "to_filter",
                                  return_value=None):
            with self.assertRaises(ValueError) as ctx:
                declare_policy(
                    name="FaultyPolicy",
                    target=entities.User == "root",
                    action="common:log",
                    trigger=None,
                    rules=[rule])

        self.assertIn("FaultyPolicy", str(ctx.exception))
        self.assertIn("faulty_rule", str(ctx.exception))
        self.assertNotIn("FaultyPolicy", rbh_policies)

    def test_unbuildable_single_rule_condition(self):
        condition = entities.Size > "100MB"
        rule = Rule(name="faulty_rule", condition=condition)
        # the rule's own condition is the one that fails to build,
        # whichever order declare_policy builds the filters in
        with mock.patch("rbhpolicy.config.cpython.build_filter",
                        return_value=mock.sentinel.filter), \
                mock.patch.object(condition, "to_filter",
                                  return_value=None):
            with self.assertRaises(ValueError) as ctx:
                declare_policy(
                    name="FaultyPolicy",
                    target=entities.User == "root",
                    action="common:log",
                    trigger=None,
                    rules=rule)

        self.assertIn("FaultyPolicy", str(ctx.exception))
        self.assertIn("faulty_rule", str(ctx.exception))
        self.assertNotIn("FaultyPolicy", rbh_policies)

    def test_unbuildable_composite_target(self):
        # a composite whose second leaf fails to build must not register
        # either: the C combinators would wrap the NULL leaf into a
        # filter that matches (almost) everything
        with mock.patch("rbhpolicy.config.cpython.build_filter",
                        side_effect=[mock.sentinel.filter, None]):
            with self.assertRaises(ValueError) as ctx:
                declare_policy(
                    name="FaultyPolicy",
                    target=(entities.UID == 0) & (entities.GID == 0),
                    action="common:log",
                    trigger=None)

        self.assertIn("FaultyPolicy", str(ctx.exception))
        self.assertNotIn("FaultyPolicy", rbh_policies)

    def test_unbuildable_selector_condition(self):
        # the failure is keyed to the failing selector's own predicate,
        # not to the position of the mock call: without the guard, a
        # failed selector would fold a NULL leaf into the OR (matching
        # everything) or be silently dropped
        with mock.patch("rbhpolicy.config.cpython.build_filter",
                        side_effect=lambda param: None
                        if param == ["-user", "bob"]
                        else mock.sentinel.filter):
            with self.assertRaises(ValueError) as ctx:
                MirrorUserFileCount(["alice", "bob"])

        self.assertIn("MirrorUserFileCount", str(ctx.exception))
        self.assertIn("bob", str(ctx.exception))

    def test_unbuildable_file_only_filter(self):
        # without the guard, a failed file-only filter would silently
        # drop the files-only restriction of the trigger
        with mock.patch("rbhpolicy.config.cpython.build_filter",
                        side_effect=lambda param: None
                        if param == ["-type", "f"]
                        else mock.sentinel.filter):
            with self.assertRaises(ValueError) as ctx:
                MirrorUserFileCount(["alice"])

        self.assertIn("MirrorUserFileCount", str(ctx.exception))
        self.assertIn("file-only", str(ctx.exception))

if __name__ == "__main__":
    unittest.main(verbosity=2)
