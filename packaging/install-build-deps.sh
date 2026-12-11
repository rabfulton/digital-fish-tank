#!/bin/sh
# Run only in the disposable distribution container used to build packages.
set -eu
case "${1:?Expected DEB or RPM}" in
  DEB)
    apt-get update
    DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      build-essential cmake ninja-build pkg-config git ca-certificates python3 \
      libvulkan-dev glslc libsdl2-dev libsdl2-ttf-dev libx11-dev libxext-dev \
      libwayland-dev wayland-protocols fonts-dejavu-core dpkg-dev file desktop-file-utils
    ;;
  RPM)
    dnf install -y gcc gcc-c++ cmake ninja-build pkgconf-pkg-config git \
      ca-certificates python3 vulkan-headers vulkan-loader-devel glslc \
      sdl2-compat-devel SDL2_ttf-devel libX11-devel libXext-devel wayland-devel \
      wayland-protocols-devel dejavu-sans-fonts dejavu-serif-fonts \
      dejavu-sans-mono-fonts rpm-build file findutils desktop-file-utils
    ;;
  *) echo "Expected DEB or RPM" >&2; exit 1 ;;
esac
