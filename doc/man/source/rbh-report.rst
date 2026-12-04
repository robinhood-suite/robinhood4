rbh-report(1)
=============

SYNOPSIS
--------

**rbh-report** [**OPTIONS**] *SOURCE* *--output OUTPUT* [**--group-by FIELD**] [*PREDICATES*]

DESCRIPTION
-----------

Query SOURCE's entries and generate reports based on aggregated information. By
default, all entries are grouped into one, and `rbh-report` uses OUTPUT to know
how to aggregate the information.

Entries can also be grouped in other ways, by using the **--group-by** option.
Moreover, entries can be filtered beforehand by specifying predicates in a
similar fashion to rbh-find(1).

Mandatory arguments to long options are mandatory for short options too.

**SOURCE**
    Specify the backend to get aggregated information from. Should take the
    form of a RobinHood4 URI.

**--output** *OUTPUT*
    Define how the results are computed and displayed. Output must be given
    as a string in CSV format, with each value an aggregate function applied
    on a statx value. The aggregate functions include: `sum`, `min`, `max`,
    `avg` and `count` (the latter doesn't need any statx value to work).

**--alias** NAME
    Specify an alias for the operation. Aliases are a way to shorten the
    command line by specifying frequently used components in the configuration
    file under an alias name, and using that alias name in the command line
    instead.

**-c, --config** *PATH*
    Specify the configuration file to use.

**--csv**
    Output results in CSV format.

**-d, --dry-run**
    Print the generated command after alias substitution but does not execute
    it.

**--group-by** *FIELD*
    Group the output records by the specified `FIELD` (e.g., `uid`, `type`,
    `hsm-state`). Must be a string in CSV format, with each value a statx value
    to group entries on.

**-h, --help**
    Show the help message and exits.

**--stats**
    Print command stats after execution to stderr.

**--stats-file** *FILE*
    Redirect command stats printing to the given `FILE`. Only used if
    `--stats` is specified. If given 'syslog', will output to both the
    system logger and stderr.

**-v, --verbose**
    Display the request sent by the backend to the underlying storage system.

RECORDED STATISTICS
-------------------

Every run of rbh-report records statistics about itself in SOURCE if it is able
to hold such information when it finishes. Recording happens on every run,
whether or not `--stats` was given (that option only controls printing the
statistics while rbh-report runs). The statistics can be read back, counted or
deleted with rbh-stats(1); the fields marked 'oneline' below are the ones
rbh-stats keeps in its `--oneline` output, under the shortened name given
between parentheses.

Every record carries the following common fields about the run itself:

**Start of the command** (oneline: "Start")
    The date and time at which rbh-report started running, as given by
    ctime(3), e.g. 'Mon Nov 23 09:00:00 2026'.

**Duration of the command** (oneline: "Duration")
    How long the run lasted, in a compact form, e.g. '1d2h3m4s', '42s'.

**End of the command**
    The date and time at which rbh-report finished running.

**Command used**
    The full command line of the run.

rbh-report records no fields of its own, only the common ones.

EXAMPLES
--------

Basic Report of File Count
    $ rbh-report rbh:mongo:backend --output "count()"

Group by File Type and Report Counts
    $ rbh-report rbh:mongo:backend --group-by "statx.type" --output "count()"

Group by User and Summarize File Sizes
    $ rbh-report rbh:mongo:backend --group-by "statx.user" --output "min(statx.size),max(statx.size),avg(statx.size)"

CSV Format Output
    $ rbh-report rbh:mongo:test --csv --group-by "statx.user,statx.type" --output "sum(statx.size),count()"

SEE ALSO
--------

rbh-find(1), rbh-stats(1), robinhood4(5), robinhood4(7)

CREDITS
-------

rbh-report and RobinHood4 is written by the storage software development team of
the Commissariat à l'énergie atomique et aux énergies alternatives.

It can be contacted at st-hpc@saxifrage.saclay.cea.fr.
