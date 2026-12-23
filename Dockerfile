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

# The openDAQ core and its Python package from a GitHub release. To move to another release, change the tag, the version
# in the file names and the SHA-256 of both files (gh release view <tag> -R openDAQ/openDAQ --json assets). The checksums
# pin the files: a release asset can be replaced under the same name.
ARG OPENDAQ_TAG=v3.49.0-rc
ARG OPENDAQ_VERSION=3.49.0rc
ARG CORE_SHA256=2280bd5ffed89232045d6ce622abe6ae7940d1f9759ecef0fb8c35d88330caac
ARG WHEELS_SHA256=a5f91e611d5563485f36ffa7cf6a87fbb2a6e0dc156bc21a462b92f3184a1809
ARG RELEASE_URL=https://github.com/openDAQ/openDAQ/releases/download/${OPENDAQ_TAG}

RUN curl -fsSLo /tmp/core.deb ${RELEASE_URL}/opendaq-${OPENDAQ_VERSION}-x86_64-linux-gcc-15-release.deb \
    && echo "${CORE_SHA256}  /tmp/core.deb" | sha256sum -c - \
    && apt-get update && apt-get install -y /tmp/core.deb && rm -rf /tmp/core.deb /var/lib/apt/lists/*

# For scripts/simulator.py. The archive holds the wheels of every Python version: only the one of this Python is kept.
RUN curl -fsSLo /tmp/wheels.zip ${RELEASE_URL}/opendaq-${OPENDAQ_VERSION}-python-wheels-linux.zip \
    && echo "${WHEELS_SHA256}  /tmp/wheels.zip" | sha256sum -c - \
    && wheel=opendaq-${OPENDAQ_VERSION}-$(python3 -c 'import sys; v=f"cp{sys.version_info.major}{sys.version_info.minor}"; print(f"{v}-{v}")')-manylinux_2_28_x86_64.whl \
    && python3 -c 'import sys, zipfile; zipfile.ZipFile(sys.argv[1]).extract(sys.argv[2], "/tmp")' /tmp/wheels.zip $wheel \
    && python3 -m venv /opt/pyopendaq \
    && /opt/pyopendaq/bin/pip install --no-cache-dir /tmp/$wheel \
    && rm -f /tmp/wheels.zip /tmp/$wheel

ENV CMAKE_PREFIX_PATH=/opt/opendaq \
    CMAKE_C_COMPILER_LAUNCHER=ccache \
    CMAKE_CXX_COMPILER_LAUNCHER=ccache \
    CCACHE_DIR=/ccache

WORKDIR /work
