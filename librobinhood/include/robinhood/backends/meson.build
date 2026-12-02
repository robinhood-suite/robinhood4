# This file is part of RobinHood
# Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
#                    alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

# Posix backend

librbh_posix_conf = configuration_data()

librbh_posix_conf.set('RBH_POSIX_BACKEND_MAJOR', 1)
librbh_posix_conf.set('RBH_POSIX_BACKEND_MINOR', 0)
librbh_posix_conf.set('RBH_POSIX_BACKEND_RELEASE', 0)

librbh_posix_version = '@0@.@1@.@2@'.format(
    librbh_posix_conf.get('RBH_POSIX_BACKEND_MAJOR'),
    librbh_posix_conf.get('RBH_POSIX_BACKEND_MINOR'),
    librbh_posix_conf.get('RBH_POSIX_BACKEND_RELEASE')
)

librbh_posix_h = configure_file(input: 'posix.h.in', output: 'posix.h',
                                configuration: librbh_posix_conf)

install_headers(librbh_posix_h, subdir: 'robinhood/backends')

install_headers('posix_extension.h', subdir: 'robinhood/backends')

# Posix FTS extension plugin

librbh_fts_conf = configuration_data()

librbh_fts_conf.set('RBH_FTS_PLUGIN_MAJOR', 1)
librbh_fts_conf.set('RBH_FTS_PLUGIN_MINOR', 0)
librbh_fts_conf.set('RBH_FTS_PLUGIN_RELEASE', 0)

librbh_fts_version = '@0@.@1@.@2@'.format(
    librbh_fts_conf.get('RBH_FTS_PLUGIN_MAJOR'),
    librbh_fts_conf.get('RBH_FTS_PLUGIN_MINOR'),
    librbh_fts_conf.get('RBH_FTS_PLUGIN_RELEASE')
)

librbh_fts_h = configure_file(input: 'fts.h.in', output: 'fts.h',
                              configuration: librbh_fts_conf)

install_headers(librbh_fts_h, subdir: 'robinhood/backends')

# Mongo backend

librbh_mongo_conf = configuration_data()

librbh_mongo_conf.set('RBH_MONGO_BACKEND_MAJOR', 1)
librbh_mongo_conf.set('RBH_MONGO_BACKEND_MINOR', 0)
librbh_mongo_conf.set('RBH_MONGO_BACKEND_RELEASE', 0)

librbh_mongo_version = '@0@.@1@.@2@'.format(
    librbh_mongo_conf.get('RBH_MONGO_BACKEND_MAJOR'),
    librbh_mongo_conf.get('RBH_MONGO_BACKEND_MINOR'),
    librbh_mongo_conf.get('RBH_MONGO_BACKEND_RELEASE')
)

librbh_mongo_h = configure_file(input: 'mongo.h.in', output: 'mongo.h',
                                configuration: librbh_mongo_conf)

install_headers(librbh_mongo_h, subdir: 'robinhood/backends')

# SQLite backend

librbh_sqlite_conf = configuration_data()
librbh_sqlite_conf.set('RBH_SQLITE_BACKEND_MAJOR', 1)
librbh_sqlite_conf.set('RBH_SQLITE_BACKEND_MINOR', 0)
librbh_sqlite_conf.set('RBH_SQLITE_BACKEND_RELEASE', 0)

librbh_sqlite_version = '@0@.@1@.@2@'.format(
    librbh_sqlite_conf.get('RBH_SQLITE_BACKEND_MAJOR'),
    librbh_sqlite_conf.get('RBH_SQLITE_BACKEND_MINOR'),
    librbh_sqlite_conf.get('RBH_SQLITE_BACKEND_RELEASE')
)

librbh_sqlite_h = configure_file(input: 'sqlite.h.in', output: 'sqlite.h',
                                 configuration: librbh_sqlite_conf)

# Lustre backend
#
# The header is always generated: rbh-fsevents can be built without the
# lustre option, but still needs RBH_LUSTRE_BACKEND_NAME to build the name
# of the extension's plugin it loads at runtime with rbh_plugin_import(),
# and enum rbh_lustre_enrich_flags for its unconditionally compiled lustre
# enricher. It is only installed with the Lustre extension's development
# files though, as it is of no use where the extension itself is not
# installed.

librbh_lustre_conf = configuration_data()

librbh_lustre_conf.set('RBH_LUSTRE_BACKEND_MAJOR', 1)
librbh_lustre_conf.set('RBH_LUSTRE_BACKEND_MINOR', 0)
librbh_lustre_conf.set('RBH_LUSTRE_BACKEND_RELEASE', 0)

librbh_lustre_version = '@0@.@1@.@2@'.format(
    librbh_lustre_conf.get('RBH_LUSTRE_BACKEND_MAJOR'),
    librbh_lustre_conf.get('RBH_LUSTRE_BACKEND_MINOR'),
    librbh_lustre_conf.get('RBH_LUSTRE_BACKEND_RELEASE')
)

librbh_lustre_h = configure_file(input: 'lustre.h.in', output: 'lustre.h',
                                 configuration: librbh_lustre_conf)

if get_option('lustre').enabled()
    install_headers(librbh_lustre_h, subdir: 'robinhood/backends')
endif

if get_option('ldiskfs').enabled()
    librbh_ldiskfs_conf = configuration_data()

    librbh_ldiskfs_conf.set('RBH_LDISKFS_BACKEND_MAJOR', 1)
    librbh_ldiskfs_conf.set('RBH_LDISKFS_BACKEND_MINOR', 0)
    librbh_ldiskfs_conf.set('RBH_LDISKFS_BACKEND_RELEASE', 0)

    librbh_ldiskfs_version = '@0@.@1@.@2@'.format(
            librbh_ldiskfs_conf.get('RBH_LDISKFS_BACKEND_MAJOR'),
            librbh_ldiskfs_conf.get('RBH_LDISKFS_BACKEND_MINOR'),
            librbh_ldiskfs_conf.get('RBH_LDISKFS_BACKEND_RELEASE')
            )

    librbh_ldiskfs_h = configure_file(input: 'ldiskfs.h.in',
            output: 'ldiskfs.h',
            configuration: librbh_ldiskfs_conf)

    install_headers(librbh_ldiskfs_h, subdir: 'robinhood/backends')
endif

# S3 backend
if get_option('s3').enabled()
    librbh_s3_conf = configuration_data()

    librbh_s3_conf.set('RBH_S3_BACKEND_MAJOR', 0)
    librbh_s3_conf.set('RBH_S3_BACKEND_MINOR', 0)
    librbh_s3_conf.set('RBH_S3_BACKEND_RELEASE', 0)

    librbh_s3_version = '@0@.@1@.@2@'.format(
        librbh_s3_conf.get('RBH_S3_BACKEND_MAJOR'),
        librbh_s3_conf.get('RBH_S3_BACKEND_MINOR'),
        librbh_s3_conf.get('RBH_S3_BACKEND_RELEASE')
    )

    librbh_s3_h = configure_file(input: 's3.h.in', output: 's3.h',
                                     configuration: librbh_s3_conf)

    install_headers(librbh_s3_h, subdir: 'robinhood/backends')

    # S3 MPI extension plugin

    if get_option('mpi').enabled()
        librbh_s3_mpi_conf = configuration_data()

        librbh_s3_mpi_conf.set('RBH_S3_MPI_PLUGIN_MAJOR', 1)
        librbh_s3_mpi_conf.set('RBH_S3_MPI_PLUGIN_MINOR', 0)
        librbh_s3_mpi_conf.set('RBH_S3_MPI_PLUGIN_RELEASE', 0)

        librbh_s3_mpi_version = '@0@.@1@.@2@'.format(
            librbh_s3_mpi_conf.get('RBH_S3_MPI_PLUGIN_MAJOR'),
            librbh_s3_mpi_conf.get('RBH_S3_MPI_PLUGIN_MINOR'),
            librbh_s3_mpi_conf.get('RBH_S3_MPI_PLUGIN_RELEASE')
            )

        librbh_s3_mpi_h = configure_file(input: 's3_mpi.h.in',
                                         output: 's3_mpi.h',
                                         configuration: librbh_s3_mpi_conf)

        install_headers(librbh_s3_mpi_h, subdir: 'robinhood/backends')
    endif
endif

librbh_retention_conf = configuration_data()

librbh_retention_conf.set('RBH_RETENTION_PLUGIN_MAJOR', 0)
librbh_retention_conf.set('RBH_RETENTION_PLUGIN_MINOR', 0)
librbh_retention_conf.set('RBH_RETENTION_PLUGIN_RELEASE', 0)

librbh_retention_version = '@0@.@1@.@2@'.format(
    librbh_retention_conf.get('RBH_RETENTION_PLUGIN_MAJOR'),
    librbh_retention_conf.get('RBH_RETENTION_PLUGIN_MINOR'),
    librbh_retention_conf.get('RBH_RETENTION_PLUGIN_RELEASE')
)

librbh_retention_h = configure_file(input: 'retention.h.in',
                                    output: 'retention.h',
                                    configuration: librbh_retention_conf)

install_headers(librbh_retention_h, subdir: 'robinhood/backends')


librbh_sparse_conf = configuration_data()

librbh_sparse_conf.set('RBH_SPARSE_PLUGIN_MAJOR', 0)
librbh_sparse_conf.set('RBH_SPARSE_PLUGIN_MINOR', 0)
librbh_sparse_conf.set('RBH_SPARSE_PLUGIN_RELEASE', 0)

librbh_sparse_version = '@0@.@1@.@2@'.format(
    librbh_sparse_conf.get('RBH_SPARSE_PLUGIN_MAJOR'),
    librbh_sparse_conf.get('RBH_SPARSE_PLUGIN_MINOR'),
    librbh_sparse_conf.get('RBH_SPARSE_PLUGIN_RELEASE')
)

librbh_sparse_h = configure_file(input: 'sparse.h.in',
                                 output: 'sparse.h',
                                 configuration: librbh_sparse_conf)

install_headers(librbh_sparse_h, subdir: 'robinhood/backends')


#SELinux POSIX extension plugin
if get_option('selinux').enabled()
    librbh_selinux_conf = configuration_data()

    librbh_selinux_conf.set('RBH_SELINUX_PLUGIN_MAJOR', 0)
    librbh_selinux_conf.set('RBH_SELINUX_PLUGIN_MINOR', 0)
    librbh_selinux_conf.set('RBH_SELINUX_PLUGIN_RELEASE', 0)

    librbh_selinux_version = '@0@.@1@.@2@'.format(
        librbh_selinux_conf.get('RBH_SELINUX_PLUGIN_MAJOR'),
        librbh_selinux_conf.get('RBH_SELINUX_PLUGIN_MINOR'),
        librbh_selinux_conf.get('RBH_SELINUX_PLUGIN_RELEASE')
    )

    librbh_selinux_h = configure_file(input: 'selinux.h.in',
                                      output: 'selinux.h',
                                      configuration: librbh_selinux_conf)

    install_headers(librbh_selinux_h, subdir: 'robinhood/backends')
endif


# ACL POSIX extension plugin
if get_option('acl').enabled()
    librbh_acl_conf = configuration_data()

    librbh_acl_conf.set('RBH_ACL_PLUGIN_MAJOR', 0)
    librbh_acl_conf.set('RBH_ACL_PLUGIN_MINOR', 0)
    librbh_acl_conf.set('RBH_ACL_PLUGIN_RELEASE', 0)

    librbh_acl_version = '@0@.@1@.@2@'.format(
        librbh_acl_conf.get('RBH_ACL_PLUGIN_MAJOR'),
        librbh_acl_conf.get('RBH_ACL_PLUGIN_MINOR'),
        librbh_acl_conf.get('RBH_ACL_PLUGIN_RELEASE')
    )

    librbh_acl_h = configure_file(input: 'acl.h.in',
                                  output: 'acl.h',
                                  configuration: librbh_acl_conf)

    install_headers(librbh_acl_h, subdir: 'robinhood/backends')
endif


# Posix MPIFileUtils extension plugin

if get_option('mfu').enabled()
    librbh_mfu_conf = configuration_data()

    librbh_mfu_conf.set('RBH_MFU_PLUGIN_MAJOR', 1)
    librbh_mfu_conf.set('RBH_MFU_PLUGIN_MINOR', 0)
    librbh_mfu_conf.set('RBH_MFU_PLUGIN_RELEASE', 0)

    librbh_mfu_version = '@0@.@1@.@2@'.format(
        librbh_mfu_conf.get('RBH_MFU_PLUGIN_MAJOR'),
        librbh_mfu_conf.get('RBH_MFU_PLUGIN_MINOR'),
        librbh_mfu_conf.get('RBH_MFU_PLUGIN_RELEASE')
    )

    librbh_mfu_h = configure_file(input: 'mfu.h.in',
                                  output: 'mfu.h',
                                  configuration: librbh_mfu_conf)

    install_headers(librbh_mfu_h, subdir: 'robinhood/backends')

    # MPI-FILE backend

    librbh_mpi_file_conf = configuration_data()

    librbh_mpi_file_conf.set('RBH_MPI_FILE_BACKEND_MAJOR', 0)
    librbh_mpi_file_conf.set('RBH_MPI_FILE_BACKEND_MINOR', 0)
    librbh_mpi_file_conf.set('RBH_MPI_FILE_BACKEND_RELEASE', 0)

    librbh_mpi_file_version = '@0@.@1@.@2@'.format(
        librbh_mpi_file_conf.get('RBH_MPI_FILE_BACKEND_MAJOR'),
        librbh_mpi_file_conf.get('RBH_MPI_FILE_BACKEND_MINOR'),
        librbh_mpi_file_conf.get('RBH_MPI_FILE_BACKEND_RELEASE')
    )

    librbh_mpi_file_h = configure_file(input: 'mpi_file.h.in',
                                       output: 'mpi_file.h',
                                       configuration: librbh_mpi_file_conf)

    install_headers(librbh_mpi_file_h, subdir: 'robinhood/backends')
endif
