#!/bin/sh

# Ubuntu 24.04 apt ships Protobuf 3.21, older than the 36.2 used for the published results, so build it from source.

set -e

PROTOBUF_VERSION=36.2

sudo apt-get update
sudo apt-get install -y build-essential cmake git valgrind strace \
    linux-tools-common "linux-tools-$(uname -r)"

if ! protoc --version 2>/dev/null | grep -q " $PROTOBUF_VERSION\$"
then
    src=$(mktemp -d)
    git clone --depth 1 --branch "v$PROTOBUF_VERSION" \
        https://github.com/protocolbuffers/protobuf.git "$src"
    cmake -S "$src" -B "$src/build" -DCMAKE_BUILD_TYPE=Release -Dprotobuf_BUILD_TESTS=OFF > /dev/null
    cmake --build "$src/build" --parallel "$(nproc)"
    sudo cmake --install "$src/build" > /dev/null
    sudo ldconfig
    rm -rf "$src"
fi

sudo sysctl -w kernel.perf_event_paranoid=1

cc --version | head -1
protoc --version
perf --version
