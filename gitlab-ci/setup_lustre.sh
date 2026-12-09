#!/bin/bash

set -e

export MDSSIZE=2600000
export MDSCOUNT=4
export OSTSIZE=5000000
export OSTCOUNT=4
LUSTRE_TEST_DIR=/usr/lib64/lustre/tests
LUSTRE_ROOT=/mnt/lustre

echo "Mounting Lustre filesystem"
"$LUSTRE_TEST_DIR"/llmount.sh

echo "Create an invalid pool for some tests"
lctl pool_new lustre.dummy
lctl pool_new lustre.dummy2
lctl pool_add lustre.dummy OST[0]
lctl pool_add lustre.dummy2 OST[0,1]

echo "Create an HSM configuration"
mkdir -p /mnt/hsm
lctl set_param mdt.*.hsm_control=enabled
#lhsmtool_posix -q --daemon --hsm-root /mnt/hsm --archive=1 $LUSTRE_ROOT
chown -R $(id -un): /mnt/lustre

# Start the changelog reader
#lctl --device lustre-MDT0000 changelog_register
