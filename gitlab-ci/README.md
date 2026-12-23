<!--
This file is part of RobinHood
Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
                   alternatives

SPDX-License-Identifier: LGPL-3.0-or-later
-->

# RobinHood 4 CI

The RobinHood 4 test jobs build and test the project in virtual machines that
provide the kernel facilities and services the test suites need. The pipeline
is defined in `.gitlab-ci.yml` at the repository root; this directory holds
the scripts those machines run to install dependencies, start the test
services and drive the suites.

## Pipeline overview

Merge requests run an AI code review, the `simple` backend matrix and `RPM
Generation` at the same time. When every matrix job passes, `full` builds all
features together; once the packages are generated, `RPM Tests` installs them
and runs the component suites against the installed commands. A failed merge
request pipeline also gets an AI diagnosis of its failed jobs. Manual
pipelines run the same test and RPM jobs on demand and can trigger the GitHub
mirror. Pushes to `main` only mirror the branch; feature branches are tested
through their merge request.

All the jobs use a VM based on the Ocean-8.10 DNF repositories available over
at https://harbor-forge.ccc.ocre.cea.fr/ocean/repos/8.10/.

```mermaid
flowchart LR
    MR(["merge request"]) --> REVIEW["review: AI code review"]
    MR --> SIMPLE["simple: backend matrix (8 VMs)"]
    SIMPLE --> FULL["full: Ocean-8.10 CI"]
    MR --> RPMGEN["rpm: RPM Generation"]
    RPMGEN --> RPMTEST["rpm: RPM Tests"]
    MR -.->|pipeline fails| DIAG[".post: AI failure diagnosis"]
    MAIN(["push to main"]) --> SYNC["sync: mirror to GitHub"]
    WEB(["manual pipeline"]) --> SIMPLE
    WEB --> RPMGEN
    WEB --> SYNC
```

## What is tested

### Simple backend matrix

`Simple backend tests` builds the project once per matrix entry, each on its
own VM. `rbh-v4-ci.sh` starts from a minimal Meson configuration (every
optional feature disabled, MongoDB always built), enables only the options of
the entry, and runs the suites of every component (`--all-commands`). One
feature configuration per job keeps failures attributable to that feature,
lets the eight jobs run in parallel, and keeps each job focused.

| Matrix entry | Meson features enabled | What it validates |
| --- | --- | --- |
| `--posix` | none | Baseline POSIX backend and MongoDB path of every component suite, without optional plugins. |
| `--acl` | `-Dacl=enabled` | POSIX ACL enricher, filters, printf and sync tests using `getfacl`/`setfacl`. |
| `--mpi` | `-Dmpi=enabled` | MPI support in `librobinhood` and the suites compiling and passing with OpenMPI linked. |
| `--mpi --mfu` | `-Dmpi=enabled -Dmfu=enabled` | MPI File Utils iterators and the `posix-mpi`, `sparse-mpi` and `mpi-file` backends, launched through `mpirun`. |
| `--s3` | `-Ds3=enabled` | S3 backend and filters against the local MinIO server over TLS. |
| `--s3 --mpi` | `-Ds3=enabled -Dmpi=enabled` | S3 MPI iterator plugin (`s3-mpi` backend) and its sync test. |
| `--lustre` | `-Dlustre=enabled` | Lustre plugin, enrichers, HSM state, changelog ingestion, undelete and Lustre-specific policy/report/stats/update-path tests on the mounted test filesystem. |
| `--lustre --ldiskfs` | `-Dlustre=enabled -Dldiskfs=enabled` | LDISKFS backend reading the Lustre test MDT devices (for example `/dev/mapper/mds1_flakey`), alongside the Lustre plugin. |

Paired options correspond to features exercised together: MPI File Utils
builds on MPI, LDISKFS reads the Lustre test environment's devices, and the
S3+MPI entry builds and tests the S3 MPI iterator. The plain MPI entry checks
that MPI support builds and passes the suites on its own; MPI-specific test
suites are registered with MFU or S3 MPI.

SELinux is not in the matrix yet: its tests require switching the VM to the
MLS policy, as done by `install-dependencies.sh --selinux`, which ends with a
reboot that a job cannot perform. It will be added once the runner can boot
prebuilt VM images. `Ocean-8.10 CI` already enables the SELinux extension in
its build; Meson registers the SELinux integration tests only when the VM
boots with SELinux active.

The SQLite backend is available through `--sqlite` in `rbh-v4-ci.sh` and
`RBH_TEST_DB=sqlite`, but is not built or tested by the pipeline: all CI jobs
use MongoDB.

### Full integration job

`Ocean-8.10 CI` runs after the simple matrix. It first installs the complete
dependency set (`install-dependencies.sh --ci`); then `rbh-v4-ci.sh --ci`
mounts the Lustre test filesystem, starts MinIO, builds with ldiskfs, lustre,
man, mfu, mpi, s3, selinux and acl enabled, and runs every component suite.
It is the only job that builds all features at once, exercises the full
build and test environment on the Ocean 8.10 VM image, and generates the man
pages with Sphinx. It catches interactions between features that the
isolated matrix entries cannot see.

### RPM jobs

The `rpm` stage validates the packaging recipe and the installed packages:

* `RPM Generation` installs the MPI, MFU, Lustre and LDISKFS dependencies and
  runs `rbh-v4-ci.sh --no-test --rpm --acl --mpi --mfu --lustre --ldiskfs`.
  The build enables ACL, MPI, MFU, Lustre and LDISKFS (MongoDB keeps its
  default), compiles the tree, then builds the RPMs with `meson compile rpm`;
  `--no-test` stops before running any suite. S3 is left out of the RPM flow
  because its AWS SDK dependency is built from source by `install_s3.sh`
  instead of being available as a distribution package; S3 coverage comes
  from the backend matrix and the full job. The RPMs are published as
  artifacts under `rpms/` for one day.
* `RPM Tests` installs those RPMs with `dnf install -y rpms/*.rpm`, makes the
  OpenMPI `libmfu` directory visible through `ldconfig` (the test environment
  overrides `LD_LIBRARY_PATH`), and runs the component suites against the
  installed commands:
  `rbh-v4-ci.sh --acl --mpi --mfu --lustre --ldiskfs --sync --find --fsevents
  --report --info --stats --retention --gc --undelete --update-path --no-unit
  --no-compile`.
  `--no-compile` configures the Meson build directory and registers the
  tests, but skips compilation so the test scripts fall back to the binaries
  and plugins installed by the RPMs. `--no-unit` skips every `*-unit` suite:
  unit test binaries link against the source tree and are not shipped in the
  packages. `rbh-policy` is not part of this run because its tests load
  `librobinhood` and the tools from the build directory rather than from the
  installed packages.

### Suites and scheduling

When testing a fresh build, `rbh-v4-ci.sh` configures and builds the tree
once, then runs the test suites one component at a time with `meson test`
according to a per-component suite plan: `librobinhood` runs
`librobinhood-unit`, and `rbh-fsevents` runs `rbh-fsevents-parallel`,
`rbh-fsevents-serial` and `rbh-fsevents-unit` in that order; every other
component runs its own suite. Every test therefore runs once. Suites whose
name ends in `-parallel` run with `--num-processes 4`, one test per MDT, and
`--no-unit` skips the `*-unit` suites (used by `RPM Tests`).

Running the components separately is deliberate: the Lustre tests of different
components share the same test filesystem, so entries created by one
component's tests appear in the changelog read by an `rbh-fsevents` test, and
the `test_stats` tests of the different components rotate the same journal
tag. Separating them keeps those side effects from making tests interfere with
each other.

Meson registers a feature's tests only when the option is enabled and the
runtime support is detected: Lustre tests when a Lustre mount is present, MFU
tests when `mpirun` is usable, S3 tests when the AWS SDK is found, ACL tests
when `getfacl`/`setfacl` exist, SELinux tests when SELinux is active. The
suites cover:

| Suite | What its tests exercise |
| --- | --- |
| `librobinhood` | Unit tests (`librobinhood-unit`) of the core library (backends, filters, fsentry, fsevents, hash maps, ID/hash, iterators, lists, LU FID, plugin loading, policy engine, queues/rings/stacks, statx, URI, values), plus extension unit tests when the feature is enabled. |
| `rbh-sync` | Synchronization from POSIX, sparse, ACL, SELinux, Lustre, LDISKFS, S3 and MPI backends into the database; database tests; MPI variants under `mpirun`. |
| `rbh-find` | Queries, filters, projections, printf and actions over POSIX, MongoDB, S3, Lustre, retention, sparse, ACL, SELinux and MPI File Utils backends. |
| `rbh-fsevents` | Lustre changelog ingestion with enrichment (`rbh-fsevents-parallel` and `rbh-fsevents-serial`), unit tests (`rbh-fsevents-unit`) and the missing-Lustre-extension error path (in the parallel suite). |
| `rbh-report` | Reports, aggregates, output formats, filters, plans, aliases and Lustre-specific filters. |
| `rbh-info` | Backend information for POSIX, database, MPI File Utils, Lustre and S3 backends. |
| `rbh-stats` | Statistics for find, sync, report, GC and fsevents, including Lustre-specific counters. |
| `retention` | Retention tooling (`rbh-retention`) and the update-retention Python tool. |
| `rbh-undelete` | Undelete from Lustre changelogs/HSM (registered when Lustre is enabled). |
| `rbh-gc` | Garbage collection of database entries. |
| `rbh-policy` | Policy engine Python tests (conditions, file classes, config, actions, utilities, embedded CPython), including Lustre action tests. |
| `rbh-update-path` | Path update tests (registered when Lustre is enabled). |

The `rbh-fsevents` Lustre tests are split because they share the filesystem's
MDTs:

* `rbh-fsevents-parallel` tests claim one MDT each (an exclusive lock on a
  per-MDT lock file and a staging directory on that MDT), so they run with
  `--num-processes 4`, matching the four MDTs of the test filesystem;
  `test_missing_lustre_ext` does not touch Lustre and joins this suite, where
  it is safe to run concurrently;
* `rbh-fsevents-serial` tests use several MDTs at once (migrate, symlink,
  multiple changelog streams, ...) or move the system clock
  (`test_retention`), so they run one at a time.

`rbh-v4-ci.sh` runs the parallel suite, then the serial suite, then the
`rbh-fsevents-unit` suite, so every test runs once. On failure it prints
`builddir/meson-logs/testlog.txt` to the job log; the test framework also
dumps the failing subtest's directory, database contents, backend info and
recorded stats to the output.

## Test environment

### VM and image

Every test job is allocated a virtual machine booted from the
`gitlab-ocean8.10` image (Ocean 8.10) on the CEA `storage-dev` runner. VM mode
(`CI_CCC_WITH_VM: "true"`, `CI_CCC_WITH_DOCKER: "false"`) is necessary
because the suites need root privileges, Lustre kernel modules, a mountable
filesystem, systemd services for MongoDB and MinIO, and to change system
state (test users, ACLs, SELinux labels, HSM state, system clock).

`rbh-v4-ci.sh` runs service setup and the test suites through `sudo`; the
suites themselves run through `sudo -E` so the environment prepared for the
tests (database selection, locale, MPI settings, library paths) is preserved
while they run as root.

### Dependency installation

`install-dependencies.sh` prepares the VM, driven by the same backend flags
as `rbh-v4-ci.sh`:

* `--posix` needs no extra package; the script still installs the common set
  (build toolchain: GCC, Meson, Ninja, CMake; core dependencies including
  GLib2, Jansson, miniyaml, libyaml, libarchive, libattr, libuuid, OpenSSL;
  test tools: check, cmocka, valgrind, gdb; MongoDB stack: mongodb,
  mongo-c-driver, libmongocrypt; documentation tools: Sphinx, doxygen, Python
  3.9, PyYAML; static analysis tools: clang-analyzer, cppcheck;
  environment-modules; rpmdevtools; and other utilities).
* `--acl` adds no package; the ACL tests rely on `getfacl`/`setfacl`, which
  Meson detects before registering them.
* `--mpi` installs `openmpi` and `openmpi-devel`.
* `--mfu` installs `mpifileutils`, `libmfu` and `libmfu-devel`.
* `--lustre` installs `kernel-devel` and `kernel-headers` matching the
  running kernel, `lustre`, `lustre-devel`, `lustre-tests`, `kmod-lustre` and
  `kmod-lustre-tests`.
* `--ldiskfs` installs `lustre-devel`, `e2fsprogs-devel`, `e2fsprogs-libs`,
  `lustre-osd-ldiskfs-mount` and `kmod-lustre-osd-ldiskfs`.
* `--s3` runs `install_minio.sh` and `install_s3.sh`.
* `--selinux` switches `/etc/selinux/config` to `SELINUX=permissive` and
  `SELINUXTYPE=mls`, then reboots; it is not used by the current jobs.
* `--ci` runs every dependency group needed by the full job (LDISKFS, Lustre,
  MFU, MPI and S3).

The common set installs Python 3.9 and points `/usr/bin/python3` at it, as
required by the Python policy and retention tooling (`rbh-policy`,
`rbh-update-retention`).

`install_minio.sh` installs pinned GitHub release RPMs of MinIO, its `mcli`
client (made available as `/usr/bin/mc`) and `certgen`; already installed
packages are skipped, so a machine that kept them from a previous run does
not download them again. It then rewrites the MinIO systemd unit to run as
root and configures `/etc/default/minio` with the `/mnt/miniostore` volume,
console on port 9001, TLS certificates under `/usr/certs`, and
`minioadmin`/`minioadmin` credentials.

`install_s3.sh` builds the AWS SDK for C++ from source through CMake: release
1.11.0 cloned shallow with shallow submodules, the `s3` component only, a
Release build with tests disabled, installed under `/usr`. It builds with
`nproc` parallel jobs and needs `libcurl-devel` and the outbound proxy.

### MongoDB

Every test job begins by resetting MongoDB: `rm_mongo.sh` stops any process
listening on port 27017, removes the socket, lock and PID files, and
recreates `/var/run/mongodb` for the `mongod` user; `systemctl start mongod`
then starts the service. The test framework uses MongoDB by default
(`RBH_TEST_DB=mongo`): each subtest works in its own database named after
its suite and test, and drops it on teardown.

### Lustre and HSM

For `--lustre`, `--ldiskfs` and `--ci`, `rbh-v4-ci.sh` sets up the Lustre
test filesystem **before** running Meson configure. This ordering matters:
`utils/check_lustre.sh` checks `/proc/mounts` for a Lustre mount to decide
whether to register the Lustre suites.

`setup_lustre.sh` runs Lustre's `llmount.sh` from `/usr/lib64/lustre/tests`
with `MDSCOUNT=4`, `OSTCOUNT=4`, `MDSSIZE=2600000` and `OSTSIZE=5000000`,
creating a test filesystem under `/mnt/lustre` with four MDTs. It creates the
pools `lustre.dummy` and `lustre.dummy2` (used as invalid pools by some
tests), creates `/mnt/hsm`, enables HSM control with
`lctl set_param mdt.*.hsm_control=enabled`, and changes ownership of
`/mnt/lustre` to the script's user. `rbh-v4-ci.sh` then starts the HSM daemon
`lhsmtool_posix -q --daemon --hsm-root /mnt/hsm --archive=1 /mnt/lustre`
(and stops it on exit). Setup is idempotent: an existing Lustre mount or
running `lhsmtool_posix` is reused.

### S3 and MinIO

For `--s3` and `--ci`, `rbh-v4-ci.sh` starts MinIO before the tests. It
clears `http_proxy`/`https_proxy` so local S3 requests go directly to
loopback, generates a self-signed certificate for `127.0.0.1` with
`certgen` into `/usr/certs` (`public.crt` and `private.key`) when MinIO is not
already running, and starts the `minio` service.

The tests connect to `127.0.0.1:9000` with the `minioadmin` credentials and
`/usr/certs/public.crt`, as configured in `utils/tests/test_config.yaml`
(exposed to the tests through `RBH_CONFIG_PATH`). The `mc` client accepts the
self-signed certificate through `MC_INSECURE=1` and gets its endpoint and
credentials through `MC_HOST_local` instead of a shared `mc` alias file. S3
test scripts create and remove their own buckets, so they can run in parallel
against the same MinIO; the `rbh-find` S3 suites build their fixture once and
sync it into a database shared by their sub-tests.

### MPI and MFU

OpenMPI is provided through the `environment-modules` module
`mpi/openmpi-x86_64`. `utils/check_mpirun.sh` loads that module and checks
for `mpirun` during Meson configure, which gates the MFU test suites. When
MPI is enabled, `rbh-v4-ci.sh` runs each `meson test` invocation in a shell
that sources `/etc/profile.d/modules.sh` and loads `mpi/openmpi-x86_64`.
Tests use `WITH_MPI=true` (set by Meson in the test environment) to select
the MPI backend variants (`posix-mpi`, `sparse-mpi`, `s3-mpi`, `lustre-mpi`)
and launch commands, including the `mpi-file` backend tests, through
`mpirun --allow-run-as-root`.

The test framework sets `OMPI_MCA_btl=self` and the MPI wrappers set
`PSM3_DEVICES=self` to avoid slow or failing network transports on the many
small MPI jobs, and `LC_ALL=C` so date output and sort order are stable.

### ACL and SELinux

ACL tests run with `-Dacl=enabled`; Meson registers them when `getfacl` and
`setfacl` are available. SELinux tests run when `-Dselinux=enabled`, `chcon`
is available and `getenforce` does not report `Disabled`; they set MLS
security ranges on files and check enrichment and filters. A system prepared
from scratch for the SELinux tests needs `install-dependencies.sh --selinux`
followed by a reboot, which is why that entry is not part of the simple
matrix.

## Variables

### Runner allocation (defined in `.gitlab-ci.yml`)

These variables parameterize the `storage-dev` runner's CCC batch
allocations. They are the runner's convention; no script in this repository
reads them.

| Variable | Value | Role |
| --- | --- | --- |
| `CI_CCC_PARTITION` | `nonreg` | CCC partition (non-regression) for each job's allocation. |
| `CI_CCC_NUM_CORES` | `16` | CPU cores requested per job. |
| `CI_CCC_TIMELIMIT` | `120` | Batch time limit in minutes (two hours). |
| `CI_CCC_WITH_DOCKER` | `false` | Do not run the job in a container. |
| `CI_CCC_WITH_VM` | `true` | Run the job on a virtual machine booted from the job's `image` (`gitlab-ocean8.10`). |

### Project CI/CD variables (GitLab Settings → CI/CD → Variables)

| Variable | Used by | Role |
| --- | --- | --- |
| `HTTP_PROXY_ADDR` | `install-dependencies.sh`, `install_s3.sh`, `Sync to Github` | Outbound HTTP proxy. The install scripts export it as `http_proxy`/`https_proxy` for `dnf`, `wget` and the AWS SDK clone; the sync job passes it to the GitHub push. Local S3 setup clears the proxies for loopback traffic. Required for the test jobs to reach the package mirrors and the GitHub release downloads. |
| `GITLAB_MIRRORING_USER_TOKEN` | `Sync to Github` | Token of the GitLab mirroring user used to push `main` to `github.com/robinhood-suite/robinhood4`. Only needed for the mirror job. |
| `REVIEW_GITLAB_TOKEN` | AI review and diagnosis | Project access token (Reporter role, `api` scope) the AI components use to read failed-job logs and post review/diagnosis notes on merge requests (masked, not protected). |

For the test jobs to run, the project must provide `HTTP_PROXY_ADDR`, and the
runner must interpret the `CI_CCC_*` allocation variables above. The test
scripts and framework need no other project variable.

### Test framework variables

| Variable | Default / source | Role |
| --- | --- | --- |
| `RBH_TEST_DB` | `mongo` (set to `sqlite` by `rbh-v4-ci.sh --sqlite`) | Database backend used by the bash test framework: `mongo` or `sqlite`. All current CI jobs use MongoDB; SQLite lacks concurrent-writer support, so MPI and MongoDB-only tests skip when it is selected. |
| `RBH_CONFIG_PATH` | Exported by `utils/tests/framework.bash` to `utils/tests/test_config.yaml` | Declares the backend variants tests can request (Lustre, POSIX-MPI, S3-MPI, retention, sparse, SELinux, ACL, ...) and the S3 endpoint, credentials, certificate and region. |
| `WITH_MPI` | Set per test by Meson (`false` or `true`) | Selects the MPI wrappers (`mpirun`) and MPI backend variants in the test scripts. |
| `LD_LIBRARY_PATH` | Set by the Meson test environment | Points tests at the plugins built in `builddir`; preserved through `sudo -E`. |
| `OMPI_MCA_btl=self`, `PSM3_DEVICES=self` | Test framework and MPI wrappers | Avoid slow or failing network transports on the small MPI test jobs. |
| `LC_ALL=C` | Test framework | Stable `date` output and sort order. |
| `MC_INSECURE=1`, `MC_HOST_local` | S3 test helper | Accept MinIO's self-signed certificate and configure the `mc` endpoint and credentials through the environment, avoiding a shared `mc` alias file between parallel tests. |
| `PYTHONPATH`, `BUILD_LIB_PATH` | Set by the `rbh-policy` test environment | Point the Python policy tests at their sources and at `librobinhood` in the build directory. |

## Scripts

| File | Role |
| --- | --- |
| `.gitlab-ci.yml` (repository root) | Pipeline triggers, stages, test/RPM job includes, AI review/diagnosis includes, runner allocation and GitHub mirror. |
| `gitlab-ci/ci.yml` | Test job definitions: the simple backend matrix and the Ocean-8.10 full job. |
| `gitlab-ci/rpm.yml` | RPM jobs: builds the packages in one job and installs and tests them in the next. |
| `install-dependencies.sh` | Prepares a VM for a set of backend flags: DNF packages, MinIO and AWS SDK, Python 3.9 selection, SELinux configuration. |
| `install_minio.sh` | Installs MinIO, `mc` and `certgen` when not already present, configures the MinIO systemd service and default settings. |
| `install_s3.sh` | Builds and installs the pinned AWS SDK for C++ `s3` component from source in Release mode. |
| `rbh-v4-ci.sh` | CI test driver: parses backend flags, resets MongoDB, sets up Lustre/HSM and S3, configures and builds with Meson (`debugoptimized`), runs each component's suites according to its suite plan, and prints the Meson test log on failure. Supports `--no-compile`, `--no-unit` and `--rpm` for the RPM jobs. |
| `setup_lustre.sh` | Mounts the four-MDT/four-OST Lustre test filesystem, creates the dummy pools and enables HSM control. |
| `rm_mongo.sh` | Clears stale MongoDB processes, sockets, lock and PID files before starting `mongod`. |
| `utilities.sh` | Shared shell helpers: colored command/error logging and environment checks. |
