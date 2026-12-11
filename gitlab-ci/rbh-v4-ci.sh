#!/bin/bash

set -xe

sudo ./gitlab-ci/rm_mongo.sh && sudo systemctl start mongod

commands=("librobinhood")

options=(
    "-Dacl=disabled"
    "-Dldiskfs=disabled"
    "-Dlustre=disabled"
    "-Dman=disabled"
    "-Dmfu=disabled"
    "-Dmpi=disabled"
    "-Ds3=disabled"
    "-Dselinux=disabled"
    "-Dsqlite=disabled"
)

function add_to_commands
{
    set +x
    local found="false"

    for command in "$@"; do
        for i in "${!commands[@]}"; do
            if [[ ${commands[$i]} == "$command" ]]; then
                found=true
                break
            fi
        done

        if [ $found == "false" ]; then
            commands+=("$command")
        fi
    done
    set -x
}

function add_to_options
{
    set +x
    local found="false"

    for option in "$@"; do
        for i in "${!options[@]}"; do
            if [[ ${options[$i]} == *"$option"* ]]; then
                options[$i]="-D${option}=enabled"
                break
            fi
        done
    done
    set -x
}

function is_option_enabled
{
    set +x
    local found="false"
    local option="$1"

    for i in "${!options[@]}"; do
        if [[ ${options[$i]} == *"${option}=enabled"* ]]; then
            echo "true"
            set -x
            return 0
        fi
    done

    echo "false"
    set -x
}

function lustre_setup
{
    if lfs --version && ! df /mnt/lustre | grep lustre; then
        sudo ./gitlab-ci/setup_lustre.sh &
        wait $!
    fi

    if ! pgrep -x lhsmtool_posix > /dev/null; then
        local LUSTRE_ROOT=/mnt/lustre
        sudo lhsmtool_posix -q --daemon --hsm-root /mnt/hsm --archive=1 $LUSTRE_ROOT

        trap -- "sudo pkill lhsmtool_posix" EXIT
    fi
}

function s3_setup
{
    unset http_proxy
    unset https_proxy

    if ! sudo systemctl status minio; then
        sudo mkdir -p /usr/certs
        certgen -host "127.0.0.1"
        sudo mv private.key /usr/certs/private.key
        sudo mv public.crt /usr/certs/public.crt
        sudo systemctl start minio
    fi
}

function setup_and_compile_meson_builddir
{
    set -x
    if [ "$libasan" == "true" ]; then
        meson setup -Db_sanitize=address,undefined -Db_coverage=true ${options[@]} --prefix="/usr" builddir
        ninja -C builddir scan-build
    else
        meson setup ${options[@]} --prefix="/usr" builddir
    fi

    cd builddir
    meson compile
    #ninja

    if [ "rpm$rpm_found" == "rpmtrue" ]; then
        meson compile rpm
    fi
}

function exec_tests
{
    local command="$1"
    set -x

    if [ "$sqlite_found" == "true" ]; then
        export RBH_TEST_DB=sqlite
    fi

    set +e
    if [ "$(is_option_enabled "mpi")" == "true" ]; then
        if [ "$1" == "rbh-fsevents" ]; then
            set -e
            sudo -E bash -c 'source /etc/profile.d/modules.sh; module load mpi/openmpi-x86_64; meson test --no-rebuild --suite=rbh-fsevents-parallel --num-processes 4'
            sudo -E bash -c 'source /etc/profile.d/modules.sh; module load mpi/openmpi-x86_64; meson test --no-rebuild --suite=rbh-fsevents-serial'
            sudo -E bash -c 'source /etc/profile.d/modules.sh; module load mpi/openmpi-x86_64; meson test --no-rebuild --suite=rbh-fsevents'
            set +e
        else
            sudo -E bash -c 'source /etc/profile.d/modules.sh; module load mpi/openmpi-x86_64; meson test --no-rebuild --suite='"$1"
        fi
    else
        if [ "$1" == "rbh-fsevents" ]; then
            set -e
            sudo -E meson test --no-rebuild --suite rbh-fsevents-parallel --num-processes 4
            sudo -E meson test --no-rebuild --suite rbh-fsevents-serial
            sudo -E meson test --no-rebuild --suite rbh-fsevents
            set +e
        else
            sudo -E meson test --no-rebuild --suite="$1"
        fi
    fi
    local rc=$?
    set -e

    if (( $rc != 0 )); then
        cat meson-logs/testlog.txt
    fi

    return $rc
}

while :
do
    case "$1" in
        --ci)
            s3_setup
            lustre_setup
            add_to_commands "rbh-sync" "rbh-find" "rbh-fsevents" "rbh-report" \
                            "rbh-info" "retention" "rbh-undelete" "rbh-gc" \
                            "rbh-policy" "rbh-update-path" "rbh-stats"
            add_to_options "ldiskfs" "lustre" "man" "mfu" "mpi" "s3" "selinux" "acl"
            ;;
        --man)
            add_to_options "man"
            ;;
        --mfu)
            add_to_options "mfu"
            ;;
        --mpi)
            add_to_options "mpi"
            ;;
        --s3)
            s3_setup
            add_to_options "s3"
            ;;
        --selinux)
            add_to_options "selinux"
            ;;
        --acl)
            add_to_options "acl"
            ;;
        --sqlite)
            add_to_options "sqlite"
            ;;
        --install)
            install=true
            ;;
        --no-test)
            notest=true
            ;;
        --sync)
            add_to_commands "rbh-sync"
            ;;
        --find)
            add_to_commands "rbh-find"
            ;;
        --info)
            add_to_commands "rbh-info"
            ;;
        --retention)
            add_to_commands "retention"
            ;;
        --fsevents)
            add_to_commands "rbh-fsevents"
            ;;
        --gc)
            add_to_commands "rbh-gc"
            ;;
        --stats)
            add_to_commands "rbh-stats"
            ;;
        --policy)
            add_to_commands "rbh-policy"
            ;;
        --report)
            add_to_commands "rbh-report"
            ;;
        --undelete)
            add_to_commands "rbh-undelete"
            ;;
        --update-path)
            add_to_commands "rbh-update-path"
            ;;
        --lustre)
            lustre_setup
            add_to_options "lustre"
            ;;
        --ldiskfs)
            lustre_setup
            add_to_options "ldiskfs"
            ;;
        --libasan)
            libasan=true
            ;;
        --rpm)
            rpm_found=true
            ;;
        --all-commands)
            add_to_commands "rbh-sync" "rbh-find" "rbh-fsevents" "rbh-report" \
                            "rbh-info" "retention" "rbh-undelete" "rbh-gc" \
                            "rbh-policy" "rbh-update-path" "rbh-stats"
            ;;
        --posix)
            # No need to add any option or commands
            ;;
        *)
            if [ ! -z "$1" ]; then
                echo "invalid command '$1' given, exiting"
                exit 1
            fi
            break
            ;;
    esac

    shift
done

setup_and_compile_meson_builddir

if [ "$notest" != "true" ]; then
    for command in ${commands[@]}; do
        exec_tests $command
    done
fi

if [ "$install" == "true" ]; then
    sudo meson install
fi
