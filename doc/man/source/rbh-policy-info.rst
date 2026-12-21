rbh-policy-info(1)
==================

SYNOPSIS
--------

**rbh-policy-info** *FS_NAME* *PATH* [*PATH* ...]

DESCRIPTION
-----------

For each *PATH* given on the command line, show which fileclasses defined by
the RobinHood4 Policy Engine configuration it belongs to.

rbh-policy-info loads the configuration selected by *FS_NAME*, opens the
metadata database it references, and looks every *PATH* up in it. The
condition of each declared fileclass is then evaluated against the metadata
of the entry stored in the database. One line is printed per path, in the
form:

    PATH (FILECLASS1,FILECLASS2,...)

Entries belonging to no fileclass are reported with an empty list of
fileclasses (``PATH ()``).

The metadata used is the one stored in the database at the time of the last
synchronization (see rbh-sync(1) and rbh-fsevents(1)): entries must have
been synchronized beforehand to appear in the results.

Each *PATH* can be given in one of two forms:

- an absolute path on the machine, living under the mountpoint of the
  managed filesystem as recorded in the database (e.g. ``/mnt/fs1/data/foo``
  for a filesystem mounted at ``/mnt/fs1``). The mountpoint prefix is
  stripped automatically, and the mountpoint itself designates the root of
  the filesystem.

- a relative path, interpreted from the mountpoint of the managed
  filesystem, e.g. ``data/foo``.

In both forms, ``.`` and ``..`` components are resolved lexically, and a
path whose resolution escapes the managed filesystem (e.g. an absolute path
outside the mountpoint, or a relative path with too many ``..``
components) designates no entry of the database.

Each line of the output echoes the path as it was given on the command
line.

For information about the policy configuration file format, including the
definition of fileclasses, see rbh-policy-conf(5).

ARGUMENTS
---------

**FS_NAME**
    Configuration selector used to locate the policy configuration file.

    If *FS_NAME* does not contain ``/``, the file loaded is:
    ``/etc/robinhood4.d/<FS_NAME>.py``.

    Relative paths containing ``/`` are rejected.

    If *FS_NAME* is an absolute path, that path is loaded directly.
    The file must be a Python configuration file (typically with ``.py``).

**PATH**
    Path of an entry to look up in the metadata database, either as an
    absolute path on the machine (under the mountpoint of the managed
    filesystem) or as a relative path interpreted from this mountpoint.

EXAMPLES
--------

Show the fileclasses of several entries, using absolute paths
    $ rbh-policy-info fs1 /mnt/fs1/data/foo /mnt/fs1/data/bar
    /mnt/fs1/data/foo (big_files,old_files)
    /mnt/fs1/data/bar ()

Show the fileclasses of the same entries, using relative paths
    $ rbh-policy-info fs1 data/foo data/bar
    data/foo (big_files,old_files)
    data/bar ()

Query entries when one of them is missing from the database
    $ rbh-policy-info fs1 /mnt/fs1/data/foo /mnt/fs1/data/baz
    /mnt/fs1/data/foo (big_files,old_files)
    rbh-policy-info: /mnt/fs1/data/baz: cannot fetch entry from the database: No such file or directory (2)

Query a path that lives outside the mountpoint of the managed filesystem
    $ rbh-policy-info fs1 /mnt/fs1/data/foo /mnt/fs2/data/report.txt
    /mnt/fs1/data/foo (big_files,old_files)
    rbh-policy-info: /mnt/fs2/data/report.txt: path is not under the mountpoint /mnt/fs1

NOTES
-----

Entries that cannot be found in the database, and paths that cannot
designate an entry of the managed filesystem, are reported on the standard
error stream. The exit status is 1 if at least one path could not be
resolved, 0 otherwise.

SEE ALSO
--------

rbh-policy(1), rbh-policy-conf(5), rbh-sync(1), rbh-fsevents(1),
robinhood4(7)

CREDITS
-------

rbh-policy-info and RobinHood4 is written by the storage software development
team of the CEA (Commissariat a l'energie atomique et aux energies
alternatives).

It can be contacted at st-hpc@saxifrage.saclay.cea.fr.
