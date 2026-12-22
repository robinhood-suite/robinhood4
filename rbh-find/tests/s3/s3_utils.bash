#!/usr/bin/env bash

# This file is part of RobinHood
# Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
#                    alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

# Configure mc through the environment rather than 'mc alias set', so that
# parallel test scripts do not write to a shared configuration file.
minio_setup()
{
    export MC_INSECURE=1
    export MC_HOST_local="https://minioadmin:minioadmin@127.0.0.1:9000"
}
