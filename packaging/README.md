# Release packages

One `digital-fish-tank` package includes both X11 and Wayland desktop backends.
Users select the mode at launch. The client libraries are runtime dependencies;
development headers, protocol definitions, CMake and `glslc` are build dependencies.
No desktop environment or compositor is installed by the package.

## Publishing a release

Commit and push the packaging files before creating the release tag. In GitHub,
create and **publish** a release with a tag such as `v0.1.0` or `v0.2.0-rc.1`.
Saving a draft or pushing a tag alone does not start the package workflow.

The workflow builds and tests these x86_64 packages in native containers:

| Asset | Build system | Intended baseline |
| --- | --- | --- |
| `.deb` | Debian 12 | Debian 12+ and compatible distributions, including Ubuntu 24.04+ |
| `.rpm` | Fedora 44 | Fedora 44+; other RPM distributions are not validated |
| `PKGBUILD` | Arch recipe | The exact source commit used for this release |
| `SHA256SUMS` | Checksums | All three assets above |

Both package jobs must succeed before assets are uploaded. Each job runs the
tests, installs its package, checks the installed desktop entry and shaders, and
runs a CPU preview to verify fonts without a GPU. Rerunning the workflow replaces
its existing assets on that release. No repository signing key is configured;
the files are standalone packages, not an APT/DNF repository.

Release tags accept three numeric components with an optional leading `v` and an
optional dot-separated prerelease suffix. For example, `v1.2.3-rc.1` becomes
`1.2.3~rc.1` in DEB/RPM and `1.2.3pre.rc.1` in Arch, so it sorts before `1.2.3`.
Release versions are read from the tag; the default source-build version is set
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

## Local native-package checks

The scripts below install dependencies and the resulting package, so run them
**inside disposable Debian/Fedora containers**, not on your host:

```sh
sh packaging/install-build-deps.sh DEB
sh packaging/build-package.sh DEB 0.1.0 0.1.0
```

Use `RPM` in a Fedora 44 container. CPack writes packages to `dist/`. The CMake
packaging option `TANK_BUILD_PACKAGES=ON` requires `/usr` as the install prefix and
both desktop backends; normal builds retain their optional Wayland dependencies.

Runtime dependencies are detected from the binaries by `dpkg-shlibdeps` and RPM,
with explicit DejaVu font dependencies. Users also need a working Vulkan driver
for their GPU. Protocol copyright notices and the project's MIT license are
included in installed packages.
