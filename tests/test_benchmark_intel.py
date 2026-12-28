"""Exercise the temporary frequency policy without touching a real GPU."""

from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import benchmark_intel as bench


class FrequencyTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.gt = Path(directory.name)
        self.original = {"min": 350, "max": 1200, "boost": 1100}
        for key, value in self.original.items():
            bench.frequency(self.gt, key).write_text(str(value))
        mock = patch.object(bench.subprocess, "run", side_effect=self.write_limit)
        self.writes = mock.start()
        self.addCleanup(mock.stop)

    def write_limit(self, cmd, input, **kwargs):
        path = cmd[-1]
        self.assertEqual(path.parent, self.gt)
        if path == bench.frequency(self.gt, "max") and int(input) == 750:
            raise OSError("simulated driver rejection")
        path.write_text(input)
        limits = bench.limits(self.gt)
        self.assertLessEqual(limits["min"], limits["max"])

    def test_sweep(self):
        for target in (1200, 1000, 800, 600):
            with bench.clock(self.gt, target):
                self.assertEqual(set(bench.limits(self.gt).values()), {target})
            self.assertEqual(bench.limits(self.gt), self.original)

    def test_interrupted_measurement(self):
        with self.assertRaises(KeyboardInterrupt), bench.clock(self.gt, 800):
            raise KeyboardInterrupt
        self.assertEqual(bench.limits(self.gt), self.original)

    def test_partial_setup(self):
        with self.assertRaises(OSError), bench.clock(self.gt, 750):
            self.fail("measurement started after failed clock setup")
        self.assertEqual(bench.limits(self.gt), self.original)

    def test_auto_and_invalid_requests_never_write(self):
        with bench.clock(self.gt, None):
            self.assertEqual(bench.limits(self.gt), self.original)
        for target in (250, 1300):
            with self.assertRaises(ValueError), bench.clock(self.gt, target):
                self.fail("invalid clock request accepted")
        self.writes.assert_not_called()


if __name__ == "__main__":
    unittest.main()
