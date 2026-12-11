import importlib.util
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parent.parent
spec = importlib.util.spec_from_file_location("release", ROOT / "packaging/release.py")
release = importlib.util.module_from_spec(spec)
spec.loader.exec_module(release)


class PackagingTests(unittest.TestCase):
    def test_stable_versions(self):
        for tag in ("v1.2.3", "1.2.3"):
            self.assertEqual(release.versions(tag), {
                "project_version": "1.2.3", "package_version": "1.2.3", "arch_version": "1.2.3"})

    def test_prerelease_sorts_before_stable(self):
        self.assertEqual(release.versions("v1.2.3-rc.1"), {
            "project_version": "1.2.3", "package_version": "1.2.3~rc.1", "arch_version": "1.2.3pre.rc.1"})

    def test_invalid_tags(self):
        for tag in ("latest", "v1.2", "v01.2.3", "v1.2.3\nother=value", "v1.2.3;echo bad", "v1.2.3-"):
            with self.subTest(tag=tag), self.assertRaises(ValueError):
                release.versions(tag)

    def test_release_recipe_pins_checked_out_commit(self):
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory) / "outputs"
            recipe = Path(directory) / "PKGBUILD"
            subprocess.run([sys.executable, str(ROOT / "packaging/release.py"), "v2.3.4",
                            "--github-output", str(output), "--pkgbuild-output", str(recipe)], check=True)
            self.assertIn("project_version=2.3.4\n", output.read_text())
            commit = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
            self.assertIn(f"_source_ref='commit={commit}'", recipe.read_text())
            self.assertIn("pkgver=2.3.4\n", recipe.read_text())


if __name__ == "__main__":
    unittest.main()
