rbh-find(1)
===========

SYNOPSIS
--------

**rbh-find** [**OPTIONS**] *SOURCE* [*SOURCES*] [*PREDICATE*] [*ACTION*]

DESCRIPTION
-----------

Query SOURCE's entries according to a list of predicates and execute an action
on each. The predicates available depend on the backends that were used to
update metadata in SOURCE (this can be known using rbh-info(1)).

At least one SOURCE must be specified, but more can be given.

rbh-find is a close twin of GNU's find(1), so here are only listed the
differences between the two.

Mandatory arguments to long options are mandatory for short options too.

**SOURCE**
    Specify the backend to filter on and get entries from. Should take the
    form of a RobinHood4 URI.

PRE-OPTIONS
+++++++++++

**-c, --config** *PATH*
    The configuration file to use, if not specified, will use
    `/etc/robinhood4.d/default.yaml`.

**-d, --dry-run**
    Display the command after alias replacing every alias in it, and stop the
    command.

**-h, --help** *[=BACKEND]*
    Display the help message. If a BACKEND is provided, also show the BACKEND's
    helper, which includes the list of available predicates for that backend.

**--stats**
    Print command stats after execution to stderr.

**--stats-file** *FILE*
    Redirect command stats printing to the given `FILE`. Only used if
    `--stats` is specified. If given 'syslog', will output to both the
    system logger and stderr.

**-v, --verbose**
    Show the request sent to SOURCE after all predicates have been converted to
    SOURCE's filtering system (e.g. the MongoDB bson request sent to the
    server).

PREDICATES AND ACTIONS
++++++++++++++++++++++

The predicates are not tool specific but instead are per backend, so use the
following to know the available predicates:
    $ rbh-find --help [BACKEND]

For instance:
    $ rbh-find --help posix
    $ rbh-find --help lustre

The given action will be executed on each entry matched by the predicates
specified earlier in the command line.

-count            count the number of entries
-[r]sort FIELD    sort or reverse sort entries based on the FIELD requested

Following is a list of available actions that are replicas of GNU's find's
actions:
    | -delete
    | -exec
    | -print
    | -print0
    | -printf
    | -fprint
    | -fprintf
    | -ls

Note however that the '%P' directive of the `-[f]printf` action behaves
differently from GNU find's for the starting point itself: the root of the
filesystem, as well as the branch point of a branched backend (e.g.
'rbh:mongo:mydb#mydir'), is displayed as '.' instead of an empty string.

Similarly to predicates, directives for the `-[f]printf` action are on a
per-backend basis, so use `rbh-find`'s helper to know the available directives.
However, POSIX native directives are written as they are in GNU's find, but
other backend directives should be written with a starting 'R', then the
backend's specific directive category, then the directive itself.

For instance, '%RLf' will print the FID of a Lustre entry, while '%RRE' will
print the expiration date of an entry.

GNU-Find actions VS rbh-find actions
------------------------------------

gnu-find can be compared to a configurable sorting machine.

For example, when running the following command:

.. code:: bash

    $ find -type f -name '*.txt' -print

The first thing find does is build a tree -- or rather, a pipeline -- of its
command line's predicates (``-type f``, ``-name '*.txt'``) and actions
(``-print``)::

                                           true  --------- (always) true  -----
                                              -->| print |--------------->| ø |
                   true  -------------------  |  ---------                -----
                      -->| name =~ ".txt$" |--|
    ----------------  |  -------------------  |  -----
    | type == FILE |--|                       -->| ø |
    ----------------  |  -----            false  -----
                      -->| ø |
                  false  -----

Then it traverses the current directory (because "." is implied), and its
subdirectories, and their subdirectories, ... And each filesystem entry it
encounters goes through the pipeline. Once.

Now, find allows you to place multiple actions on the command line:

.. code:: bash

    $ find -print -print

This is also converted into a single tree::

    --------- (always) true  --------- (always) true  -----
    | print |--------------->| print |--------------->| ø |
    ---------                ---------                -----

And each entry is still only processed once (it is printed twice, but iterated
on once).

rbh-find works a little differently. Since it uses RobinHood backends, it can
query all the entries that match a set of predicates at once, rather than
traverse a tree of directories looking for them. But it cannot ask the backend
to run actions on those entries: it has to perform them itself.

The execution flow looks like this::

    ---------   ----------
    | query |-->| action |
    ---------   ----------

And when there are multiple actions::

    -----------   ------------   -----------   ------------
    | query-0 |-->| action-0 |-->| query-1 |-->| action-1 |
    -----------   ------------   -----------   ------------

Where ``query-1`` is a combination of ``query-0`` and whatever predicates appear
between ``action-0`` and ``action-1``.

Another approach would be to fall back to a regular find pipeline after
``action-0``. But this would require reimplementing all the filtering logic of
find, and there is no garantee that it would be faster than issuing a new query.
So rbh-find does not do it that way.

But what are the consequences of such a choice?

There are three:

#. for every action, rbh-find sends one query per URI on the command line;
#. rbh-find's output is not ordered the same way find's is;
#. rbh-find's actions do not filter out any entries.

An example of the difference in the output ordering:

.. code:: bash

    $ find -print -print
    ./a
    ./a
    ./a/b
    ./a/b
    ./a/b/c
    ./a/b/c

    $ rbh-find rbh:mongo:test -print -print
    ./a
    ./a/b
    ./a/b/c
    ./a
    ./a/b
    ./a/b/c


The third difference is probably the most problematic. In all the previous
examples, we used the action ``-print`` which always evaluates to ``true`` and
so does not filter out any entries. But there are other actions that do exactly
that:

Find every file that contains 'string'
    $ find -type f -exec grep -q 'string' {} \; -print

The same query, ran with rbh-find would simply print each file and directory
under the current directory. Implementing the same behaviour as find is not
impossible: it would simply require keeping track of entries that "failed"
actions and exclude them from the next queries. But remembering those entries
could prove prohibitively expensive in terms of memory consumption. Moreover the
time to build the queries would increase as we exclude more and more entries.

RECORDED STATISTICS
-------------------

Every run of rbh-find records statistics about itself in every backend it
queries that is able to hold such information when it finishes. Recording
happens on every run, whether or not `--stats` was given (that option only
controls printing the statistics while rbh-find runs). The statistics can be
read back, counted or deleted with rbh-stats(1); the fields marked 'oneline'
below are the ones rbh-stats keeps in its `--oneline` output, under the
shortened name given between parentheses.

Every record carries the following common fields about the run itself:

**Start of the command** (oneline: "Start")
    The date and time at which rbh-find started running, as given by
    ctime(3), e.g. 'Mon Nov 23 09:00:00 2026'.

**Duration of the command** (oneline: "Duration")
    How long the run lasted, in a compact form, e.g. '1d2h3m4s', '42s'.

**End of the command**
    The date and time at which rbh-find finished running.

**Command used**
    The full command line of the run.

rbh-find also records the following fields of its own:

**Number of entries post-filtering** (oneline: "Entries post-filtering")
    The number of entries that matched the predicates.

**Number of entries which succeeded the exec command**
    The number of entries for which the exec command returned success.
    Only recorded when the run used an exec action.

EXAMPLES
--------

Find all entries in a Mongo database with a size larger than 3GB
    $ rbh-find rbh:mongo:blob -size +3G

Find all files in an SQLite database and output their path and size
    $ rbh-find rbh:sqlite:blob.sqlite -type f -printf "%p: %s\n"

Find all entries in a Mongo database belonging to uid 3000 and delete them
    $ rbh-find rbh:mongo:blob -uid 3000 -delete

SEE ALSO
--------

find(1), rbh-info(1), rbh-stats(1), robinhood4(5), robinhood4(7)

CREDITS
-------

rbh-find and RobinHood4 is written by the storage software development team of
the Commissariat à l'énergie atomique et aux énergies alternatives.

It can be contacted at st-hpc@saxifrage.saclay.cea.fr.
