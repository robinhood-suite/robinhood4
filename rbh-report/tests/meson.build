# This file is part of RobinHood
# Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
#                    alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

integration_tests = [
  'test_avg',
  'test_count',
  'test_filter',
  'test_group_by',
  'test_helper',
  'test_many_output',
  'test_max',
  'test_min',
  'test_multi_output',
  'test_output_format',
  'test_parsing',
  'test_plans',
  'test_range',
  'test_sum',
  'test_stats',
  'test_verbose',
]

foreach t: integration_tests
    e = find_program(t + '.bash')
    test(t, e, env: backend_path_env, suite: 'rbh-report',
         timeout: 120)
endforeach

if test_lustre
    integration_tests = ['test_lustre_filter']

    foreach t: integration_tests
        e = find_program(t + '.bash')
        test(t, e, env: backend_path_env, suite: ['rbh-report', 'lustre'],
             timeout: 120)
    endforeach
endif

test('test_alias', find_program('test_alias.bash'), env: backend_path_env,
     suite: 'rbh-report', timeout: 120, is_parallel: false)
