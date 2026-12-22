# The development environment of the module: the distribution and compiler CI built the core package with
# (package.yml, Linux x86_64, Ubuntu + gcc 15.2), plus an NFS client to check with a real mount.
# libx11…libudev are needed by ref_fb_module of the core package: without them FFT, Statistics and other blocks don't load.
FROM ubuntu:26.04

ENV DEBIAN_FRONTEND=noninteractive TZ=Etc/UTC

RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential cmake ninja-build ccache git ca-certificates curl jq \
        gdb strace valgrind clang-format \
        python3 python3-venv \
        nfs-common libnfs-dev kmod tcpdump iproute2 procps less file \
        libx11-6 libxcursor1 libxi6 libxrandr2 libfreetype6 libgl1 libudev1 \
    && rm -rf /var/lib/apt/lists/*

# The openDAQ core package, downloaded on the host: downloads/core-<sha>/*.deb (see "Updating the core" in README.md)
ARG CORE=102785b
COPY downloads/core-${CORE}/ /tmp/core/
RUN apt-get update && apt-get install -y /tmp/core/*.deb && rm -rf /tmp/core /var/lib/apt/lists/*

# The Python package of the same core, for scripts/simulator.py: downloads/wheels-<sha>/*.whl from the same run
COPY downloads/wheels-${CORE}/ /tmp/wheels/
RUN python3 -m venv /opt/pyopendaq \
    && /opt/pyopendaq/bin/pip install --no-cache-dir /tmp/wheels/*-cp$(python3 -c 'import sys; print(f"{sys.version_info.major}{sys.version_info.minor}")')-*.whl \
    && rm -rf /tmp/wheels

ENV CMAKE_PREFIX_PATH=/opt/opendaq \
    CMAKE_C_COMPILER_LAUNCHER=ccache \
    CMAKE_CXX_COMPILER_LAUNCHER=ccache \
    CCACHE_DIR=/ccache

WORKDIR /work
