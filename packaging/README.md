# Release packages

Each Linux package includes both X11 and Wayland desktop backends. Users select
the mode at launch. Windows uses SDL2's native window and ships as a portable ZIP.

## Test a Windows build before release

Once this workflow is on the default branch, open **Actions → Release packages →
Run workflow**. Select the branch to test and leave the version at `v0.0.0-test`
or enter a release-style version. The manual run builds only Windows and uploads
the `packages-Windows` artifact for seven days. It leaves releases untouched.

Download the artifact, extract the versioned ZIP inside it and keep the contents
together. From the directory containing the executable, try these commands under
Wine. The first exercises the CPU preview and fonts. The second opens a Vulkan
window and exits after 120 frames.

```sh
wine digital-fish-tank.exe --biome whale_fall --preview preview.ppm --seconds 0
wine digital-fish-tank.exe --biome whale_fall --frames 120 --no-audio --no-persist
```

The Windows runner installs MSYS2 UCRT64, builds with GCC and Ninja, and runs
CTest. MSYS2 provides SDL2 through `sdl2-compat`, which loads `SDL3.dll` at
startup. The packaging script explicitly includes SDL3 alongside the imported
runtime DLLs, Vulkan loader, compiled shaders, Whale Fall mesh and three DejaVu fonts from the
[checksum-verified 2.37 archive](https://dejavu-fonts.github.io/Download.html).
The runner extracts the ZIP, verifies the shaders and runs a CPU preview with
the toolchain removed from `PATH`. Interactive rendering needs a Vulkan driver.

## Publishing a release

Commit and push the packaging files before creating the release tag. In GitHub,
create and **publish** a release with a tag such as `v0.1.0` or `v0.2.0-rc.1`.
Saving a draft or pushing a tag alone does not start the package workflow.

The workflow builds and tests these x86_64 packages:

| Asset | Build system | Intended baseline |
| --- | --- | --- |
| `.deb` | Debian 12 | Debian 12+ and compatible distributions, including Ubuntu 24.04+ |
| `.rpm` | Fedora 44 | Fedora 44+; other RPM distributions are not validated |
| `*-windows-x86_64.zip` | Windows Server 2025, MSYS2 UCRT64 | 64-bit Windows with a Vulkan driver |
| `PKGBUILD` | Arch recipe | The exact source commit used for this release |
| `SHA256SUMS` | Checksums | All four assets above |

All three builds must succeed before the workflow attaches assets to the release.
The Linux jobs also check installed desktop entries and runtime dependencies.
Rerunning the workflow replaces existing assets on that release. Packages are
unsigned.

Release tags accept three numeric components with an optional leading `v` and an
optional dot-separated prerelease suffix. For example, `v1.2.3-rc.1` becomes
`1.2.3~rc.1` in DEB/RPM, `1.2.3pre.rc.1` in Arch and
`digital-fish-tank-1.2.3-rc.1-windows-x86_64.zip` on Windows.
Release versions are read from the tag. The default source-build version is set
by `TANK_VERSION` in CMake.

The workflow uses the repository's `GITHUB_TOKEN` with write permission only in
the final asset upload job. No extra release secret is required. The release tag
must contain the workflow and packaging files.

## Arch

For a release, download its attached `PKGBUILD` into an empty directory and run:

```sh
makepkg -si
```

The attached recipe pins the released commit. The repository recipe at
`packaging/arch/PKGBUILD` defaults to tag `v0.1.0`; update `pkgver` to build another
stable release, or use the generated recipe from that release. `makepkg` requires
Arch's normal `base-devel` tools. The VCS checksum is `SKIP` because the source is
Git; the release recipe selects the exact commit. Publishing to the AUR is a
separate step and is not automated.

## Local Linux package checks

The scripts below install dependencies and the resulting package, so run them
**inside disposable Debian/Fedora containers**, not on your host:

```sh
sh packaging/install-build-deps.sh DEB
sh packaging/build-package.sh DEB 0.1.0 0.1.0
```

Use `RPM` in a Fedora 44 container. CPack writes packages to `dist/`. The CMake
packaging option `TANK_BUILD_PACKAGES=ON` on Linux requires `/usr` as the install
prefix and both desktop backends. Wayland stays optional for normal builds.

Runtime dependencies are detected from the binaries by `dpkg-shlibdeps` and RPM,
with explicit DejaVu font dependencies. Users also need a working Vulkan driver
for their GPU. Protocol copyright notices and the project's MIT license are
included in installed packages.
