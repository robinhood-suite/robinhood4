# This file is part of the rbh-fsevents
# Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
#                    alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

if not test_lustre
    subdir_done()
endif

# Each of these tests claims an MDT of the test filesystem (see
# lustre_utils.bash) and runs entirely on it, so they can run in parallel, at
# most one test per MDT. To avoid the tests queueing on each other's MDTs,
# which would skew their reported durations, run them with '--num-processes'
# equal to the number of MDTs of the test filesystem:
#
#     meson test --suite rbh-fsevents-parallel --num-processes <nb_mdts>
#
# The timeout is larger than the usual one as tests may wait for an MDT to
# free up when more tests run concurrently than there are MDTs.
parallel_integration_tests = ['test_create_close', 'test_mkdir',
                              'test_hardlink', 'test_mknod', 'test_unlink',
                              'test_rmdir', 'test_rename', 'test_hsm',
                              'test_trunc', 'test_layout', 'test_flrw',
                              'test_resync', 'test_setxattr',
                              'acceptance-dedup', 'acknowledgement',
                              'dump_changelog', 'misc_options', 'test_alias',
                              'test_backend_source', 'test_max_changelog',
                              'test_ack', 'test_project_id', 'test_stats',
                              'test_sparse']

if test_selinux
    parallel_integration_tests += ['test_selinux']
endif

if test_acl
    parallel_integration_tests += ['test_acl']
endif

foreach t: parallel_integration_tests
    e = find_program(t + '.bash')
    test(t, e, is_parallel: true, env: backend_path_env,
         suite: ['rbh-fsevents', 'rbh-fsevents-parallel', 'lustre'],
         timeout: 600)
endforeach

# These tests cannot run at the same time as the others and run one at a
# time: they either operate on several MDTs at once, and thus claim every
# MDT of the filesystem ('test_mdt_claim' only claims two, to check that
# concurrent claims cannot get the same one), or, like 'test_retention',
# move the system clock to make entries look expired, which would skew
# the duration reported for the tests running at the same time.
#
#     meson test --suite rbh-fsevents-serial
#
# In a combined 'meson test' run, they first wait for the parallel tests to
# release their MDTs, hence the larger timeout.
serial_integration_tests = ['test_mdt_claim', 'test_retention',
                            'test_symlink', 'test_migrate',
                            'acceptance', 'acceptance_workers',
                            'test_starting_idx']

foreach t: serial_integration_tests
    e = find_program(t + '.bash')
    test(t, e, is_parallel: false, env: backend_path_env,
         suite: ['rbh-fsevents', 'rbh-fsevents-serial', 'lustre'],
         timeout: 1800)
endforeach
