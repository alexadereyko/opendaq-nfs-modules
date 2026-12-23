#!/usr/bin/env bash
# Installs the openDAQ core of a GitHub release into /opt/opendaq, for CI: install-core.sh <triplet>
# e.g. x86_64-linux-gcc-15-release. The release is the one the Dockerfile installs; the checksums pin the files.
set -euo pipefail

tag=v3.49.0-rc
version=3.49.0rc
triplet=$1

case $triplet in
    x86_64-linux-gcc-15-release)       ext=deb; sha=2280bd5ffed89232045d6ce622abe6ae7940d1f9759ecef0fb8c35d88330caac ;;
    armv8-linux-gcc-13-release)        ext=deb; sha=2082772f9d4e6f3834d96b902c08912da528480cf3769a5e4be9271a736befa7 ;;
    x86_64-macos-apple-clang-17-release) ext=pkg; sha=31d83b65df64adcd08eb2cb514269c236099fdce802e09a36f8861582b3f984d ;;
    armv8-macos-apple-clang-21-release)  ext=pkg; sha=1318ef37d0090de980431b65a87469d4e939c88d9cdd2ea2e755fd494e6f9c65 ;;
    *) echo "No core package for $triplet" >&2; exit 1 ;;
esac

file=opendaq-$version-$triplet.$ext
curl -fsSLo "/tmp/$file" "https://github.com/openDAQ/openDAQ/releases/download/$tag/$file"
if command -v sha256sum >/dev/null; then check="sha256sum -c -"; else check="shasum -a 256 -c -"; fi  # shasum: macOS
echo "$sha  /tmp/$file" | $check

sudo=$([ "$(id -u)" = 0 ] || echo sudo)
if [ "$ext" = deb ]; then
    $sudo apt-get install -y "/tmp/$file"
else
    $sudo installer -pkg "/tmp/$file" -target /
fi
rm -f "/tmp/$file"
ls /opt/opendaq/lib/cmake/opendaq/openDAQConfig.cmake
