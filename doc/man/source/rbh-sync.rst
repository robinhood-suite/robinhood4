rbh-sync(1)
===========

SYNOPSIS
--------

**rbh-sync** [**PRE-OPTIONS**] *SOURCE* *DEST* [**POST-OPTIONS**]

DESCRIPTION
-----------

Synchronize metadata from SOURCE to DEST. rbh-sync will iterate through every
entry in SOURCE, and for each one, will copy its metadata to DEST. The
metadata retrieved depends on the type of SOURCE being used.

Mandatory arguments to long options are mandatory for short options too.

**SOURCE**
    Specify the backend to use and which underlying storage system should be
    synchronized. Should take the form of a RobinHood4 URI.

**DEST**
    Specify where the metadata from SOURCE should be synchronized to. Should
    take the form of a RobinHood4 URI.

PRE-OPTIONS
+++++++++++

**-c, --config** *PATH*
    The configuration file to use, if not specified, will use
    `/etc/robinhood4.d/default.yaml`.

**-h, --help**
    Display the help message and exits.

**--stats**
    Print command stats during execution to stderr.

**--stats-file** *FILE*
    Redirect command stats printing to the given `FILE`. Only used if
    `--stats` is specified. If given 'syslog', will output to both the
    system logger and stderr.

**-I, --stats-interval** *INTERVAL*
    Print stats each `INTERVAL` seconds, 60 by default, 0 to only print at
    the end of the command. Only used if `--stats` is specified.

POST-OPTIONS
++++++++++++

**-d, --dry-run**
    Displays the command after replacing every alias in it, then stop the
    command.

**-f, --field** *[+-]FIELD*
    Select, add or remove a FIELD to synchronize (can be specified multiple
    times)

    FIELD can be any of the following:
        | [x] id          [x] parent-id   [x] name        [x] statx
        | [x] symlink     [x] ns-xattrs   [x] xattrs

    Where 'statx' also supports the following subfields:
        | [x] blksize     [x] attributes  [x] nlink       [x] uid
        | [x] gid         [x] type        [x] mode        [x] ino
        | [x] size        [x] blocks      [x] atime.nsec  [x] atime.sec
        | [x] btime.nsec  [x] btime.sec   [x] ctime.nsec  [x] ctime.sec
        | [x] mtime.nsec  [x] mtime.sec   [x] rdev.major  [x] rdev.minor
        | [x] dev.major   [x] dev.minor   [ ] mount-id

    | [x] indicates the field is included by default
    | [ ] indicates the field is excluded by default

    For the xattrs specifically, every user-defined xattrs is excluded/included,
    depending of the FIELD specified, but xattrs defined by RobinHood4, such as
    the number of children for a directory, are always kept.

**-n, --no-skip**
    Do not skip errors when synchronizing metadata. By default, if an
    entry-related error occurs during rbh-sync's run, it is skipped.

**-o, --one**
    Only consider the root of SOURCE and do not synchronize anything else.

RECORDED STATISTICS
-------------------

Every run of rbh-sync records statistics about itself in DEST if it is able to
hold such information when it finishes. An MPI run (e.g. with a
`rbh:posix-mpi:` SOURCE) saves one such record per rank, each holding only that
rank's counters. Recording happens on every run, whether or not `--stats` was
given (that option only controls printing the statistics while rbh-sync runs).
The statistics can be read back, counted or deleted with rbh-stats(1); the
fields marked 'oneline' below are the ones rbh-stats keeps in its `--oneline`
output, under the shortened name given between parentheses.

Every record carries the following common fields about the run itself:

**Start of the command** (oneline: "Start")
    The date and time at which rbh-sync started running, as given by
    ctime(3), e.g. 'Mon Nov 23 09:00:00 2026'.

**Duration of the command** (oneline: "Duration")
    How long the run lasted, in a compact form, e.g. '1d2h3m4s', '42s'.

**End of the command**
    The date and time at which rbh-sync finished running.

**Command used**
    The full command line of the run.

rbh-sync also records the following fields of its own:

**Mountpoint used**
    The mountpoint of the filesystem that was scanned.

**Amount of entries converted** (oneline: "Entries converted")
    The number of entries inserted in, or updated in, DEST.

**Amount of entries skipped**
    The number of entries that could not be read and were skipped instead of
    failing the run. Errors are skipped by default; see `--no-skip`.

**Amount of entries seen** (oneline: "Entries seen")
    The total number of entries scanned: converted plus skipped.

EXAMPLES
--------

Synchronize a POSIX hierarchy to a Mongo database
    $ rbh-sync rbh:posix:/etc rbh:mongo:blob

Synchronize a POSIX hierarchy to a distant Mongo database
    $ rbh-sync rbh:posix:/etc rbh://208.80.152.201:27018/mongo:blob

Synchronize a POSIX hierarchy to a Mongo database without the size and type of each entry
    $ rbh-sync rbh:posix:/etc rbh:mongo:blob --field -statx.size --field -statx.type

Synchronize a POSIX hierarchy to a SQLite database
    $ rbh-sync rbh:posix:/etc rbh:sqlite:blob.sqlite

Synchronize only a Lustre mountpoint to a Mongo database
    $ rbh-sync rbh:lustre:/mnt/lustre rbh:mongo:blob --one

Make a snapshot of a Mongo database to MPI File Utils file
    $ rbh-sync rbh:mongo:blob rbh:mpi-file:blob.mpi

Synchronize a POSIX hierarchy in parallel using MPI
    $ mpirun -np 16 rbh-sync rbh:posix-mpi:/etc rbh:mongo:blob

SEE ALSO
--------

rbh-stats(1), robinhood4(5), robinhood4(7)

CREDITS
-------

rbh-sync and RobinHood4 is written by the storage software development team of
the Commissariat à l'énergie atomique et aux énergies alternatives.

It can be contacted at st-hpc@saxifrage.saclay.cea.fr.
