#!/bin/sh
# Can also be run in a fresh runtime-only container after installing a package.
set -eu
output_dir=${1:?Expected smoke-test output directory}
package_format=${2:?Expected DEB or RPM}
mkdir -p "$output_dir"
# No graphical session or GPU is needed. The preview also exercises font discovery.
digital-fish-tank --help
digital-fish-tank --preview "$output_dir/package-preview.ppm" --seconds 0 --no-ui
test -s "$output_dir/package-preview.ppm"
test -f /usr/share/digital-fish-tank/shaders/plume.comp.spv
test -f /usr/share/digital-fish-tank/shaders/world.frag.spv
test -f /usr/share/digital-fish-tank/shaders/voyage_creature.vert.spv
test -s /usr/share/digital-fish-tank/data/voyage_turtle.vmesh
test -s /usr/share/digital-fish-tank/data/voyage_shark.vmesh
test -s /usr/share/digital-fish-tank/data/shipwreck.smesh
test -f /usr/share/licenses/digital-fish-tank/LICENSE
test -f /usr/share/licenses/digital-fish-tank/THIRD_PARTY_LICENSES.md
# Minimal Fedora containers may exclude %doc files; %license remains installed.
if [ "$package_format" = DEB ]; then
  test -f /usr/share/doc/digital-fish-tank/copyright
fi
desktop-file-validate /usr/share/applications/digital-fish-tank.desktop
ldd /usr/bin/digital-fish-tank > "$output_dir/runtime-libraries.txt"
if grep -q 'not found' "$output_dir/runtime-libraries.txt"; then
  cat "$output_dir/runtime-libraries.txt" >&2
  exit 1
fi
