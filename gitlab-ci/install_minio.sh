#!/bin/bash

set -e

cd /dev/shm/

wget https://github.com/minio/mc/releases/download/RELEASE.2025-08-13T08-35-41Z/mcli-20250813083541.0.0-1.x86_64.rpm -O mcli.rpm
sudo dnf install -y mcli.rpm

wget https://github.com/minio/minio/releases/download/RELEASE.2025-09-07T16-13-09Z/minio-20250907161309.0.0-1.x86_64.rpm -O minio.rpm
#wget https://dl.min.io/server/minio/release/linux-amd64/minio.rpm -O minio.rpm
sudo dnf install -y minio.rpm

wget https://github.com/minio/certgen/releases/download/v1.3.0/certgen_1.3.0_linux_amd64.rpm -O certgen.rpm
sudo dnf install -y certgen.rpm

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
