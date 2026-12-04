rbh-fsevents(1)
===============

SYNOPSIS
--------

**rbh-fsevents** *SOURCE* *DESTINATION* [**OPTIONS**]

DESCRIPTION
-----------

Collect SOURCE system events (fsevents), optionally enrich them with additional
metadata, and store the processed events in DESTINATION.

Mandatory arguments to long options are mandatory for short options too.

**SOURCE**
    Specifies the event source. Supported formats include:
    - `-` for standard input (stdin)
    - A URI with the `src` schema and where to read events, for instance the
      Metadata Target (MDT) name from a Lustre filesystem (e.g.,
      `fsname-MDT0000`).

**DESTINATION**
    Specifies the event destination. Supported formats include:
    - `-` for standard output (stdout).
    - A URI for storage backends, such as MongoDB (e.g., `rbh:mongo:test`).

**--alias** *NAME*
    Specify an alias for the operation. Aliases are a way to shorten the
    command line by specifying frequently used components in the configuration
    file under an alias name, and using that alias name in the command line
    instead.

**-b**, **--batch-size** *N*
    Specify the number of entries collected to keep in memory for deduplication
    process (100 by default).

**-c**, **--config** *PATH*
    Specify the configuration file to use.

**--dry-run**
    Display the command after alias management.

**-d**, **--dump** *PATH*
    Specify the path to a file where the changelogs should be dumped, or `-` for
    stdout. Is only useful for a Lustre source, and can't point to the same
    target as DESTINATION.

**-e**, **--enrich** *URI*
    Enriches the collected events by querying additional metadata from the
    specified URI (e.g., `rbh:lustre:/mnt/lustre`).

**-h**, **--help**
    Displays the help message and exits.

**-i**, **--index** *N*
    Specify the changelog index to start reading from instead of the one stored
    in the database

**-m**, **--max** *N*
    Specify the maximum number of events to read.

**-r**, **--raw**
    Outputs raw fsevents as they are collected, without enrichment (default
    behaviour). This mode disables all enrichment functionality.

**--stats**
    Print command stats during execution to stderr.

**--stats-file** *FILE*
    Redirect command stats printing to the given `FILE`. Only used if
    `--stats` is specified. If given 'syslog', will output to both the
    system logger and stderr.

**-I**, **--stats-interval** *INTERVAL*
    Print stats each `INTERVAL` seconds, 60 by default, 0 to only print at
    the end of the command. Only used if `--stats` is specified.

**-v**, **--verbose**
    Runs the tool in verbose mode, displaying additional information about
    processing.

**-w**, **--nb-workers** *N*
    Specifies the number of worker threads to use during event processing and
    update. Default is 1.

RECORDED STATISTICS
-------------------

Every run of rbh-fsevents records statistics about itself in DESTINATION that
is able to hold such information when it finishes, provided DESTINATION is a
backend; file and standard stream destinations record nothing. Recording
happens on every run, whether or not `--stats` was given (that option only
controls printing the statistics while rbh-fsevents runs). The statistics can
be read back, counted or deleted with rbh-stats(1); the fields marked 'oneline'
below are the ones rbh-stats keeps in its `--oneline` output, under the
shortened name given between parentheses.

Every record carries the following common fields about the run itself:

**Start of the command** (oneline: "Start")
    The date and time at which rbh-fsevents started running, as given by
    ctime(3), e.g. 'Mon Nov 23 09:00:00 2026'.

**Duration of the command** (oneline: "Duration")
    How long the run lasted, in a compact form, e.g. '1d2h3m4s', '42s'.

**End of the command**
    The date and time at which rbh-fsevents finished running.

**Command used**
    The full command line of the run.

rbh-fsevents also records the following fields of its own:

**Source of the events**
    The source the events were read from, e.g. a Lustre MDT.

**Enrichment mountpoint**
    The mountpoint used to enrich the events. Only recorded when `--enrich`
    is given.

**Number of parallel workers used**
    The number of workers enriching events and updating the backend in
    parallel.

**Amount of changelog read** (oneline: "Changelog read")
    The number of changelog records read.

**Starting index for reading changelogs**
    The changelog index the run started reading from.

**Ratio of events deduplicated**
    The percentage of events that were deduplicated while reading.

**Number of skipped entries in enrichment**
    The number of events skipped during enrichment. Only recorded when
    `--enrich` is given.

**Time spent reading/deduplicating events** (oneline: "Read/dedup time")
    The time spent reading and deduplicating events, in
    'seconds.nanoseconds' form.

**Time spent enriching/updating mirror**
    (oneline: "Enrich/update time") The total time spent enriching events
    and updating the backend, summed over all workers, in
    'seconds.nanoseconds' form.

**Source-specific statistics**
    Additional fields, depending on the source of the events. Only recorded
    when the source provides its own statistics.

EXAMPLES
--------

Combined Workflow: Collect, Enrich, and Update in One Command
+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++

The most streamlined way to use `rbh-fsevents` is to collect events, enrich
them, and update a backend in a single command:

    $ rbh-fsevents --enrich rbh:lustre:/mnt/scratch src:lustre:fsname-MDT0000 rbh:mongo:test

- **SOURCE**: `src:lustre:fsname-MDT0000` represents an MDT from which events
  are collected
- **--enrich rbh:lustre:/mnt/scratch**: Specifies a mount point for additional
  metadata enrichment.
- **DESTINATION**: `rbh:mongo:test` sends the processed and enriched events
  directly to a MongoDB backend.

Separate Workflow: Step-by-Step Processing
++++++++++++++++++++++++++++++++++++++++++

- Step 1: Collect filesystem events from an MDT and save them as sparse events in a YAML file
.. code:: bash

    $ rbh-fsevents src:lustre:lustre-MDT0000 - > /tmp/sparse-fsevents.yaml

- Step 2: Read the sparse events from the previously collected file, enrich them with additional metadata from a specified mount point, and output the enriched events to another file
.. code:: bash

    $ rbh-fsevents --enrich rbh:lustre:/mnt/data - - < /tmp/sparse-fsevents.yaml > /tmp/enriched-fsevents.yaml

- Step 3: Send the enriched events to a backend, such as MongoDB
.. code:: bash

    $ rbh-fsevents - rbh:mongo:test < /tmp/enriched-fsevents.yaml

NOTES
-----

- Raw fsevents cannot be directly uploaded to a Robinhood backend. They must be
  enriched first.
- **Daemon Support**: A future update to `rbh-fsevents` is expected to include
  support for running as a daemon, allowing continuous monitoring and real-time
  processing of storage system events.

SEE ALSO
--------

rbh-stats(1), robinhood4(5), robinhood4(7)

CREDITS
-------

rbh-fsevents and RobinHood4 is written by the storage software development team
of the Commissariat à l'énergie atomique et aux énergies alternatives.

It can be contacted at st-hpc@saxifrage.saclay.cea.fr.
