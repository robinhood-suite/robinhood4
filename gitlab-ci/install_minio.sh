#!/bin/bash

set -e

cd /dev/shm/

# Skip the download when the RPM is already installed, the machine may have
# kept it from a previous run.
install_if_missing()
{
    if ! rpm -q "$1" >/dev/null 2>&1; then
        wget "$2" -O "$3"
        sudo dnf install -y "$3"
    fi
}

install_if_missing mcli https://github.com/minio/mc/releases/download/RELEASE.2025-08-13T08-35-41Z/mcli-20250813083541.0.0-1.x86_64.rpm mcli.rpm
install_if_missing minio https://github.com/minio/minio/releases/download/RELEASE.2025-09-07T16-13-09Z/minio-20250907161309.0.0-1.x86_64.rpm minio.rpm
install_if_missing certgen https://github.com/minio/certgen/releases/download/v1.3.0/certgen_1.3.0_linux_amd64.rpm certgen.rpm

rm -rf mcli.rpm minio.rpm certgen.rpm

sed -i -e 's/minio-user/root/g' /usr/lib/systemd/system/minio.service

mkdir /mnt/miniostore/
cat > /etc/default/minio <<EOF
# Volume to be used for MinIO server.
MINIO_VOLUMES="/mnt/miniostore"

# Use if you want to run MinIO on a custom port.
MINIO_OPTS="--console-address :9001 --certs-dir /usr/certs"

# Access Key of the server.
MINIO_ACCESS_KEY=minioadmin

# Secret key of the server.
MINIO_SECRET_KEY=minioadmin

MINIO_ROOT_USER=minioadmin
MINIO_ROOT_PASSWORD=minioadmin
EOF

#wget https://dl.min.io/client/mc/release/linux-amd64/mc
#chmod +x mc
whereis mcli
sudo cp /usr/local/bin/mcli /usr/bin/mc
