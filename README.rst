.. This file is part of RobinHood
   Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
                      alternatives

   SPDX-License-Identifier: LGPL-3.0-or-later

#########
RobinHood
#########

This is the 4th version of RobinHood. This version has a more modular approach
to development. Although the core utilities are grouped in the same repository,
they are built on a core library librobinhood__. Any extension can be added to
this tool suite through the core library.

.. __: https://github.com/robinhood-suite/robinhood4/librobinhood/blob/main/README.rst

This repository contains the core components necessary to use robinhood
alongside Lustre_ or any POSIX file system.

The main components of RobinHood are:
 - librobinhood_ the core API to interact with backends
 - rbh-sync_ to synchronize two backends
 - rbh-fsevents_ to update a backend with changelog events
 - rbh-find_ to query a backend and filter entries
 - rbh-report_ to get aggregate statistics about a backend
 - rbh-info_ to get general information about a backend
 - rbh-undelete_ to undelete an entry

.. _librobinhood: https://github.com/robinhood-suite/robinhood4/tree/main/librobinhood
.. _rbh-sync: https://github.com/robinhood-suite/robinhood4/tree/main/rbh-sync
.. _rbh-fsevents: https://github.com/robinhood-suite/robinhood4/tree/main/rbh-fsevents
.. _rbh-find: https://github.com/robinhood-suite/robinhood4/tree/main/rbh-find
.. _rbh-report: https://github.com/robinhood-suite/robinhood4/tree/main/rbh-report
.. _rbh-info: https://github.com/robinhood-suite/robinhood4/tree/main/rbh-info
.. _rbh-undelete: https://github.com/robinhood-suite/robinhood4/tree/main/rbh-undelete
.. _Lustre: https://lustre.org

Installation
============

Download the sources:

.. code:: bash

    git clone https://github.com/robinhood-suite/robinhood4
    cd robinhood4

RobinHood supports various backends that can be optionally enabled.
To change the defaults, you need to update the file `meson_options.txt`.
It supports 5 options:

 - `lustre`: enabled by default, build the `lustre` extention;
 - `mfu`: enabled by default, build `posix-mpi`, `lustre-mpi` and `mpi-file`
   backends. Both `lustre` and `mfu` must be enabled to build the `lustre-mpi`
   backend;
 - `s3`: disabled by default, build the `s3` backend;
 - `sqlite`: disabled by default, build the `sqlite` backend;

Build and install with meson_ and ninja_:

.. code:: bash

    meson setup --prefix="/usr" builddir
    ninja -C builddir
    sudo ninja -C builddir install

.. _meson: https://mesonbuild.com
.. _ninja: https://ninja-build.org

You can also generate RPMs. For this you will need the `rpmbuild` command.

.. code:: bash

    cd builddir
    meson compile rpm

Testing
=======

Run the test suite of a component with meson_:

.. code:: bash

    meson test -C builddir --suite rbh-find

Each rbh-fsevents lustre test claims an MDT of the test filesystem: run
the suites of that component one at a time, and give the parallel one at
most one process per MDT, so that the tests do not queue on each other's
MDTs:

.. code:: bash

    meson test -C builddir --suite rbh-fsevents-parallel --num-processes <nb_mdts>
    meson test -C builddir --suite rbh-fsevents-serial

The lustre tests of the different components are not isolated from each
other: the tests of the other components create entries on the filesystem,
whose records land on the MDT claimed by an rbh-fsevents test, which
counts the changelog records it reads. The `test_stats` tests of the
different components also read and rotate the same journal tag. Running
every test of the repository in a single invocation may thus make some of
them fail; run the test suites of the different components separately.

Documentation
=============

Refer to each component's README.rst file for more information.
