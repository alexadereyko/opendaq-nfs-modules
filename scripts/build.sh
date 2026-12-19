#!/bin/bash
# Builds in the container: ./build.sh [build directory name] [cmake options...]
set -o pipefail
name=${1:-release}; shift
cmake -S /work -B /build/$name -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo "$@" > /build/$name.log 2>&1 || { tail -30 /build/$name.log; exit 1; }
cmake --build /build/$name -- -k 0 2>&1 | grep -vE '^\[[0-9]+/[0-9]+\]|/usr/bin/cmake -E env'
