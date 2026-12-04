rbh-gc(1)
=========

SYNOPSIS
--------

**rbh-gc** [**OPTIONS**] *BACKEND*

DESCRIPTION
-----------

Iterate on a RobinHood4 BACKEND's entries ready for garbage collection. If
these entries are absent from their original system, delete them from BACKEND
for good.

Mandatory arguments to long options are mandatory for short options too.

**BACKEND**
    Specify the backend to delete entries from. Should take the form of a
    RobinHood4 URI.

**-c, --config** *PATH*
    The configuration file to use, if not specified, will use
    `/etc/robinhood4.d/default.yaml`.

**-d, --dry-run**
    Display the list of absent entries.
    Print the generated command after alias substitution but does not execute
    it.

**-h, --help**
    Show the help message and exits.

**--stats**
    Print command stats during execution to stderr.

**--stats-file** *FILE*
    Redirect command stats printing to the given `FILE`. Only used if
    `--stats` is specified. If given 'syslog', will output to both the
    system logger and stderr.

**-I, --stats-interval** *INTERVAL*
    Print stats each `INTERVAL` seconds, 60 by default, 0 to only print at
    the end of the command. Only used if `--stats` is specified.

**-s, --sync-time** *SYNC_TIME*
    Only consider for deletion entries with a sync_time lesser than `SYNC_TIME`.

**--check** *CMD*
    Specify the command to use to verify if an entry should be deleted from
    the mirror backend. The command needs to receive as its last argument
    the entry path, and returns 0 if the entry must be deleted.

**-v, --verbose**
    Display the request sent by the backend to the underlying storage system.

RECORDED STATISTICS
-------------------

Every run of rbh-gc records statistics about itself in BACKEND if is able to
hold such information when it finishes. Recording happens on every run, whether
or not `--stats` was given (that option only controls printing the statistics
while rbh-gc runs). The statistics can be read back, counted or deleted with
rbh-stats(1); the fields marked 'oneline' below are the ones rbh-stats keeps in
its `--oneline` output, under the shortened name given between parentheses.

Every record carries the following common fields about the run itself:

**Start of the command** (oneline: "Start")
    The date and time at which rbh-gc started running, as given by
    ctime(3), e.g. 'Mon Nov 23 09:00:00 2026'.

**Duration of the command** (oneline: "Duration")
    How long the run lasted, in a compact form, e.g. '1d2h3m4s', '42s'.

**End of the command**
    The date and time at which rbh-gc finished running.

**Command used**
    The full command line of the run.

rbh-gc also records the following fields of its own:

**Amount of deleted entries** (oneline: "Entries deleted")
    The number of entries removed from BACKEND.

**Amount of non-deleted entries**
    The number of considered entries that were kept.

**Amount of entries seen** (oneline: "Entries seen")
    The total number of entries considered: deleted plus kept.

**Sync-time used**
    The `--sync-time` value the run was given. Only recorded when
    `--sync-time` was used.

**Check command used**
    The `--check` command the run was given. Only recorded when `--check`
    was used.

EXAMPLES
--------

Simple removal of deleted entries
    $ rbh-gc rbh:mongo:backend

Find deleted entries still present in the mirror backend
    $ rbh-gc rbh:mongo:backend --dry-run
    '/blob' needs to be deleted
    1 element total to delete

GC all entries with a sync time older than the current date - 10 seconds
    $ rbh-gc rbh:mongo:backend --sync-time $(( $(date +%s) - 10 ))

SEE ALSO
--------

rbh-stats(1), robinhood4(5), robinhood4(7)

CREDITS
-------

rbh-gc and RobinHood4 is written by the storage software development team of
the Commissariat à l'énergie atomique et aux énergies alternatives.

It can be contacted at st-hpc@saxifrage.saclay.cea.fr.
