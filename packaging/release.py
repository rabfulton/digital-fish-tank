#!/usr/bin/env python3
"""Map a GitHub release tag to native versions and a commit-pinned PKGBUILD."""
import argparse
from pathlib import Path
import re
import subprocess


def versions(tag):
    number = r"(?:0|[1-9][0-9]*)"
    match = re.fullmatch(rf"v?({number}\.{number}\.{number})(?:-([0-9A-Za-z]+(?:\.[0-9A-Za-z]+)*))?", tag)
    if not match:
        raise ValueError("Use a release tag such as v1.2.3 or v1.2.3-rc.1")
    core, prerelease = match.groups()
    return {
        "project_version": core,
        "package_version": core + ("~" + prerelease if prerelease else ""),
        "arch_version": core + ("pre." + prerelease if prerelease else ""),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tag")
    parser.add_argument("--github-output", type=Path)
    parser.add_argument("--pkgbuild-output", type=Path)
    args = parser.parse_args()
    try:
        values = versions(args.tag)
    except ValueError as error:
        parser.error(str(error))
    if args.github_output:
        with args.github_output.open("a") as output:
            for key, value in values.items():
                output.write(f"{key}={value}\n")
    if args.pkgbuild_output:
        root = Path(__file__).resolve().parent.parent
        commit = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=root, text=True).strip()
        if not re.fullmatch(r"[0-9a-f]{40,64}", commit):
            raise ValueError("Invalid source commit")
        recipe = (root / "packaging/arch/PKGBUILD").read_text()
        recipe, count = re.subn(r"^pkgver=.*$", "pkgver=" + values["arch_version"], recipe, flags=re.MULTILINE)
        if count != 1:
            raise ValueError("Expected exactly one PKGBUILD version")
        recipe, count = re.subn(r"^_source_ref=.*$", f"_source_ref='commit={commit}'", recipe, flags=re.MULTILINE)
        if count != 1:
            raise ValueError("Expected exactly one PKGBUILD source reference")
        args.pkgbuild_output.parent.mkdir(parents=True, exist_ok=True)
        args.pkgbuild_output.write_text(recipe)
    print(f"Release {args.tag}: native version {values['package_version']}")


if __name__ == "__main__":
    main()
