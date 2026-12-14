# This file is part of RobinHood
# Copyright (C) 2023 Commissariat a l'energie atomique et aux energies
#                    alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

subdir('unit')
subdir('lustre')

# The Lustre extension of the POSIX backend is loaded by rbh-fsevents at
# runtime: check that rbh-fsevents reports a clean error when it cannot be
# loaded. No Lustre filesystem is involved, but the test does not interfere
# with the others, so it joins the parallel suite.
e = find_program('test_missing_lustre_ext.bash')
test('test_missing_lustre_ext', e, env: backend_path_env,
     suite: ['rbh-fsevents', 'rbh-fsevents-parallel'])
