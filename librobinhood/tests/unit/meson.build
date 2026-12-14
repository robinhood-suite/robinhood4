# This file is part of RobinHood
# Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
#                    alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

if not check.found()
    subdir_done()
endif

glib_dep = dependency('glib-2.0')

foreach t: ['check_backend', 'check_filter', 'check_fsentry',
            'check_fsevent', 'check_hashmap', 'check_id', 'check_itertools',
            'check_list', 'check_lu_fid', 'check_plugin', 'check_policyengine',
            'check_queue', 'check_ring', 'check_ringr', 'check_sstack',
            'check_stack', 'check_statx', 'check_uri', 'check_utils',
            'check_value']
    test(t,
         executable(t, t + '.c',
                    dependencies: [check, miniyaml, glib_dep ],
                    link_with: [librobinhood],
                    include_directories: rbh_include,
                    c_args: '-DHAVE_CONFIG_H'),
         env: backend_path_env,
         suite: ['librobinhood', 'librobinhood-unit', 'unit'])
endforeach

foreach t: ['check_posix']
    test(t,
         executable(t, t + '.c',
                    dependencies: [check, miniyaml],
                    link_with: [librobinhood, librbh_posix],
                    include_directories: rbh_include,
                    c_args: '-DHAVE_CONFIG_H'),
         env: backend_path_env,
         suite: ['librobinhood', 'librobinhood-unit', 'unit'])
endforeach

foreach t: ['check_timeout']
    test(t,
         executable(t, t + '.c',
                    dependencies: [check, miniyaml, libmongoc, libbson],
                    link_with: [librobinhood, librbh_mongo],
                    include_directories: [rbh_include,
                        include_directories('../../src/plugins/mongo')],
                    c_args: '-DHAVE_CONFIG_H'),
         env: backend_path_env,
         suite: ['librobinhood', 'librobinhood-unit', 'unit'])
endforeach

foreach t: ['check_retention']
    test(t,
         executable(t, t + '.c',
                    dependencies: [check],
                    link_with: [
                        librobinhood,
                        librbh_posix,
                        librbh_posix_retention_ext
                    ],
                    include_directories: rbh_include,
                    c_args: '-DHAVE_CONFIG_H'),
         env: backend_path_env,
         suite: ['librobinhood', 'librobinhood-unit', 'unit'])
endforeach

foreach t: ['check_sparse']
    test(t,
         executable(t, t + '.c',
                    dependencies: [check],
                    link_with: [
                        librobinhood,
                        librbh_posix,
                        librbh_posix_sparse_ext
                    ],
                    include_directories: rbh_include,
                    c_args: '-DHAVE_CONFIG_H'),
         env: backend_path_env,
         suite: ['librobinhood', 'librobinhood-unit', 'unit'])
endforeach

if test_selinux
    foreach t: ['check_selinux']
        test(t,
             executable(t, t + '.c',
                        dependencies: [check],
                        link_with: [
                            librobinhood,
                            librbh_posix,
                            librbh_posix_selinux_ext
                        ],
                        include_directories: rbh_include,
                        c_args: '-DHAVE_CONFIG_H'),
             env: backend_path_env,
             suite: ['librobinhood', 'librobinhood-unit', 'unit'])
    endforeach
endif

if test_acl
    foreach t: ['check_acl']
        test(t,
             executable(t, t + '.c',
                        dependencies: [check],
                        link_with: [
                            librobinhood,
                            librbh_posix,
                            librbh_posix_acl_ext
                        ],
                        include_directories: rbh_include,
                        c_args: '-DHAVE_CONFIG_H'),
             env: backend_path_env,
             suite: ['librobinhood', 'librobinhood-unit', 'unit'])
    endforeach
endif

if test_lustre
    foreach t: ['check_lustre']
        test(t,
             executable(t, t + '.c',
                        dependencies: [check, miniyaml],
                        link_with: [librobinhood, librbh_posix],
                        include_directories: rbh_include,
                        c_args: '-DHAVE_CONFIG_H'),
            env: backend_path_env,
            suite: ['librobinhood', 'librobinhood-unit', 'unit'])
    endforeach
endif

bash = find_program('bash', disabler: true, required: false)

if test_mfu
    backend_path_env.prepend('CK_FORK', 'no')
    backend_path_env.prepend('RBH_CONFIG_PATH',
        meson.current_source_dir() + '/../../../utils/tests/test_config.yaml')
    builddir = meson.current_build_dir()

    foreach t: ['check_mfu']
    test(t,
         executable(t, t + '.c',
                    dependencies: [check, miniyaml],
                    link_with: [
                        librobinhood,
                        librbh_posix,
                    ],
                    include_directories: rbh_include,
                    c_args: '-DHAVE_CONFIG_H'),
         env: backend_path_env,
         suite: ['librobinhood', 'librobinhood-unit', 'unit'])
    endforeach

    foreach t: ['check_posix_mpi']
        executable(t, t + '.c',
            dependencies: [check, miniyaml],
            link_with: [librobinhood, librbh_posix],
            include_directories: rbh_include,
            c_args: '-DHAVE_CONFIG_H')
        test(t, bash,
             args: [files(t + '.sh'), builddir],
             depends: [librbh_posix],
             env: backend_path_env,
             suite: ['librobinhood', 'librobinhood-unit', 'unit'])
    endforeach

    if test_lustre
        foreach t: ['check_lustre_mpi']
            executable(t, t + '.c',
                       dependencies: [check, miniyaml],
                       link_with: [librobinhood, librbh_posix],
                       include_directories: rbh_include,
                       c_args: '-DHAVE_CONFIG_H')
            test(t, bash,
                 args: [files(t + '.sh'), builddir],
                 depends: [librbh_posix],
                 env: backend_path_env,
                 suite: ['librobinhood', 'librobinhood-unit', 'unit'])
        endforeach
    endif
endif
