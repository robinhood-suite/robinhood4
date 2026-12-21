.. This file is part of RobinHood
   Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
                      alternatives

   SPDX-License-Identifier: LGPL-3.0-or-later

###############
rbh-policy-info
###############

rbh-policy-info tells which fileclasses, as defined by a RobinHood4 Policy
Engine configuration, given entries belong to.

Usage
=====

.. code:: bash

    rbh-policy-info FS_NAME PATH [PATH ...]

``FS_NAME`` selects the policy configuration (a name in
``/etc/robinhood4.d`` or an absolute path to a ``.py`` file), exactly like
rbh-policy(1) does. Each ``PATH`` is looked up in the metadata database
referenced by the configuration, and the fileclasses whose condition matches
the entry are printed, one line per path:

.. code:: bash

    $ rbh-policy-info fs1 /mnt/fs1/data/foo /mnt/fs1/data/bar
    /mnt/fs1/data/foo (big_files,old_files)
    /mnt/fs1/data/bar ()

    $ rbh-policy-info fs1 data/foo data/bar
    data/foo (big_files,old_files)
    data/bar ()

    $ rbh-policy-info fs1 /mnt/fs1/data/foo /mnt/fs1/data/baz
    /mnt/fs1/data/foo (big_files,old_files)
    rbh-policy-info: /mnt/fs1/data/baz: cannot fetch entry from the database: No such file or directory (2)

    $ rbh-policy-info fs1 /mnt/fs1/data/foo /mnt/fs2/data/report.txt
    /mnt/fs1/data/foo (big_files,old_files)
    rbh-policy-info: /mnt/fs2/data/report.txt: path is not under the mountpoint /mnt/fs1

Each ``PATH`` can be given in one of two forms:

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

Only metadata stored in the database is evaluated: run rbh-sync(1) (or
rbh-fsevents(1)) first if the entries of interest changed recently. Entries
missing from the database, and paths that cannot designate an entry of the
managed filesystem, are reported on the standard error stream, and the exit
status is 1 if at least one path could not be resolved.
