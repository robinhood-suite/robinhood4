#!/bin/bash

set -e

cd /dev/shm/

export http_proxy=$HTTP_PROXY_ADDR
export https_proxy=$HTTP_PROXY_ADDR

git clone -v --recurse-submodules https://github.com/aws/aws-sdk-cpp.git
BACK_PID=$!
wait $BACK_PID

sudo dnf install -y libcurl-devel

mkdir buildir

cd buildir
sudo cmake ../aws-sdk-cpp -DCMAKE_BUILD_TYPE=Debug -DCMAKE_INSTALL_PREFIX=/usr \
    -DBUILD_ONLY="s3" -DENABLE_TESTING="OFF"
sudo cmake --build . --config=Debug --parallel "$(nproc)"
sudo cmake --install . --config=Debug
cd ..

rm -rf buildir aws-sdk-cpp
