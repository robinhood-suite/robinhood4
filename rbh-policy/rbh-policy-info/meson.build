# This file is part of RobinHood
# Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
#                    alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

# The python installation is detected by the parent directory
# (rbh-policy/meson.build).
install_data('rbh-policy-info.py',
  rename: 'rbh-policy-info',
  install_dir: get_option('bindir'),
  install_mode: ['rwxr-xr-x', 0, 0]
)

subdir('tests')
