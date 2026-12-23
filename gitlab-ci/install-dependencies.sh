#!/bin/sh -e

# Load helper utilities
REPO_ROOT=$(git rev-parse --show-toplevel)
. $REPO_ROOT/gitlab-ci/utilities.sh

export http_proxy=$HTTP_PROXY_ADDR
export https_proxy=$HTTP_PROXY_ADDR

dependencies=(attr
              bc
              bzip2-devel
              check
              check-devel
              clang-analyzer
              cmake
              cppcheck
              doxygen
              environment-modules
              epel-release
              gcc
              gdb
              git
              glib2
              glib2-devel
              jansson
              jansson-devel
              libarchive
              libasan
              libatomic
              libattr
              libattr-devel
              libcmocka
              libcmocka-devel
              libmongocrypt
              libmongocrypt-devel
              libubsan
              libuuid
              libuuid-devel
              libyaml
              libyaml-devel
              lsof
              make
              meson
              miniyaml
              miniyaml-devel
              mongo-c-driver
              mongo-c-driver-devel
              mongo-c-driver-libs
              mongodb
              ninja-build
              npm
              openssl-devel
              pmix
              python3-sphinx
              python39
              python39-devel
              python39-rpm-macros
              python39-yaml
              rpmdevtools
              valgrind
              vim)

section_start "install_base_deps" "Installation of all basic dependencies"
dnf install -y ${dependencies[@]}
section_end "install_base_deps"
dependencies=()

add_ldiskfs_deps()
{
    dependencies+=(lustre-devel e2fsprogs-devel e2fsprogs-libs
                   lustre-osd-ldiskfs-mount kmod-lustre-osd-ldiskfs)
}

add_lustre_deps()
{
    dependencies+=("kernel-devel-$(uname -r)" "kernel-headers-$(uname -r)"
                   lustre lustre-devel lustre-tests
                   kmod-lustre kmod-lustre-tests)
}

add_mfu_deps()
{
    dependencies+=(mpifileutils libmfu libmfu-devel)
}

add_mpi_deps()
{
    dependencies+=(openmpi openmpi-devel)
}

install_minio_s3_deps()
{
    section_start "minio_s3_deps" "Installation of MinIO/S3 dependencies"

    set -e
    ./gitlab-ci/install_minio.sh
    ./gitlab-ci/install_s3.sh
    set +e

    section_end "minio_s3_deps"
}

set_selinux_config()
{
    set -x
    sed -i "s/^SELINUX=.*/SELINUX=permissive/" /etc/selinux/config
    sed -i "s/^SELINUXTYPE=.*/SELINUXTYPE=mls/" /etc/selinux/config
    sudo reboot
    set +x
}

while :
do
    case "$1" in
        --ci)
            add_ldiskfs_deps
            add_lustre_deps
            add_mfu_deps
            add_mpi_deps
            install_minio_s3_deps
            ;;
        --acl)
            echo "No dependency required for ACL"
            ;;
        --ldiskfs)
            add_ldiskfs_deps
            ;;
        --lustre)
            add_lustre_deps
            ;;
        --mfu)
            add_mfu_deps
            ;;
        --mpi)
            add_mpi_deps
            ;;
        --s3)
            install_minio_s3_deps
            ;;
        --selinux)
            set_selinux_config
            reboot_required=true
            ;;
        *)
            break
            ;;
    esac

    shift
done

if (( ${#dependencies[@]} != 0 )); then
    section_start "install_added_deps" \
        "Installation of all added dependencies"
    dnf install -y ${dependencies[@]}
    section_end "install_added_deps"
fi

rm /usr/bin/python3
ln -s /usr/bin/python3.9 /usr/bin/python3

if [ "$reboot_required" == "true" ]; then
    reboot --reboot
fi
