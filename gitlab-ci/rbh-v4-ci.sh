#!/bin/bash -e

# Load helper utilities
REPO_ROOT=$(git rev-parse --show-toplevel)
. $REPO_ROOT/gitlab-ci/utilities.sh

section_start "mongo_init" "MongoDB initialization for testing"
sudo ./gitlab-ci/rm_mongo.sh && sudo systemctl start mongod
section_end "mongo_init"

# ---------------------------------------------------------------------------
# Configuration
# ---------------------------------------------------------------------------

# Meson feature options, disabled unless a flag enables them. This mirrors
# meson_options.txt ('mongo' keeps its meson default).
declare -A options=(
    [acl]=disabled
    [ldiskfs]=disabled
    [lustre]=disabled
    [man]=disabled
    [mfu]=disabled
    [mpi]=disabled
    [s3]=disabled
    [selinux]=disabled
    [sqlite]=disabled
)

# Meson test suites to run for each test component, in order. A component
# that is absent from this table simply runs its own suite. Conventions on
# sub-suite names:
#   *-unit     the unit tests, skipped by --no-unit
#   *-parallel run with '--num-processes 4', one test per MDT (see
#              rbh-fsevents/tests/lustre/meson.build)
declare -A suites=(
    [librobinhood]='librobinhood-unit'
    [rbh-fsevents]='rbh-fsevents-parallel rbh-fsevents-serial rbh-fsevents-unit'
)

# Every test component, for --ci and --all-commands.
all_components=(
    rbh-sync
    rbh-find
    rbh-fsevents
    rbh-report
    rbh-info
    retention
    rbh-undelete
    rbh-gc
    rbh-policy
    rbh-update-path
    rbh-stats
)

# Test components to run, in order; librobinhood's unit tests first.
components=(librobinhood)
declare -A seen=([librobinhood]=1)

# ---------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------

function add_component
{
    local component

    for component in "$@"; do
        if [ -z "${seen[$component]+x}" ]; then
            seen[$component]=1
            components+=("$component")
        fi
    done
}

function enable_option
{
    local option

    for option in "$@"; do
        options[$option]=enabled
    done
}

function option_enabled
{
    [ "${options[$1]}" == "enabled" ]
}

# ---------------------------------------------------------------------------
# Environment setup
# ---------------------------------------------------------------------------

function lustre_setup
{
    if lfs --version && ! df /mnt/lustre | grep lustre; then
        section_start "lustre_setup" "Setup of the Lustre environment"
        sudo ./gitlab-ci/setup_lustre.sh &
        wait $!
        section_end "lustre_setup"
    fi

    if ! pgrep -x lhsmtool_posix > /dev/null; then
        local LUSTRE_ROOT=/mnt/lustre
        section_start "copytool_setup" "Starting the POSIX copytool for Lustre"
        sudo lhsmtool_posix -q --daemon --hsm-root /mnt/hsm --archive=1 $LUSTRE_ROOT

        trap -- "sudo pkill lhsmtool_posix" EXIT
        section_end "copytool_setup"
    fi
}

function s3_setup
{
    unset http_proxy
    unset https_proxy

    section_start "s3_setup" "Setup of the S3 environment"
    if ! sudo systemctl status minio; then
        sudo mkdir -p /usr/certs
        certgen -host "127.0.0.1"
        sudo mv private.key /usr/certs/private.key
        sudo mv public.crt /usr/certs/public.crt
        sudo systemctl start minio
    fi
    section_end "s3_setup"
}

# ---------------------------------------------------------------------------
# Build
# ---------------------------------------------------------------------------

function setup_and_compile_meson_builddir
{
    local option
    local meson_opts=()

    for option in "${!options[@]}"; do
        meson_opts+=("-D$option=${options[$option]}")
    done

    section_start "meson_setup" "Setup of the sources"
    if [ "$libasan" == "true" ]; then
        meson setup -Db_sanitize=address,undefined -Db_coverage=true \
                    "${meson_opts[@]}" --prefix="/usr" builddir
        ninja -C builddir scan-build
    else
        meson setup -Dbuildtype=debugoptimized "${meson_opts[@]}" \
                    --prefix="/usr" builddir
    fi
    section_end "meson_setup"

    cd builddir

    if [ "$no_compile" != "true" ]; then
        section_start "meson_compile" "Compilation of the sources"
        meson compile
        section_end "meson_compile"
    fi

    if [ "$rpm" == "true" ]; then
        meson compile rpm
    fi
}

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------

# Run one meson test suite under sudo, loading the MPI module when the mpi
# option is enabled.
# run_suite <suite> [extra meson-test arguments]
function run_suite
{
    local suite="$1"
    shift
    local args=(--no-rebuild "--suite=$suite" "$@")

    section_start "${suite}_tests" "Running '$suite' tests" "false"
    if option_enabled mpi; then
        # '_' is bash -c's dummy $0, the command to run is "$@".
        sudo -E bash -c 'source /etc/profile.d/modules.sh
                          module load mpi/openmpi-x86_64
                          exec "$@"' _ meson test "${args[@]}"
    else
        sudo -E meson test "${args[@]}"
    fi

    local rc=$?
    section_end "${suite}_tests"
    return $rc
}

# Run every suite of a test component, stopping at the first failure.
# run_tests <component>
function run_tests
{
    local component="$1"
    local suite
    local extra

    if option_enabled sqlite; then
        export RBH_TEST_DB=sqlite
    fi

    for suite in ${suites[$component]:-$component}; do
        # --no-unit skips the unit tests of every component
        if [ "$no_unit" == "true" ] && [[ "$suite" == *-unit ]]; then
            continue
        fi

        extra=()
        if [[ "$suite" == *-parallel ]]; then
            extra+=(--num-processes 4)
        fi

        if ! run_suite "$suite" "${extra[@]}"; then
            cat meson-logs/testlog.txt
            exit 1
        fi
    done
}

# ---------------------------------------------------------------------------
# Argument parsing
# ---------------------------------------------------------------------------

while [ $# -gt 0 ]; do
    case "$1" in
        # Features: --<name> enables the matching meson option.
        --acl)     enable_option acl ;;
        --ldiskfs)
            lustre_setup
            enable_option ldiskfs
            ;;
        --lustre)
            lustre_setup
            enable_option lustre
            ;;
        --man)     enable_option man ;;
        --mfu)     enable_option mfu ;;
        --mpi)     enable_option mpi ;;
        --s3)
            s3_setup
            enable_option s3
            ;;
        --selinux) enable_option selinux ;;
        --sqlite)  enable_option sqlite ;;

        # Test components: --<name> adds the matching test suite.
        --sync)        add_component rbh-sync ;;
        --find)        add_component rbh-find ;;
        --fsevents)    add_component rbh-fsevents ;;
        --report)      add_component rbh-report ;;
        --info)        add_component rbh-info ;;
        --retention)   add_component retention ;;
        --gc)          add_component rbh-gc ;;
        --policy)      add_component rbh-policy ;;
        --stats)       add_component rbh-stats ;;
        --undelete)    add_component rbh-undelete ;;
        --update-path) add_component rbh-update-path ;;

        # Test every component with every option.
        --ci)
            s3_setup
            lustre_setup
            enable_option ldiskfs lustre man mfu mpi s3 selinux acl
            add_component "${all_components[@]}"
            ;;
        --all-commands)
            add_component "${all_components[@]}"
            ;;

        # Modes.
        --install)    install=true ;;
        --no-test)    no_test=true ;;
        --no-unit)    no_unit=true ;;
        --no-compile) no_compile=true ;;
        --libasan)    libasan=true ;;
        --rpm)        rpm=true ;;
        --posix)
            # A POSIX-only build simply keeps every feature disabled.
            ;;
        *)
            echo "invalid command '$1' given, exiting"
            exit 1
            ;;
    esac

    shift
done

# ---------------------------------------------------------------------------
# Main
# ---------------------------------------------------------------------------

setup_and_compile_meson_builddir

if [ "$no_test" != "true" ]; then
    for component in "${components[@]}"; do
        run_tests "$component"
    done
fi

if [ "$install" == "true" ]; then
    sudo meson install
fi
