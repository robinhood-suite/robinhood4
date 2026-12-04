rbh-stats(1)
============

SYNOPSIS
--------

**rbh-stats** *SOURCE* [**OPTIONS**]

DESCRIPTION
-----------

Print, count or delete the statistics that RobinHood4's tools record about
their own runs in SOURCE's metadata. Every run of rbh-sync(1), rbh-find(1),
rbh-report(1), rbh-gc(1) or rbh-fsevents(1) saves one record of its execution
(run times, command line and tool-specific counters) in the backend(s) it
operates on, when it finishes; an MPI run of rbh-sync (e.g. with a
`rbh:posix-mpi:` SOURCE) saves one record per rank instead, each holding
only that rank's counters. Recording happens on every run, whether or
not the tool's `--stats` option was given (that option only controls
printing the statistics while the tool runs).

Every record carries the same common fields about the run itself: 'Start of
the command' and 'End of the command' (the date and time at which the tool
started and finished running), 'Duration of the command' (how long the run
lasted) and 'Command used' (the full command line of the run). Tools may
also record fields of their own, documented in the RECORDED STATISTICS
section of the corresponding tool's man page.

Currently, only MongoDB implements the necessary operations for rbh-stats, and
backends without statistics support (such as POSIX) record nothing.

Records are ordered by the time at which they were saved, i.e. the moment
the corresponding run finished. By default, rbh-stats prints the statistics
of the single most recent record, of any tool; **--first** reverses the
order and **--count** retrieves more than one record.

If no record matches the requested criteria (the requested tools never ran
on SOURCE, or the requested time window contains no record), rbh-stats
prints nothing and exits successfully.

Format output modifiers only work when printing statistics, not when
deleting them or checking their count. Only one format option can be used
at a time.

Mandatory arguments to long options are mandatory for short options too.

**SOURCE**
    Specify the backend to get statistics from. Should take the form of a
    RobinHood4 URI. Exactly one SOURCE must be given.

**-a, --after** *TIMESTAMP*
    Only consider statistics that were recorded after `TIMESTAMP`, i.e. runs
    that finished after that instant. `TIMESTAMP` is an epoch, in seconds,
    and must be non-zero. The comparison is strict: a run recorded exactly
    at `TIMESTAMP` is not matched. `--after` and `--before` can be combined
    to select a time window.

**-b, --before** *TIMESTAMP*
    Only consider statistics that were recorded before `TIMESTAMP`, with the
    same constraints as `--after`: a strictly compared, non-zero epoch, in
    seconds.

**-c, --config** *PATH*
    The configuration file to use, if not specified, will use
    `/etc/robinhood4.d/default.yaml`.

**--csv**
    Print statistics in a CSV format: one line per record, without a header.
    The first column is the tool that ran (e.g. 'rbh-sync'), followed by the
    common fields, then the tool-specific fields. Strings are double-quoted,
    and the start and end times are printed as raw epochs.
    Only works when printing statistics, and not when used with
    `--stats-count` or `--delete`.

**--delete**
    Delete the requested statistics instead of printing them, and print how
    many were deleted (e.g. "Deleted '3' stats(s)"). Every selection option
    applies: `--tool`, `--after` and `--before` restrict which statistics
    are deleted, `--first` makes the oldest records be deleted first instead
    of the most recent ones, and `--count` caps the number of deletions.
    Asking for more deletions than there are matching records is not an
    error: all matching records are deleted, possibly zero.
    Not every backend supports deleting statistics; on a backend that does
    not, rbh-stats fails with an error.
    Cannot be used with `--stats-count`.

**-F, --first**
    Consider the oldest records first, instead of the most recent ones. This
    changes the order statistics are printed in, and which records
    `--count` and `--delete` select.

**-h, --help**
    Show the help message and exit.

**--json**
    Print statistics in a JSON format: one JSON object per record, keyed by
    the tool that ran (e.g. "rbh-sync"), with the same fields as the default
    format. Every scalar value, numbers included, is rendered as a JSON
    string; map-valued fields are nested JSON objects.
    The objects of successive records follow each other without a separator,
    so the output of several records is not, as a whole, a single JSON
    document.
    Only works when printing statistics, and not when used with
    `--stats-count` or `--delete`.

**--stats-count**
    Print the number of records currently saved, one line per tool, in the
    order 'find', 'fsevents', 'gc', 'report', 'sync', followed by a grand
    total, e.g.::

        find: 2
        fsevents: 0
        gc: 0
        report: 1
        sync: 4
        total: 7

    All five tools are always listed, even with zero records saved. This
    option takes precedence over the selection options: `--tool`,
    `--after`, `--before`, `--count` and `--first` do not affect the
    printed counts, but are still validated: an invalid value aborts the
    command.
    Not every backend supports counting statistics; on a backend that does
    not, rbh-stats fails with an error.
    Cannot be used with `--delete`.

**-n, --count** *N*
    Print (or delete) up to `N` records instead of one. `N` is a maximum:
    if fewer records match, only those are processed. `N` defaults to 1, and
    must be at least 1.

**--oneline**
    Print statistics in a shortened format: one line per record, keeping only
    the fields marked 'oneline' in each tool's man page.
    Only works when printing statistics, and not when used with
    `--stats-count` or `--delete`.

**-t, --tool** *TOOLS*
    Only consider records of the requested tools, instead of records of any
    tool.
    `TOOLS` must be a comma-separated list of the RobinHood4 tools 'sync',
    'find', 'report', 'gc' and 'fsevents'. Every item of the list must be
    one of these names: an empty item, or any other name (including 'all'),
    makes rbh-stats exit with an error. The option may be repeated, in which
    case the lists are combined, and a name given twice is harmless.

**--version**
    Print RobinHood 4's version.

OUTPUT FORMATS
--------------

Without a format option, each record is printed as a brace-wrapped block,
with one '- <field>: <value>' line per field::

    { rbh-sync:
        - Start of the command           : Mon Nov 23 09:00:00 2026
        - Duration of the command        : 4s
        - End of the command             : Mon Nov 23 09:00:04 2026
        - Command used                   : rbh-sync rbh:posix:. rbh:mongo:fs
        - Mountpoint used                : /
        - Amount of entries converted    : 12
        - Amount of entries skipped      : 0
        - Amount of entries seen         : 12
    }

`--oneline` prints one line per record, with only the fields marked
'oneline'::

    { rbh-sync: Start: Mon Nov 23 09:00:00 2026, Duration: 4s, Entries converted: 12, Entries seen: 12 }

`--csv` prints one header-less line per record, with the tool that ran in
the first column::

    rbh-sync,1795424400,4s,1795424404,"rbh-sync rbh:posix:. rbh:mongo:fs","/",12,0,12

`--json` prints one JSON object per record, in which every scalar value,
numbers included, is a JSON string, and map-valued fields are nested
objects::

    {
        "rbh-sync": {
        "Start of the command": "Mon Nov 23 09:00:00 2026",
        "Duration of the command": "4s",
        "End of the command": "Mon Nov 23 09:00:04 2026",
        "Command used": "rbh-sync rbh:posix:. rbh:mongo:fs",
        "Mountpoint used": "/",
        "Amount of entries converted": "12",
        "Amount of entries skipped": "0",
        "Amount of entries seen": "12"
        }
    }

EXAMPLES
--------

Get statistics about the last RobinHood4 tool run
    $ rbh-stats rbh:mongo:backend

Get statistics about the last 3 rbh-sync records
    $ rbh-stats rbh:mongo:backend --tool sync --count 3

Print the number of records currently saved, per tool
    $ rbh-stats rbh:mongo:backend --stats-count

Delete statistics about the last 10 rbh-find, rbh-report and rbh-sync
records
    $ rbh-stats rbh:mongo:backend --tool find,report,sync --count 10

Delete the 10 oldest records, of any tool
    $ rbh-stats rbh:mongo:backend --first --count 10 --delete

Print statistics about the last 3 records in JSON
    $ rbh-stats rbh:mongo:backend --json --count 3

Print statistics about the first 5 rbh-fsevents and rbh-sync records in
oneline
    $ rbh-stats rbh:mongo:backend --first --tool fsevents,sync --oneline --count 5

Print statistics about the first 2 records saved in the last hour in csv
    $ rbh-stats rbh:mongo:backend --first --count 2 --after $(( $(date +%s) - 3600 )) --csv

SEE ALSO
--------

rbh-find(1), rbh-fsevents(1), rbh-gc(1), rbh-report(1), rbh-sync(1),
robinhood4(5), robinhood4(7)

CREDITS
-------

rbh-stats and RobinHood4 is written by the storage software development team of
the Commissariat à l'énergie atomique et aux énergies alternatives.

It can be contacted at st-hpc@saxifrage.saclay.cea.fr.
