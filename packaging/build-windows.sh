#!/usr/bin/env bash
# Run from the checkout root in the GitHub Actions MSYS2 UCRT64 shell.
set -euo pipefail
project_version=${1:?Expected numeric project version}
package_version=${2:?Expected native package version}
build=build-windows
runtime="$build/runtime"
mkdir -p "$runtime/licenses" "$build/fonts" dist

# Use the same font metrics on Windows and Wine as on Linux.
(
  cd "$build"
  curl -fsSL --retry 3 -o dejavu.zip \
    https://github.com/dejavu-fonts/dejavu-fonts/releases/download/version_2_37/dejavu-fonts-ttf-2.37.zip
  echo '7576310b219e04159d35ff61dd4a4ec4cdba4f35c00e002a136f00e96a908b0a  dejavu.zip' | sha256sum -c -
  cmake -E tar xf dejavu.zip
  cp dejavu-fonts-ttf-2.37/ttf/DejaVu{Sans,Serif,SansMono}.ttf dejavu-fonts-ttf-2.37/LICENSE fonts/
)

cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DTANK_VERSION="$project_version" -DTANK_PACKAGE_VERSION="$package_version" \
  -DTANK_BUILD_PACKAGES=ON
cmake --build "$build" --parallel 2
ctest --test-dir "$build" --output-on-failure
strip --strip-unneeded "$build/digital-fish-tank.exe"

# Follow PE imports recursively, including the compiler runtime and SDL_ttf's
# dependencies. Only redistribute files from the toolchain, never System32.
dlls=()
declare -A bundled=()
bundle_dll() {
  local dll="$1"
  if [[ -n "${bundled[${dll,,}]:-}" ]]; then
    return
  fi
  echo "Bundling $dll"
  cp "$MINGW_PREFIX/bin/$dll" "$runtime/"
  bundled[${dll,,}]=1
  dlls+=("$MINGW_PREFIX/bin/$dll")
  bundle_imports "$runtime/$dll"
}
bundle_imports() {
  local imports dll
  imports=$(objdump -p "$1" | sed -n 's/.*DLL Name: *//p' | tr -d '\r')
  while IFS= read -r dll; do
    if [[ -f "$MINGW_PREFIX/bin/$dll" ]]; then
      bundle_dll "$dll"
    fi
  done <<< "$imports"
}
bundle_imports "$build/digital-fish-tank.exe"
# sdl2-compat loads SDL3 with LoadLibrary at startup, outside the PE import table.
bundle_dll SDL3.dll

# Include the notices installed by the packages that supplied the bundled DLLs.
owners=$(pacman -Qqo "${dlls[@]}" | sort -u)
mapfile -t packages <<< "$owners"
pacman -Qlq "${packages[@]}" | while IFS= read -r file; do
  if [[ "$file" == "$MINGW_PREFIX"/share/licenses/* && -f "$file" ]]; then
    target="$runtime/licenses/${file#*/share/licenses/}"
    mkdir -p "$(dirname "$target")"
    cp "$file" "$target"
  fi
done

cpack --config "$build/CPackConfig.cmake" -G ZIP -B dist
cmake -DBUILD_DIR="$build" -P packaging/check-windows.cmake
