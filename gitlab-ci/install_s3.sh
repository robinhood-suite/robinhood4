#!/bin/bash

set -e

cd /dev/shm/

export http_proxy=$HTTP_PROXY_ADDR
export https_proxy=$HTTP_PROXY_ADDR

AWS_SDK_CPP_VERSION=1.11.0

git clone -v --depth 1 --branch "$AWS_SDK_CPP_VERSION" \
    --recurse-submodules --shallow-submodules \
    https://github.com/aws/aws-sdk-cpp.git
BACK_PID=$!
wait $BACK_PID

sudo dnf install -y libcurl-devel

mkdir buildir

cd buildir
sudo cmake ../aws-sdk-cpp -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/usr -DBUILD_ONLY="s3" -DENABLE_TESTING="OFF"
sudo cmake --build . --config=Release --parallel "$(nproc)"
sudo cmake --install . --config=Release
cd ..

rm -rf buildir aws-sdk-cpp
