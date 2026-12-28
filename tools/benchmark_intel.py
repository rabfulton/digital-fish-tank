#!/usr/bin/env python3
"""Profile the tank on a single Linux i915 GPU. Clock changes are opt-in."""

import argparse
import csv
import os
from pathlib import Path
import signal
import statistics
import subprocess
import sys
import time
from contextlib import contextmanager

from profile_shaders import BIOMES, DEFAULT_BUILD_BIN, REPO_ROOT, parse_kv_line

RAPL = Path("/sys/class/powercap/intel-rapl:0")
ICD = Path("/usr/share/vulkan/icd.d/intel_icd.json")
LIMITS = ("min", "max", "boost")


def frequency(gt, name):
    return gt / f"rps_{name}_freq_mhz"


def limits(gt):
    return {name: int(frequency(gt, name).read_text()) for name in LIMITS}


def set_limit(gt, name, mhz):
    path = frequency(gt, name)
    if int(path.read_text()) == mhz:
        return
    subprocess.run(["sudo", "/usr/bin/tee", path], input=f"{mhz}\n", text=True,
                   stdout=subprocess.DEVNULL, check=True)
    if int(path.read_text()) != mhz:
        raise RuntimeError(f"{path} did not accept {mhz} MHz")


@contextmanager
def clock(gt, mhz):
    if mhz is None:
        yield
        return
    saved = limits(gt)
    if not saved["min"] <= mhz <= saved["max"]:
        raise ValueError(f"{mhz} MHz outside current limits {saved}")
    print(f"Requesting {mhz} MHz. Original limits in MHz {saved}", file=sys.stderr)
    try:
        # Each step starts from the original bounds and returns to them.
        for name in LIMITS:
            set_limit(gt, name, mhz)
        yield
    finally:
        # Restore even after a partial setup, failed benchmark, or Ctrl+C.
        blocked = signal.pthread_sigmask(signal.SIG_BLOCK, {signal.SIGINT, signal.SIGTERM, signal.SIGHUP})
        try:
            for name in ("max", "min", "boost"):
                try:
                    set_limit(gt, name, saved[name])
                except (OSError, subprocess.CalledProcessError, RuntimeError) as exc:
                    print(f"Could not restore {name} to {saved[name]} MHz: {exc}", file=sys.stderr)
            if limits(gt) != saved:
                raise RuntimeError(f"Check {gt} immediately. Expected {saved}, found {limits(gt)}")
            print(f"Restored {saved}", file=sys.stderr)
        finally:
            signal.pthread_sigmask(signal.SIG_SETMASK, blocked)


def package_energy():
    return int(subprocess.check_output(["sudo", "/usr/bin/cat", RAPL / "energy_uj"]))


def measure(gt, args, tank, mhz):
    cmd = [args.binary, "--biome", tank, "--quality", args.quality, "--seed", "42",
           "--width", "1920", "--height", "1080", "--bloom", "--no-ui", "--no-persist",
           "--benchmark", str(args.frames)]
    if args.field != "auto":
        cmd.append(f"--{args.field}-field")
    env = dict(os.environ, VK_DRIVER_FILES=str(ICD), TANK_SHADER_DIR=str(args.binary.parent / "shaders"))
    samples = []
    if args.energy:
        start_energy = package_energy()
    start = time.monotonic()
    with subprocess.Popen(cmd, cwd=REPO_ROOT, env=env, stdout=subprocess.PIPE, text=True) as process:
        try:
            while process.poll() is None:
                samples.append((time.monotonic(), int(frequency(gt, "act").read_text())))
                time.sleep(.025)
            end = time.monotonic()
            if args.energy:
                energy = (package_energy() - start_energy) % int((RAPL / "max_energy_range_uj").read_text())
            output = process.stdout.read()
            if process.returncode:
                raise subprocess.CalledProcessError(process.returncode, cmd)
        finally:
            if process.poll() is None:
                process.terminate()
    device = next(line for line in output.splitlines() if line.startswith("Vulkan device:"))
    if "intel" not in device.lower():
        raise RuntimeError(f"Unexpected device {device}")
    result = parse_kv_line(next(line for line in output.splitlines() if line.startswith("BENCHMARK ")))
    # Exclude startup and warm-up using the reported measurement duration.
    active = [v for t, v in samples if 0.05 < end - t < result["wall_s"] - .05]
    return dict(tank=tank, requested_mhz=mhz or "auto",
                mean_mhz=round(statistics.mean(active)) if active else "",
                min_mhz=min(active, default=""), max_mhz=max(active, default=""),
                quality=args.quality, field=result["field"], frames=args.frames,
                frame_ms=round(1000 * result["wall_s"] / args.frames, 3),
                p95_ms=result["p95_ms"], p99_ms=result["p99_ms"],
                gpu_ms=result["gpu_ms"], cpu_ms=result["cpu_ms"],
                package_w=round(energy / 1e6 / (end - start), 2) if args.energy else "")


def stop(signum, frame):
    raise SystemExit(128 + signum)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", type=Path, default=DEFAULT_BUILD_BIN)
    parser.add_argument("--clocks", nargs="+", type=int, help="Temporarily request these MHz using sudo")
    parser.add_argument("--energy", action="store_true", help="Read whole-run package watts using sudo and RAPL")
    parser.add_argument("--frames", type=int, default=300)
    parser.add_argument("--quality", choices=["auto", "low", "medium", "high"], default="auto")
    parser.add_argument("--field", choices=["auto", "cpu", "gpu"], default="auto")
    parser.add_argument("--biomes", nargs="+", choices=BIOMES, default=BIOMES)
    args = parser.parse_args()
    args.binary = args.binary.resolve()
    devices = list(Path("/sys/class/drm").glob("card[0-9]*/gt/gt0/rps_act_freq_mhz"))
    if len(devices) != 1 or not ICD.exists():
        parser.error("Expected one i915 GPU and the Intel Vulkan ICD")
    gt = devices[0].parent
    if os.geteuid() == 0:
        parser.error("Run as your normal user. Only the sysfs accesses need sudo.")
    if args.frames < 1 or not args.binary.is_file():
        parser.error("Check the frame count and build the binary first")
    if args.clocks:
        saved = limits(gt)
        if any(not saved["min"] <= n <= saved["max"] for n in args.clocks):
            parser.error(f"Clock requests must be within {saved}")
    if args.energy or args.clocks:
        subprocess.run(["sudo", "-v"], check=True)
    if args.energy:
        package_energy()
    signal.signal(signal.SIGTERM, stop)
    signal.signal(signal.SIGHUP, stop)
    writer = None
    for mhz in args.clocks or [None]:
        with clock(gt, mhz):
            for tank in args.biomes:
                row = measure(gt, args, tank, mhz)
                if writer is None:
                    writer = csv.DictWriter(sys.stdout, fieldnames=list(row))
                    writer.writeheader()
                writer.writerow(row)
                sys.stdout.flush()


if __name__ == "__main__":
    main()
