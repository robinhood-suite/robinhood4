# This file is part of RobinHood
# Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
#            alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

python = import('python').find_installation()

tests_src = meson.source_root()/'retention'/'update-retention'/'tests'

tests = [
  'test_update_retention'
]

foreach t: tests
    e = find_program(t + '.bash')
    test(t, e, is_parallel: false, env: backend_path_env,
         suite: 'retention', timeout: 120)
endforeach
