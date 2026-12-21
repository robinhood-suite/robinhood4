# This file is part of RobinHood
# Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
#                    alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

build_lib_path = meson.build_root() / 'librobinhood' / 'src'
tests_src = meson.source_root() / 'rbh-policy' / 'rbh-policy-info' / 'tests'
rbh_policy_src = meson.source_root() / 'rbh-policy'

backend_path_env.prepend('PYTHONPATH', rbh_policy_src)
backend_path_env.set('BUILD_LIB_PATH', build_lib_path)

tests = [
    'test_info',
    'test_info_validation'
]
foreach t : tests
  test(
    t,
    python,
    args: [tests_src / (t + '.py')],
    suite: 'rbh-policy',
    env: backend_path_env
  )
endforeach
