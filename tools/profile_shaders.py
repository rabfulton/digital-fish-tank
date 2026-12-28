#!/usr/bin/env python3
"""Digital Fish Tank shader profiling harness.

Two-tier GPU shader profiling workflow for humans and AI agents:
  1. `bench`   - Fast, deterministic, headless Vulkan per-pass GPU timestamp profiling
                 across one or all biomes, with JSON export and A/B diffing (`--compare`).
  2. `nsight`  - Deep hardware profiling via NVIDIA Nsight Graphics GPU Trace Profiler
                 + Real-Time Shader Profiler (SM PC sampling, GLSL line hotspots, stall reasons).
  3. `inspect` - Programmatically extracts marker timings, hardware unit throughputs (SOL%),
                 and GLSL source-line hotspots from any `.ngfx-gputrace` via Nsight's bundled
                 Linux `ngfx-mcp` server (no external MCP client configuration required).
  4. `static`  - Offline SPIR-V instruction mix & complexity audit via `spirv-dis`.
  5. `doctor`  - Checks build targets, GPU/Vulkan setup, Nsight binaries, and Linux
                 `RmProfilingAdminOnly` counter permissions.
"""

from __future__ import annotations

import argparse
import datetime as dt
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path
from typing import Any

REPO_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_BUILD_BIN = REPO_ROOT / "build" / "digital-fish-tank"
DEFAULT_PROFILE_BIN = REPO_ROOT / "build-profile" / "digital-fish-tank"
DEFAULT_CAPTURE_ROOT = REPO_ROOT / "captures" / "profiles"

BIOMES = [
    "luminous_deep",
    "subglacial_vault",
    "sulphur_spires",
    "krakens_lair",
    "sunlit_reef",
    "kelp_forest",
    "whale_fall",
    "mangrove_roots",
    "silver_tide",
    "open_voyage",
    "shipwreck",
]

PASS_KEYS = [
    ("field_ms", "field.comp"),
    ("bake_init_ms", "rock/bone_bake (1x)"),
    ("bake_ms", "rock/bone_bake"),
    ("plume_ms", "plume.comp"),
    ("sediment_ms", "sediment.comp"),
    ("background_ms", "background.frag"),
    ("world_ms", "world.frag"),
    ("voyage_ms", "3D scene"),
    ("blur_ms", "blur.frag"),
    ("composite_ms", "composite.frag"),
    ("ui_ms", "ui.frag"),
]

MCP_PROTOCOL_VERSION = "2026-07-28"


def find_nsight_host_dir() -> Path | None:
    env_dir = os.environ.get("NSIGHT_GRAPHICS_DIR")
    candidates: list[Path] = []
    if env_dir:
        candidates.append(Path(env_dir) / "host" / "linux-desktop-nomad-x64")
        candidates.append(Path(env_dir))
    ngfx_path = shutil.which("ngfx")
    if ngfx_path:
        resolved = Path(ngfx_path).resolve()
        candidates.append(resolved.parent)
    candidates.append(Path("/opt/nsight-graphics/latest/host/linux-desktop-nomad-x64"))
    opt_root = Path("/opt/nsight-graphics")
    if opt_root.is_dir():
        for child in sorted(opt_root.glob("NVIDIA-Nsight-Graphics-*"), reverse=True):
            candidates.append(child / "host" / "linux-desktop-nomad-x64")
    for c in candidates:
        if (c / "ngfx").exists() or (c / "ngfx-mcp").exists():
            return c
    return None


def read_rm_profiling_admin_only() -> int | None:
    params = Path("/proc/driver/nvidia/params")
    if not params.exists():
        return None
    try:
        for line in params.read_text().splitlines():
            if line.startswith("RmProfilingAdminOnly:"):
                return int(line.split(":", 1)[1].strip())
    except OSError:
        return None
    return None


def detect_gpu_info() -> tuple[str, str]:
    """Return (gpu_name, ngfx_architecture_string)."""
    name = "Unknown GPU"
    try:
        out = subprocess.check_output(
            ["nvidia-smi", "--query-gpu=name", "--format=csv,noheader"],
            text=True,
            stderr=subprocess.DEVNULL,
        ).strip()
        if out:
            name = out.splitlines()[0].strip()
    except Exception:
        pass
    low = name.lower()
    if any(k in low for k in ("rtx 50", "gb20", "blackwell")):
        arch = "Blackwell GB20x"
    elif any(k in low for k in ("rtx 40", "l40", "l4 ", "ada", "ad10")):
        arch = "Ada"
    elif any(k in low for k in ("rtx 30", "a10", "a40", "a6000", "ga10", "ampere")):
        arch = "Ampere GA10x"
    elif any(k in low for k in ("rtx 20", "gtx 16", "t4", "tu10", "turing")):
        arch = "Turing"
    else:
        arch = "Ampere GA10x"
    return name, arch


def parse_kv_line(line: str) -> dict[str, Any]:
    out: dict[str, Any] = {}
    for token in line.strip().split()[1:]:
        if "=" not in token:
            continue
        k, v = token.split("=", 1)
        try:
            out[k] = int(v)
        except ValueError:
            try:
                out[k] = float(v)
            except ValueError:
                out[k] = v
    return out


def ensure_binary(path: Path, profile_build: bool = False, rebuild: bool = False) -> Path:
    if path.exists() and not rebuild:
        return path
    target = "profile-build" if profile_build else "all"
    print(f"[build] Running `make {target}`...", file=sys.stderr)
    subprocess.run(["make", target], cwd=REPO_ROOT, check=True)
    if not path.exists():
        raise FileNotFoundError(f"Expected binary not found after build: {path}")
    return path


# ---------------------------------------------------------------------------
# Subcommand: bench (Tier 1 - Built-in Vulkan per-pass timestamps)
# ---------------------------------------------------------------------------

def run_single_bench(binary: Path, biome: str, args: argparse.Namespace) -> dict[str, Any]:
    cmd = [
        str(binary),
        "--biome",
        biome,
        "--width",
        str(args.width),
        "--height",
        str(args.height),
        "--quality",
        args.quality,
        "--seed",
        str(args.seed),
        "--benchmark",
        str(args.frames),
    ]
    if args.bloom:
        cmd.append("--bloom")
    if args.no_ui:
        cmd.append("--no-ui")
    if args.seconds is not None:
        cmd += ["--seconds", str(args.seconds)]
    if args.smoke_lighting:
        cmd += ["--smoke-lighting", args.smoke_lighting]
    if args.focus:
        cmd += ["--focus", *[str(x) for x in args.focus]]
    if args.cpu_field:
        cmd.append("--cpu-field")
    elif args.gpu_field:
        cmd.append("--gpu-field")

    proc = subprocess.run(cmd, cwd=REPO_ROOT, capture_output=True, text=True)
    if proc.returncode != 0:
        raise RuntimeError(
            f"Benchmark failed for biome '{biome}' (exit {proc.returncode}):\n"
            f"CMD: {' '.join(cmd)}\nSTDOUT:\n{proc.stdout}\nSTDERR:\n{proc.stderr}"
        )

    device = ""
    bench: dict[str, Any] = {}
    passes: dict[str, Any] = {}
    for line in proc.stdout.splitlines():
        if line.startswith("Vulkan device:"):
            device = line.split(":", 1)[1].strip()
        elif line.startswith("BENCHMARK "):
            bench = parse_kv_line(line)
        elif line.startswith("GPU_PASSES "):
            passes = parse_kv_line(line)
    if not bench or not passes:
        raise RuntimeError(f"Unexpected benchmark output for {biome}:\n{proc.stdout}")

    # Determine dominant steady-state shader pass
    steady_passes = {
        k: float(passes.get(k, 0.0))
        for k, _ in PASS_KEYS
        if k != "bake_init_ms"
    }
    top_pass = max(steady_passes, key=steady_passes.get)
    top_ms = steady_passes[top_pass]
    total_ms = float(passes.get("total_ms", bench.get("gpu_ms", 0.0)))
    top_pct = (100.0 * top_ms / total_ms) if total_ms > 1e-6 else 0.0
    label_map = dict(PASS_KEYS)

    return {
        "biome": biome,
        "device": device,
        "config": {
            "width": args.width,
            "height": args.height,
            "quality": args.quality,
            "bloom": bool(args.bloom),
            "no_ui": bool(args.no_ui),
            "frames": args.frames,
            "seed": args.seed,
            "seconds": args.seconds,
            "focus": args.focus,
            "smoke_lighting": args.smoke_lighting,
        },
        "bench": bench,
        "passes": passes,
        "top_shader": {
            "pass": top_pass,
            "shader": label_map.get(top_pass, top_pass),
            "ms": round(top_ms, 4),
            "pct": round(top_pct, 1),
        },
    }


def print_bench_table(results: list[dict[str, Any]], baseline: dict[str, dict[str, Any]] | None) -> None:
    if not results:
        return
    cfg = results[0]["config"]
    dev = results[0]["device"] or "Vulkan"
    print(
        f"# Shader Benchmark ({dev} | {cfg['width']}x{cfg['height']} | "
        f"quality={cfg['quality']} | bloom={'on' if cfg['bloom'] else 'off'} | "
        f"frames={cfg['frames']})\n"
    )
    headers = [
        "Biome",
        "Frame ms",
        "P95 ms",
        "P99 ms",
        "CPU ms",
        "GPU ms",
        "BG ms",
        "World ms",
        "3D ms",
        "Plume/Sed",
        "Blur+Comp",
        "Bake(1x)",
        "Backend",
        "Field ms",
        "Verts",
        "Top Hotspot",
    ]
    if baseline:
        headers.extend(["Frame vs Base", "GPU vs Base"])
    print("| " + " | ".join(headers) + " |")
    print("| " + " | ".join(["---"] + ["---:"] * (len(headers) - 2) + ["---"]) + " |")
    for r in results:
        p = r["passes"]
        b = r["bench"]
        total = float(p["total_ms"])
        frame = 1000.0 * b["wall_s"] / b["frames"]
        bg = float(p["background_ms"])
        world = float(p["world_ms"])
        fluid = float(p["plume_ms"]) + float(p["sediment_ms"])
        post = float(p["blur_ms"]) + float(p["composite_ms"])
        bake1 = float(p["bake_init_ms"])
        field = float(p["field_ms"])
        verts = int(b.get("vertices", 0))
        top = r["top_shader"]
        row = [
            f"`{r['biome']}`",
            f"{frame:.3f}",
            *(f"{b[key]:.3f}" if key in b else "n/a" for key in ("p95_ms", "p99_ms", "cpu_ms")),
            f"{total:.3f}",
            f"{bg:.3f}",
            f"{world:.3f}",
            f"{p.get('voyage_ms', 0.0):.3f}",
            f"{fluid:.3f}",
            f"{post:.3f}",
            f"{bake1:.3f}",
            str(b.get("field", "n/a")),
            f"{field:.3f}",
            f"{verts:,}",
            f"{top['shader']} ({top['pct']:.0f}%)",
        ]
        if baseline:
            base = baseline.get(r["biome"])
            if base:
                old = base["bench"]
                old_frame = 1000.0 * old["wall_s"] / old["frames"]
                for value, ref in [(frame, old_frame), (total, float(base["passes"]["total_ms"]))]:
                    diff = value - ref
                    row.append(f"{diff:+.3f} ms ({100 * diff / ref:+.1f}%)" if ref else "n/a")
            else:
                row.extend(["n/a", "n/a"])
        print("| " + " | ".join(row) + " |")

    if len(results) == 1:
        r = results[0]
        p = r["passes"]
        b = r["bench"]
        total = float(p["total_ms"])
        print("\n## Detailed Pass Breakdown")
        for key, shader in PASS_KEYS:
            val = float(p.get(key, 0.0))
            if val <= 0.0005 and key not in ("background_ms", "world_ms", "composite_ms"):
                continue
            pct = (100.0 * val / total) if (total > 1e-6 and key != "bake_init_ms") else 0.0
            note = " (one-time init)" if key == "bake_init_ms" else f" ({pct:5.1f}%)"
            print(f"- `{key:13s}` ({shader:20s}): {val:7.3f} ms{note}")
        print(
            f"- CPU: sim={b['sim_ms']:.3f} ms, geometry={b['geometry_ms']:.3f} ms, "
            f"submit={b['submit_ms']:.3f} ms, draws={p.get('draws', 0)}, vertices={b['vertices']:,}"
        )


def cmd_bench(args: argparse.Namespace) -> int:
    binary = Path(args.binary) if args.binary else (
        DEFAULT_PROFILE_BIN if args.use_profile_build else DEFAULT_BUILD_BIN
    )
    binary = ensure_binary(binary, profile_build=args.use_profile_build, rebuild=args.rebuild)

    biomes = BIOMES if args.biome == "all" else [b.strip() for b in args.biome.split(",") if b.strip()]
    for b in biomes:
        if b not in BIOMES:
            print(f"Error: unknown biome '{b}'. Choose from: {', '.join(BIOMES)}, or 'all'", file=sys.stderr)
            return 2

    baseline_map: dict[str, dict[str, Any]] | None = None
    if args.compare:
        raw = json.loads(Path(args.compare).read_text())
        entries = raw.get("results", raw) if isinstance(raw, dict) else raw
        baseline_map = {item["biome"]: item for item in entries}

    results = [run_single_bench(binary, b, args) for b in biomes]
    print_bench_table(results, baseline_map)

    if args.json:
        out_path = Path(args.json)
        out_path.parent.mkdir(parents=True, exist_ok=True)
        payload = {
            "timestamp": dt.datetime.now(dt.timezone.utc).isoformat(),
            "binary": str(binary),
            "results": results,
        }
        out_path.write_text(json.dumps(payload, indent=2) + "\n")
        print(f"\nSaved JSON results to {out_path}", file=sys.stderr)
    return 0


# ---------------------------------------------------------------------------
# Subcommand: nsight (Tier 2 - Nsight Graphics GPU Trace Profiler capture)
# ---------------------------------------------------------------------------

def cmd_nsight(args: argparse.Namespace) -> int:
    host_dir = find_nsight_host_dir()
    if not host_dir or not (host_dir / "ngfx").exists():
        print("Error: NVIDIA Nsight Graphics (`ngfx`) not found.", file=sys.stderr)
        return 2

    admin_only = read_rm_profiling_admin_only()
    if admin_only == 1 and os.geteuid() != 0 and not args.allow_admin_warning:
        print(
            "Error: NVIDIA GPU hardware performance counters are currently restricted to admin users "
            "(`RmProfilingAdminOnly: 1` in /proc/driver/nvidia/params).\n"
            "Fix once on host:\n"
            "  1. Ensure `/etc/modprobe.d/nvidia-profiling.conf` contains:\n"
            "       options nvidia NVreg_RestrictProfilingToAdminUsers=0\n"
            "  2. Rebuild initramfs if nvidia is loaded early (`sudo mkinitcpio -P`) and reboot.\n"
            "  3. Verify `grep RmProfilingAdminOnly /proc/driver/nvidia/params` prints `0`.\n"
            "(Re-run with `--allow-admin-warning` to attempt capture anyway, e.g. under sudo.)",
            file=sys.stderr,
        )
        return 3

    binary = Path(args.binary) if args.binary else DEFAULT_PROFILE_BIN
    binary = ensure_binary(binary, profile_build=True, rebuild=args.rebuild)

    gpu_name, default_arch = detect_gpu_info()
    arch = args.arch or default_arch

    stamp = dt.datetime.now().strftime("%Y%m%d_%H%M%S")
    out_dir = Path(args.output_dir) if args.output_dir else (DEFAULT_CAPTURE_ROOT / f"{args.biome}_{stamp}")

    app_args = [
        "--biome",
        args.biome,
        "--width",
        str(args.width),
        "--height",
        str(args.height),
        "--quality",
        args.quality,
        "--seed",
        str(args.seed),
        "--no-audio",
        "--no-persist",
        "--no-control",
    ]
    if args.bloom:
        app_args.append("--bloom")
    if args.no_ui:
        app_args.append("--no-ui")
    if args.smoke_lighting:
        app_args += ["--smoke-lighting", args.smoke_lighting]
    if args.focus:
        app_args += ["--focus", *[str(x) for x in args.focus]]

    if args.mode == "headless":
        if args.seconds is not None:
            app_args += ["--seconds", str(args.seconds)]
        total_frames = max(args.start_after + args.limit + 20, 60)
        app_args += ["--benchmark", str(total_frames)]
        trigger_flags = [
            f"--start-after-submits={args.start_after}",
            f"--limit-to-submits={args.limit}",
        ]
    else:
        total_frames = max(args.start_after + args.limit + 30, 90)
        app_args += ["--frames", str(total_frames)]
        trigger_flags = [
            f"--start-after-frames={args.start_after}",
            f"--limit-to-frames={args.limit}",
        ]

    ngfx_cmd = [
        str(host_dir / "ngfx"),
        "--activity=GPU Trace Profiler",
        "--platform=Linux (x86_64)",
        f"--output-dir={out_dir}",
        f"--exe={binary}",
        f"--dir={REPO_ROOT}",
        f"--args={' '.join(app_args)}",
        f"--architecture={arch}",
        f"--metric-set-name={args.metric_set}",
        f"--set-gpu-clocks={args.clocks}",
        *trigger_flags,
        f"--max-duration-ms={args.max_duration_ms}",
        "--auto-export",
    ]
    if not args.no_shader_profiler:
        ngfx_cmd.append("--real-time-shader-profiler")
    if args.multi_pass:
        ngfx_cmd.append("--multi-pass-metrics")
    if args.time_every_action:
        ngfx_cmd.append("--time-every-action")

    print(f"[nsight] GPU: {gpu_name} (arch: {arch})", file=sys.stderr)
    print(f"[nsight] Output: {out_dir}", file=sys.stderr)
    print(f"[nsight] Command: {' '.join(ngfx_cmd)}", file=sys.stderr)
    if args.dry_run:
        return 0

    out_dir.mkdir(parents=True, exist_ok=True)
    proc = subprocess.run(ngfx_cmd, cwd=REPO_ROOT)
    traces = sorted(out_dir.rglob("*.ngfx-gputrace"), key=lambda p: p.stat().st_mtime, reverse=True)
    if proc.returncode != 0 and not traces:
        print(f"Error: ngfx exited with code {proc.returncode} and produced no trace.", file=sys.stderr)
        return proc.returncode

    if not traces:
        print(f"Warning: ngfx exited 0 but no .ngfx-gputrace was found in {out_dir}", file=sys.stderr)
        return 1

    trace_path = traces[0]
    print(f"[nsight] Captured trace: {trace_path}", file=sys.stderr)
    if not args.no_inspect:
        inspect_args = argparse.Namespace(
            trace=str(trace_path),
            marker=args.marker,
            top=args.top,
            json=str(out_dir / "summary.json"),
        )
        return cmd_inspect(inspect_args)
    return 0


# ---------------------------------------------------------------------------
# Subcommand: inspect (Query `.ngfx-gputrace` via bundled Linux `ngfx-mcp`)
# ---------------------------------------------------------------------------

class NgfxMcpClient:
    def __init__(self, host_dir: Path) -> None:
        self.mcp_bin = host_dir / "ngfx-mcp"
        if not self.mcp_bin.exists():
            raise FileNotFoundError(f"ngfx-mcp not found at {self.mcp_bin}")
        self.host_dir = host_dir
        self.proc: subprocess.Popen[str] | None = None
        self.req_id = 0
        self.meta = {
            "io.modelcontextprotocol/protocolVersion": MCP_PROTOCOL_VERSION,
            "io.modelcontextprotocol/clientInfo": {"name": "tank-shader-profiler", "version": "1.0"},
            "io.modelcontextprotocol/clientCapabilities": {},
        }

    def __enter__(self) -> "NgfxMcpClient":
        self.proc = subprocess.Popen(
            [str(self.mcp_bin), "--profile", "native", "--transport", "stdio", "--log-level", "error"],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            cwd=str(self.host_dir),
        )
        self._send("server/discover")
        return self

    def __exit__(self, *_: Any) -> None:
        if self.proc:
            try:
                self.proc.terminate()
                self.proc.wait(timeout=5)
            except Exception:
                self.proc.kill()

    def _send(self, method: str, params: dict[str, Any] | None = None) -> dict[str, Any]:
        assert self.proc and self.proc.stdin and self.proc.stdout
        self.req_id += 1
        p = {"_meta": self.meta}
        if params:
            p.update(params)
        self.proc.stdin.write(json.dumps({"jsonrpc": "2.0", "id": self.req_id, "method": method, "params": p}) + "\n")
        self.proc.stdin.flush()
        line = self.proc.stdout.readline()
        if not line:
            err = self.proc.stderr.read() if self.proc.stderr else ""
            raise RuntimeError(f"ngfx-mcp closed unexpectedly: {err}")
        return json.loads(line)

    def call(self, tool_name: str, arguments: dict[str, Any]) -> dict[str, Any]:
        resp = self._send("tools/call", {"name": tool_name, "arguments": arguments})
        if "error" in resp:
            raise RuntimeError(f"MCP error in {tool_name}: {resp['error']}")
        res = resp.get("result", {})
        if res.get("isError"):
            raise RuntimeError(f"Tool error in {tool_name}: {res}")
        content = res.get("content", [])
        if content and content[0].get("type") == "text":
            return json.loads(content[0]["text"])
        return res


def flatten_markers(records: list[dict[str, Any]], depth: int = 0) -> list[dict[str, Any]]:
    out: list[dict[str, Any]] = []
    for rec in records:
        if not isinstance(rec, dict):
            continue
        tr = rec.get("time_range") or {}
        dur_ns = int(tr.get("duration_ns", 0))
        out.append(
            {
                "marker_index": rec.get("marker_index"),
                "name": rec.get("name", ""),
                "depth": depth,
                "start_ns": int(tr.get("start_ns", 0)),
                "end_ns": int(tr.get("end_ns", 0)),
                "duration_ms": dur_ns / 1e6,
            }
        )
        children = rec.get("children")
        if children and isinstance(children[0], dict):
            out.extend(flatten_markers(children, depth + 1))
    return out


def cmd_inspect(args: argparse.Namespace) -> int:
    trace_path = Path(args.trace).resolve()
    if not trace_path.exists():
        print(f"Error: trace file not found: {trace_path}", file=sys.stderr)
        return 2
    host_dir = find_nsight_host_dir()
    if not host_dir:
        print("Error: Nsight Graphics installation not found.", file=sys.stderr)
        return 2

    with NgfxMcpClient(host_dir) as mcp:
        opened = mcp.call("gpu_trace.open_trace", {"path": str(trace_path)})
        tid = opened["trace_id"]
        tinfo = opened.get("trace_info", {})
        dur_ns = int((tinfo.get("trace_time_range") or {}).get("duration_ns", 0))
        dev_idx = int(tinfo.get("main_device_index", 0))

        devices = mcp.call("gpu_trace.get_timeline_structure", {"trace_id": tid, "query": "devices"})
        frames = mcp.call("gpu_trace.get_timeline_structure", {"trace_id": tid, "query": "frames"})
        queues = mcp.call(
            "gpu_trace.get_timeline_structure",
            {"trace_id": tid, "device_index": dev_idx, "query": "queues"},
        )

        # Collect markers across all queues (prefer main Vulkan debug-utils hierarchy)
        all_markers: list[dict[str, Any]] = []
        for q in queues.get("records", []):
            qi = int(q.get("queue_index", 0))
            for hkind in ("main", "default"):
                try:
                    m = mcp.call(
                        "gpu_trace.get_timeline_events",
                        {
                            "trace_id": tid,
                            "device_index": dev_idx,
                            "queue_index": qi,
                            "hierarchy_kind": hkind,
                            "query": "markers",
                            "limit": 1000,
                        },
                    )
                    rows = flatten_markers(m.get("records", []))
                    if rows:
                        for row in rows:
                            row["queue_index"] = qi
                            all_markers.append(row)
                        break
                except Exception:
                    pass

        # Range selector (full trace or matching marker)
        range_selector: dict[str, Any] = {"type": "time_range", "start_ns": 0, "end_ns": max(dur_ns, 1)}
        selected_label = "Full Trace"
        if args.marker:
            matches = [
                m for m in all_markers if args.marker.lower() in m["name"].lower() and m["duration_ms"] > 0
            ]
            if not matches:
                print(f"Warning: no non-zero marker matching '{args.marker}'; using full trace.", file=sys.stderr)
            else:
                best = max(matches, key=lambda x: x["duration_ms"])
                range_selector = {
                    "type": "time_range",
                    "start_ns": best["start_ns"],
                    "end_ns": best["end_ns"],
                }
                selected_label = f"Marker '{best['name']}' ({best['duration_ms']:.3f} ms)"

        # Key hardware unit throughput / occupancy metrics
        key_metrics_out: list[dict[str, Any]] = []
        try:
            kmg = mcp.call("gpu_trace.get_metric_catalog", {"trace_id": tid, "query": "key_metric_groups"})
            all_metrics = mcp.call(
                "gpu_trace.get_metric_catalog", {"trace_id": tid, "query": "metrics", "limit": 2000}
            )
            metric_by_idx = {int(m["metric_index"]): m for m in all_metrics.get("records", [])}
            seen_metrics: set[int] = set()
            for grp in kmg.get("records", []):
                gname = grp.get("name", grp.get("category", "Metrics"))
                for mi in grp.get("metric_indices", []):
                    if mi in seen_metrics or mi not in metric_by_idx:
                        continue
                    seen_metrics.add(mi)
                    mdef = metric_by_idx[mi]
                    try:
                        val = mcp.call(
                            "gpu_trace.get_metric_data",
                            {
                                "trace_id": tid,
                                "query": "value",
                                "metric_index": mi,
                                "sub_metric_index": 0,
                                "range_selector": range_selector,
                            },
                        )
                        v = val.get("value")
                        if v is not None:
                            key_metrics_out.append(
                                {
                                    "group": gname,
                                    "name": mdef.get("name", f"metric_{mi}"),
                                    "base_id": mdef.get("base_id", ""),
                                    "value": float(v),
                                    "value_type": val.get("value_type", ""),
                                }
                            )
                    except Exception:
                        pass
        except Exception:
            pass

        # Shader profiler data (if available in trace)
        dev_rec = next((d for d in devices.get("records", []) if d.get("device_index") == dev_idx), {})
        sp_info = dev_rec.get("shader_profiler") or {}
        stalls_by_idx: dict[int, str] = {}
        shaders_by_idx: dict[int, dict[str, Any]] = {}
        hotspots: list[dict[str, Any]] = []
        func_tree: list[dict[str, Any]] = []

        if sp_info.get("available"):
            try:
                sr = mcp.call(
                    "gpu_trace.get_shader_catalog",
                    {"trace_id": tid, "device_index": dev_idx, "query": "stall_reason_types", "limit": 100},
                )
                for rec in sr.get("records", []):
                    stalls_by_idx[int(rec["type_index"])] = rec.get("name", rec.get("short_name", "?"))
            except Exception:
                pass
            try:
                sc = mcp.call(
                    "gpu_trace.get_shader_catalog",
                    {"trace_id": tid, "device_index": dev_idx, "query": "shaders", "limit": 500},
                )
                for rec in sc.get("records", []):
                    shaders_by_idx[int(rec["shader_index"])] = rec
            except Exception:
                pass
            try:
                hs = mcp.call(
                    "gpu_trace.get_shader_profile",
                    {
                        "trace_id": tid,
                        "device_index": dev_idx,
                        "query": "hotspots_global",
                        "range_selector": range_selector,
                        "include_source_line_text": True,
                        "limit": args.top,
                    },
                )
                for rec in hs.get("records", []):
                    perf = rec.get("performance") or {}
                    loc = rec.get("source_location") or {}
                    sline = (loc.get("source_line") or {}).get("text", "")
                    s_idx = rec.get("shader_index")
                    s_meta = shaders_by_idx.get(s_idx, {}) if s_idx is not None else {}
                    top_stalls = []
                    for st in (perf.get("stall_reasons") or [])[:3]:
                        st_name = stalls_by_idx.get(int(st["type_index"]), f"stall_{st['type_index']}")
                        top_stalls.append(f"{st_name} {st['percent_of_scope']:.1f}%")
                    hotspots.append(
                        {
                            "pct_total": float(perf.get("percent_of_total", 0.0)),
                            "samples": int(perf.get("sample_count", 0)),
                            "shader": s_meta.get("main_filename") or s_meta.get("name") or f"shader_{s_idx}",
                            "stage": s_meta.get("type", ""),
                            "file": loc.get("file_name", ""),
                            "line": loc.get("line_number"),
                            "text": sline.strip(),
                            "stalls": top_stalls,
                        }
                    )
            except Exception as e:
                print(f"Warning: hotspots_global query failed: {e}", file=sys.stderr)
            try:
                ft = mcp.call(
                    "gpu_trace.get_shader_profile",
                    {
                        "trace_id": tid,
                        "device_index": dev_idx,
                        "query": "function_scope_tree",
                        "range_selector": range_selector,
                        "tree_type": "bottom_up",
                        "include_perf": True,
                        "limit": min(args.top, 15),
                    },
                )
                for rec in ft.get("records", []):
                    p = rec.get("performance") or {}
                    self_p = p.get("self") or {}
                    tot_p = p.get("total") or {}
                    func_tree.append(
                        {
                            "name": rec.get("display_name", ""),
                            "self_pct": float(self_p.get("percent_of_total", 0.0)),
                            "total_pct": float(tot_p.get("percent_of_total", 0.0)),
                        }
                    )
            except Exception:
                pass

        try:
            mcp.call("gpu_trace.close_trace", {"trace_id": tid})
        except Exception:
            pass

    # Render Markdown report
    print(f"# Nsight GPU Trace Report: `{trace_path.name}`\n")
    print(f"- **Scope**: {selected_label}")
    print(f"- **Trace duration**: {dur_ns / 1e6:.3f} ms | **Frames**: {tinfo.get('frame_count', 0)}")
    print(
        f"- **Shader Profiler**: {'available' if sp_info.get('available') else 'unavailable'} "
        f"(shaders={sp_info.get('shader_count', 0)}, pipelines={sp_info.get('pipeline_count', 0)})\n"
    )

    if all_markers:
        non_zero = [m for m in all_markers if m["duration_ms"] > 0.001]
        by_name: dict[str, list[float]] = {}
        for m in non_zero:
            by_name.setdefault(m["name"], []).append(m["duration_ms"])
        ranked = sorted(
            ((name, sum(vals), len(vals), sum(vals) / len(vals)) for name, vals in by_name.items()),
            key=lambda x: x[1],
            reverse=True,
        )
        print("## Top GPU Markers (Passes)")
        print("| Marker | Calls | Total ms | Avg ms |")
        print("| --- | ---: | ---: | ---: |")
        for name, tot, cnt, avg in ranked[:20]:
            print(f"| `{name}` | {cnt} | {tot:.3f} | {avg:.3f} |")
        print()

    if key_metrics_out:
        print("## Key Hardware Metrics (SOL / Occupancy)")
        print("| Group | Metric | Value |")
        print("| --- | --- | ---: |")
        for m in key_metrics_out:
            suffix = "%" if "percent" in m["value_type"] else ""
            print(f"| {m['group']} | {m['name']} | {m['value']:.2f}{suffix} |")
        print()

    if func_tree:
        print("## Top Shader Functions (Bottom-Up Self %)")
        print("| Function / Shader | Self % | Total % |")
        print("| --- | ---: | ---: |")
        for fn in func_tree[:12]:
            if fn["self_pct"] < 0.1 and fn["total_pct"] < 0.1:
                continue
            print(f"| `{fn['name']}` | {fn['self_pct']:.2f}% | {fn['total_pct']:.2f}% |")
        print()

    if hotspots:
        print(f"## Top {len(hotspots)} GLSL Source-Line Hotspots")
        print("| % Samples | Samples | Location | Top Stall Reasons | Source Line |")
        print("| ---: | ---: | --- | --- | --- |")
        for h in hotspots:
            fname = Path(h["file"]).name if h["file"] else Path(h["shader"]).name
            loc = f"`{fname}:{h['line']}`" if h["line"] else f"`{fname}`"
            stalls_str = ", ".join(h["stalls"]) if h["stalls"] else "-"
            code = h["text"].replace("|", "\\|")[:90]
            print(f"| {h['pct_total']:.2f}% | {h['samples']:,} | {loc} | {stalls_str} | `{code}` |")
        print()

    if args.json:
        out_path = Path(args.json)
        out_path.parent.mkdir(parents=True, exist_ok=True)
        payload = {
            "trace": str(trace_path),
            "scope": selected_label,
            "duration_ms": dur_ns / 1e6,
            "frames": frames.get("records", []),
            "markers": all_markers,
            "key_metrics": key_metrics_out,
            "function_tree": func_tree,
            "hotspots": hotspots,
        }
        out_path.write_text(json.dumps(payload, indent=2) + "\n")
        print(f"Saved JSON report to {out_path}", file=sys.stderr)
    return 0


# ---------------------------------------------------------------------------
# Subcommand: static (Offline SPIR-V instruction complexity audit)
# ---------------------------------------------------------------------------

def cmd_static(args: argparse.Namespace) -> int:
    spirv_dis = shutil.which("spirv-dis")
    if not spirv_dis:
        print("Error: `spirv-dis` not found in PATH.", file=sys.stderr)
        return 2
    shader_dir = Path(args.shader_dir) if args.shader_dir else (REPO_ROOT / "build" / "shaders")
    if not shader_dir.is_dir():
        ensure_binary(DEFAULT_BUILD_BIN)
    spvs = sorted(shader_dir.glob("*.spv"))
    if args.shader:
        spvs = [p for p in spvs if args.shader.lower() in p.name.lower()]
    if not spvs:
        print(f"No .spv files matched in {shader_dir}", file=sys.stderr)
        return 2

    print(f"# Static SPIR-V Shader Complexity (`{shader_dir.relative_to(REPO_ROOT)}`)\n")
    print("| Shader | Size KB | Total Ops | Math/FMA | Transcendental | Tex Sample | Image R/W | Branches | Loops |")
    print("| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |")

    trans_re = re.compile(r"\b(Sin|Cos|Tan|Asin|Acos|Atan|Atan2|Exp|Exp2|Log|Log2|Pow|Sqrt|InverseSqrt|SmoothStep|Length|Normalize)\b")
    math_re = re.compile(r"\bOp(FAdd|FSub|FMul|FDiv|FMod|Dot|MatrixTimesVector|VectorTimesScalar)\b|\bFma\b")
    tex_re = re.compile(r"\bOpImage(Sample|Fetch|Gather)")
    img_re = re.compile(r"\bOpImage(Read|Write)\b")
    br_re = re.compile(r"\bOpBranchConditional\b|\bOpSwitch\b")
    loop_re = re.compile(r"\bOpLoopMerge\b")

    for spv in spvs:
        dis = subprocess.check_output([spirv_dis, "--no-color", str(spv)], text=True)
        ops = 0
        math_ops = 0
        trans_ops = 0
        tex_ops = 0
        img_ops = 0
        branches = 0
        loops = 0
        in_func = False
        for line in dis.splitlines():
            s = line.strip()
            if "OpFunction " in s:
                in_func = True
            elif "OpFunctionEnd" in s:
                in_func = False
            if not in_func:
                continue
            if "Op" in s and not s.startswith(";"):
                ops += 1
                if math_re.search(s):
                    math_ops += 1
                if "OpExtInst" in s and trans_re.search(s):
                    trans_ops += 1
                if tex_re.search(s):
                    tex_ops += 1
                if img_re.search(s):
                    img_ops += 1
                if br_re.search(s):
                    branches += 1
                if loop_re.search(s):
                    loops += 1
        size_kb = spv.stat().st_size / 1024.0
        print(
            f"| `{spv.name}` | {size_kb:.1f} | {ops:,} | {math_ops:,} | {trans_ops:,} | "
            f"{tex_ops:,} | {img_ops:,} | {branches:,} | {loops:,} |"
        )
    return 0


# ---------------------------------------------------------------------------
# Subcommand: doctor (Environment & profiling readiness check)
# ---------------------------------------------------------------------------

def cmd_doctor(_: argparse.Namespace) -> int:
    gpu_name, arch = detect_gpu_info()
    host_dir = find_nsight_host_dir()
    admin_only = read_rm_profiling_admin_only()

    print("# Shader Profiling Environment Check\n")
    print(f"- **GPU**: {gpu_name} (Nsight arch: `{arch}`)")
    print(f"- **Release build**: {'OK' if DEFAULT_BUILD_BIN.exists() else 'MISSING (`make`)'} ({DEFAULT_BUILD_BIN})")
    print(
        f"- **Profile build (`-g` SPIR-V)**: "
        f"{'OK' if DEFAULT_PROFILE_BIN.exists() else 'MISSING (`make profile-build`)'} ({DEFAULT_PROFILE_BIN})"
    )
    print(f"- **glslc**: {shutil.which('glslc') or 'MISSING'}")
    print(f"- **spirv-dis**: {shutil.which('spirv-dis') or 'MISSING'}")
    if host_dir:
        print(f"- **Nsight Graphics host dir**: `{host_dir}`")
        print(f"  - `ngfx`: {'OK' if (host_dir / 'ngfx').exists() else 'MISSING'}")
        print(f"  - `ngfx-ui`: {'OK' if (host_dir / 'ngfx-ui').exists() else 'MISSING'}")
        print(f"  - `ngfx-mcp`: {'OK' if (host_dir / 'ngfx-mcp').exists() else 'MISSING'}")
    else:
        print("- **Nsight Graphics**: NOT FOUND (note: `/opt` may be outside a restricted sandbox)")

    if admin_only is None:
        print("- **NVIDIA profiling permission**: unknown (`/proc/driver/nvidia/params` unavailable)")
    elif admin_only == 0:
        print("- **NVIDIA profiling permission**: OK (`RmProfilingAdminOnly: 0` — non-root GPU Trace ready)")
    else:
        print(
            "- **NVIDIA profiling permission**: RESTRICTED (`RmProfilingAdminOnly: 1`)\n"
            "  - Non-root Nsight GPU Trace requires `NVreg_RestrictProfilingToAdminUsers=0` to be active.\n"
            "  - Check `/etc/modprobe.d/nvidia-profiling.conf`, rebuild initramfs (`sudo mkinitcpio -P`) if needed, and reboot."
        )
    return 0


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(description="Digital Fish Tank shader profiling harness")
    sub = p.add_subparsers(dest="command", required=True)

    # bench
    pb = sub.add_parser("bench", help="Fast headless Vulkan per-pass GPU benchmark")
    pb.add_argument("--biome", default="all", help="Biome key, comma-separated list, or 'all'")
    pb.add_argument("--width", type=int, default=1440)
    pb.add_argument("--height", type=int, default=900)
    pb.add_argument("--quality", choices=["low", "medium", "high", "auto"], default="high")
    pb.add_argument("--bloom", action="store_true", help="Enable HDR bloom passes")
    pb.add_argument("--no-ui", action="store_true", help="Hide HUD UI pass")
    pb.add_argument("--frames", type=int, default=60, help="Measured frames after warmup")
    pb.add_argument("--seed", type=int, default=42)
    pb.add_argument("--seconds", type=float, default=None, help="Advance simulation N seconds before warmup")
    pb.add_argument("--smoke-lighting", choices=["auto", "low", "high"], default=None)
    pb.add_argument("--focus", nargs=3, type=float, metavar=("X", "Y", "ZOOM"), default=None)
    field = pb.add_mutually_exclusive_group()
    field.add_argument("--cpu-field", action="store_true")
    field.add_argument("--gpu-field", action="store_true")
    pb.add_argument("--binary", default=None, help="Explicit path to digital-fish-tank executable")
    pb.add_argument("--use-profile-build", action="store_true", help="Use build-profile binary")
    pb.add_argument("--rebuild", action="store_true", help="Rebuild before benchmarking")
    pb.add_argument("--json", default=None, help="Write JSON results to path")
    pb.add_argument("--compare", default=None, help="Compare against a baseline JSON file")
    pb.set_defaults(func=cmd_bench)

    # nsight
    pn = sub.add_parser("nsight", help="Capture NVIDIA Nsight Graphics GPU Trace + Shader Profiler")
    pn.add_argument("--biome", required=True, choices=BIOMES)
    pn.add_argument("--mode", choices=["windowed", "headless"], default="windowed",
                    help="Windowed (--frames, default for present-delimited capture) or headless (--benchmark)")
    pn.add_argument("--width", type=int, default=1440)
    pn.add_argument("--height", type=int, default=900)
    pn.add_argument("--quality", choices=["low", "medium", "high", "auto"], default="high")
    pn.add_argument("--bloom", action="store_true")
    pn.add_argument("--no-ui", action="store_true")
    pn.add_argument("--seed", type=int, default=42)
    pn.add_argument("--seconds", type=float, default=None, help="Headless sim warmup seconds")
    pn.add_argument("--smoke-lighting", choices=["auto", "low", "high"], default=None)
    pn.add_argument("--focus", nargs=3, type=float, metavar=("X", "Y", "ZOOM"), default=None)
    pn.add_argument("--start-after", type=int, default=45, help="Frames (windowed) or submits (headless) before trace")
    pn.add_argument("--limit", type=int, default=3, help="Frames or submits to trace")
    pn.add_argument("--max-duration-ms", type=int, default=2000)
    pn.add_argument("--arch", default=None, help="Override Nsight GPU architecture (auto-detected)")
    pn.add_argument("--metric-set", default="Top-Level Triage",
                    help="Nsight metric set name (e.g. 'Top-Level Triage', 'Throughput Metrics')")
    pn.add_argument("--clocks", choices=["base", "boost", "unaltered"], default="base")
    pn.add_argument("--no-shader-profiler", action="store_true", help="Disable real-time SM PC sampling")
    pn.add_argument("--multi-pass", action="store_true", help="Enable multi-pass hardware metrics")
    pn.add_argument("--time-every-action", action="store_true")
    pn.add_argument("--output-dir", default=None)
    pn.add_argument("--binary", default=None)
    pn.add_argument("--rebuild", action="store_true")
    pn.add_argument("--marker", default=None, help="Filter auto-inspect report to a marker name (e.g. World)")
    pn.add_argument("--top", type=int, default=15, help="Number of hotspot lines in auto-inspect")
    pn.add_argument("--no-inspect", action="store_true", help="Skip automatic trace inspection after capture")
    pn.add_argument("--allow-admin-warning", action="store_true")
    pn.add_argument("--dry-run", action="store_true", help="Print the ngfx command without running it")
    pn.set_defaults(func=cmd_nsight)

    # inspect
    pi = sub.add_parser("inspect", help="Extract markers, SOL%%, and GLSL hotspots from a .ngfx-gputrace")
    pi.add_argument("trace", help="Path to .ngfx-gputrace file")
    pi.add_argument("--marker", default=None, help="Scope metrics/hotspots to a matching marker (e.g. World)")
    pi.add_argument("--top", type=int, default=20, help="Max source-line hotspots to show")
    pi.add_argument("--json", default=None, help="Optional path to save full JSON summary")
    pi.set_defaults(func=cmd_inspect)

    # static
    ps = sub.add_parser("static", help="Offline SPIR-V instruction complexity report")
    ps.add_argument("shader", nargs="?", default=None, help="Optional shader name filter (e.g. world.frag)")
    ps.add_argument("--shader-dir", default=None, help="Directory with compiled .spv shaders")
    ps.set_defaults(func=cmd_static)

    # doctor
    pd = sub.add_parser("doctor", help="Check Vulkan, build, Nsight, and counter permissions")
    pd.set_defaults(func=cmd_doctor)

    return p


def main() -> int:
    args = build_parser().parse_args()
    return int(args.func(args))


if __name__ == "__main__":
    raise SystemExit(main())
