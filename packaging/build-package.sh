#!/bin/sh
# Native-container build and installation smoke test; see packaging/README.md.
set -eu
package_format=${1:?Expected DEB or RPM}
project_version=${2:?Expected numeric project version}
package_version=${3:?Expected native package version}
project_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
build_dir="$PWD/build-package"
dist_dir="$PWD/dist"
mkdir -p "$dist_dir"

cmake -S "$project_dir" -B "$build_dir" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr \
  -DTANK_VERSION="$project_version" -DTANK_PACKAGE_VERSION="$package_version" \
  -DTANK_WAYLAND_DESKTOP=ON -DTANK_BUILD_PACKAGES=ON
cmake --build "$build_dir" --parallel 2
ctest --test-dir "$build_dir" --output-on-failure
cpack --config "$build_dir/CPackConfig.cmake" -G "$package_format" -B "$dist_dir"

case "$package_format" in
  DEB)
    set -- "$dist_dir"/*.deb
    test "$#" -eq 1 && test -f "$1"
    dpkg-deb --info "$1"
    apt-get install -y --no-install-recommends "$1"
    ;;
  RPM)
    set -- "$dist_dir"/*.rpm
    test "$#" -eq 1 && test -f "$1"
    rpm -qip "$1"
    dnf install -y "$1"
    ;;
  *) echo "Expected DEB or RPM" >&2; exit 1 ;;
esac

sh "$project_dir/packaging/check-installed.sh" "$build_dir" "$package_format"
