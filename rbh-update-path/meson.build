# This file is part of RobinHood
# Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
#                    alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

include_dirs = include_directories('include')

glib_dep = dependency('glib-2.0')

executable(
    'rbh-update-path',
    sources: [
        'rbh-update-path.c',
        'src/utils.c',
        'src/children.c',
        'src/entry.c',
    ],
    dependencies: [librobinhood_dep, glib_dep],
    include_directories: include_dirs,
    install: true,
)

subdir('tests')
